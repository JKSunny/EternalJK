/*
mock-up of multithreaded GLSL to SPIR-V shader compiler for vulkan renderer ~ Sunny 2025

pre-compiles .vert, .frag, .geom and .tmpl.

.tmpl:  assign a shader template and iteratate over a set define flags, 
        it auto-generates shader variantions data and a binding file.
        which is included in vk_shaders.cpp.
            - shaders/spirv/shader_data.c
            - shaders/spirv/shader_binding.c
*/

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <atomic>
#include <string>
#include <vector>
#include <thread>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <algorithm>
#include <initializer_list>
#include <system_error>

#ifdef _WIN32
    #include <process.h>            // _spawnvp
    #include <cstdlib>              // _P_WAIT
#else
    #include <unistd.h>             // fork, execvp
    #include <sys/wait.h>           // waitpid
#endif

#define MAX_TASKS   1500
#define MAX_THREADS 16

#define ARRAY_LEN(x) (sizeof(x) / sizeof(*(x)))

namespace fs = std::filesystem;

// -----------------------------------------------------------------------------
// Structures
// -----------------------------------------------------------------------------

typedef struct {
    std::string             c_var_name;
    std::string             c_binding_name;
    std::vector<unsigned char> data;
} spirvOut;

typedef struct {
    uint32_t    index;
    std::string input_file;
    std::string output_var_name;
    std::string output_binding_name;
    std::string spirv_out;
    std::string stage;
    std::string defines;
} ShaderTask;

typedef struct {
    std::string base_path;
} compiler_data_t;

// -----------------------------------------------------------------------------
// Globals
// -----------------------------------------------------------------------------

static spirvOut output_shaders[MAX_TASKS];
static ShaderTask tasks[MAX_TASKS];

static std::vector<std::thread> threads;

static uint32_t task_count         = 0;
static uint32_t bind_shaders_count = 0;

static std::atomic<uint32_t> failed_count{0};

static bool task_limit_reached = false;

static fs::path glsl_root_path;
static std::string glsl_lang_validator;
static fs::path out_data_path;
static fs::path out_bindings_path;

static compiler_data_t compiler;

// -----------------------------------------------------------------------------
// Helpers
// -----------------------------------------------------------------------------

static std::string join_flags(std::initializer_list<const char*> flags)
{
    std::string result;

    for (const auto* f : flags) {
        if (f && *f) {
            result += f;
            result += " ";
        }
    }

    return result;
}

static std::string join_indexes(
    std::string object,
    std::initializer_list<uint32_t> flags)
{
    std::string result = std::move(object);

    for (uint32_t f : flags)
        result += "[" + std::to_string(f) + "]";

    return result;
}

// -----------------------------------------------------------------------------
// Process execution
// -----------------------------------------------------------------------------

/*
    Launches a process without invoking a shell.

    Windows: _spawnvp
    Linux:   fork + execvp

    Returns:
        0       Success
        != 0    Process failure
*/

static int run_process(const std::vector<std::string>& args)
{
    if (args.empty())
        return -1;

#ifdef _WIN32

    std::vector<const char*> argv;
    argv.reserve(args.size() + 1);

    for (const auto& arg : args)
        argv.push_back(arg.c_str());

    argv.push_back(nullptr);

    intptr_t result = _spawnvp(
        _P_WAIT,
        argv[0],
        argv.data()
    );

    if (result == -1)
        return -1;

    return static_cast<int>(result);

#else

    std::vector<char*> argv;
    argv.reserve(args.size() + 1);

    for (const auto& arg : args)
        argv.push_back(const_cast<char*>(arg.c_str()));

    argv.push_back(nullptr);

    pid_t pid = fork();

    if (pid < 0) {
        perror("fork");
        return -1;
    }

    if (pid == 0) {
        execvp(argv[0], argv.data());

        perror("execvp");
        _exit(127);
    }

    int status = 0;

    while (waitpid(pid, &status, 0) < 0) {
        if (errno == EINTR)
            continue;

        perror("waitpid");
        return -1;
    }

    if (WIFEXITED(status))
        return WEXITSTATUS(status);

    if (WIFSIGNALED(status))
        return 128 + WTERMSIG(status);

    return -1;

#endif
}

// -----------------------------------------------------------------------------
// GLSL compiler
// -----------------------------------------------------------------------------

static bool set_glsl_spirv_compiler_env( std::string compiler_path )
{
    if ( compiler_path.empty() ) {
        fprintf(stderr, "Error: compiler path is empty\n");
        return false;
    }

    // Expand Windows-style environment variables: %VULKAN_SDK%.
    size_t start = compiler_path.find('%');

    if ( start != std::string::npos ) 
    {
        size_t end = compiler_path.find('%', start + 1);

        if ( end != std::string::npos && start < end ) {
            const std::string var_name =
                compiler_path.substr(start + 1, end - start - 1);

            const char* env_value = std::getenv(var_name.c_str());

            if (!env_value) {
                fprintf(stderr, "Environment variable %s is not set!\n", var_name.c_str());

                return false;
            }

            compiler_path = std::string(env_value) + compiler_path.substr(end + 1);
        }
    }

    compiler.base_path = std::move(compiler_path);

    return true;
}

static std::vector<std::string> create_compiler_args( const ShaderTask* task, bool silent = true )
{
    std::vector<std::string> args;

    args.push_back(compiler.base_path);

    if (silent)
        args.push_back("-s");

    args.push_back("-S");
    args.push_back(task->stage);

    args.push_back("-V");

    args.push_back("-o");
    args.push_back(task->spirv_out);

    args.push_back(task->input_file);

    // Convert defines string into individual arguments.
    std::istringstream stream(task->defines);
    std::string define;

    while (stream >> define)
        args.push_back(define);

    return args;
}

static int compile_shader( const ShaderTask* task )
{
    int result = run_process(create_compiler_args(task));

    if ( result != 0 ) 
    {
        fprintf(stderr, "\033[31m[Thread] Failed to compile %s: %s\n", task->input_file.c_str(), task->output_var_name.c_str());

        // Re-run without silent flag to display compiler errors.
        //fprintf(stderr, "Compiler output:\n");

        result = run_process(create_compiler_args(task, false));

        fprintf(stderr, "\033[0m");

        return result == 0 ? 0 : -1;
    }

    return 0;
}

// -----------------------------------------------------------------------------
// Thread management
// -----------------------------------------------------------------------------
static void wait_for_threads()
{
    for (auto& thread : threads) {
        if (thread.joinable())
            thread.join();
    }

    threads.clear();
}

static void compile_shader_thread(ShaderTask* task)
{
    printf("%s = %s\n", task->output_binding_name.c_str(), task->output_var_name.c_str());

    bool success = false;

    if (compile_shader(task) == 0) {
        std::ifstream file(task->spirv_out, std::ios::binary | std::ios::ate);

        if (file) {
            std::streamsize file_size = file.tellg();

            if (file_size > 0) {
                file.seekg(0, std::ios::beg);
                std::vector<unsigned char> shader_data(static_cast<size_t>(file_size));

                if (file.read(reinterpret_cast<char*>(shader_data.data()), file_size)) {
                    spirvOut* output = &output_shaders[task->index];
                    output->data = std::move(shader_data);
                    output->c_var_name = task->output_var_name;
                    output->c_binding_name = task->output_binding_name;
                    success = true;
                }
                else {
                    fprintf(stderr, "Failed to read SPIR-V file: %s\n", task->spirv_out.c_str());
                }
            }
            else {
                fprintf(stderr, "Invalid SPIR-V file size: %s\n", task->spirv_out.c_str());
            }
        }
        else {
            fprintf(stderr, "Could not open SPIR-V file: %s\n", task->spirv_out.c_str());
        }
    }

    if (!success)
        ++failed_count;

    std::error_code ec;
    fs::remove(task->spirv_out, ec);

    if (ec)
        fprintf(stderr, "Could not remove temporary SPIR-V file %s: %s\n", task->spirv_out.c_str(), ec.message().c_str());
}

// -----------------------------------------------------------------------------
// Task creation
// -----------------------------------------------------------------------------

static void create_shader_task(
    const std::string& f_name,
    const char* stage,
    const char* out_var,
    const char* out_binding,
    const char* defines)
{
    if (task_count >= MAX_TASKS) {
        if (!task_limit_reached)
            fprintf(stderr, "Maximum shader task count reached!\n");

        task_limit_reached = true;
        return;
    }

    if (threads.size() >= MAX_THREADS)
        wait_for_threads();

    ShaderTask* task = &tasks[task_count];

    task->index = task_count;
    task->input_file = (glsl_root_path / f_name).string();
    task->spirv_out = (fs::path("spirv") /
        ("tmp_" + std::to_string(task_count + 1) + ".spv")).string();

    task->stage = stage;
    task->output_var_name = out_var;
    task->defines = defines ? defines : "";

    if (out_binding) {
        task->output_binding_name = out_binding;
        ++bind_shaders_count;
    }
    else {
        task->output_binding_name.clear();
    }

    threads.emplace_back(compile_shader_thread, task);

    ++task_count;
}

// -----------------------------------------------------------------------------
// Shader compiler
// -----------------------------------------------------------------------------

static void compile_and_convert_template_shaders( void )
{
    uint32_t i, j, k, l, m, n, o;
    std::string defines, name, ids, defines_cl, name_cl, ids_cl;

    const char* mode_flags[]       = { "-DUSE_CLX_IDENT", "-DUSE_FIXED_COLOR", };
    const char* mode_ids[]         = { "ident1", "fixed" };

    const char* light_flags[]       = { "", "-DUSE_LIGHT"};
    const char* light_ids[]         = { "", "light_"};

    const char* vbo_flags[]         = { "", "-DUSE_VBO_GHOUL2", "-DUSE_VBO_MDV" };
    const char* vbo_ids[]           = { "", "ghoul2_", "mdv_" };

    const char* tx_flags[]          = { "", "-DUSE_TX1", "-DUSE_TX2" };
    const char* tx_ids[]            = { "tx0", "tx1", "tx2" };

    const char* cl_flags[]          = { "", "-DUSE_CL1", "-DUSE_CL2" };
    const char* cl_ids[]            = { "", "cl", "cl" };

    const char* env_flags[]         = { "", "-DUSE_ENV" };
    const char* env_ids[]           = { "", "_env" };

    const char* fog_flags[]         = { "", "-DUSE_FOG" };
    const char* fog_ids[]           = { "", "_fog" };

    // fog only
    const char* fog_only_flags[]    = { "-DUSE_FOG_LINEAR", "-DUSE_FOG_EXP" };
    const char* fog_only_ids[]      = { "linear", "exp" };

    // single-texture fragment, depth-fragment
    create_shader_task("gen_frag.tmpl", "frag", "frag_tx0_df", NULL, "-DUSE_CLX_IDENT -DUSE_ATEST -DUSE_DF");

    //  compile lighting shader variations from templates
    create_shader_task( "light_vert.tmpl", "vert", "vert_light", NULL, "");
    create_shader_task( "light_vert.tmpl", "vert", "vert_light_fog", NULL, "-DUSE_FOG");
                        
    create_shader_task( "light_frag.tmpl", "frag", "frag_light", NULL, "");
    create_shader_task( "light_frag.tmpl", "frag", "frag_light_fog", NULL, "-DUSE_FOG");
                        
    create_shader_task( "light_frag.tmpl", "frag", "frag_light_line", NULL, "-DUSE_LINE");
    create_shader_task( "light_frag.tmpl", "frag", "frag_light_line_fog", NULL, "-DUSE_LINE -DUSE_FOG");

    // surface sprites
    create_shader_task( "surface_sprite_vert.tmpl", "vert", "vert_surface_sprites", NULL, "");
    create_shader_task( "surface_sprite_vert.tmpl", "vert", "vert_surface_sprites_fog", NULL, "-DUSE_FOG");
    
    create_shader_task( "surface_sprite_frag.tmpl", "frag", "frag_surface_sprites", NULL, "-DUSE_ATEST");
    create_shader_task( "surface_sprite_frag.tmpl", "frag", "frag_surface_sprites_fog", NULL, "-DUSE_ATEST -DUSE_FOG");

    std::string underscore = "";

    // fog-only shaders
    for ( i = 0; i < ARRAY_LEN(vbo_flags); ++i ) { // vbo
        for ( j = 0; j < ARRAY_LEN(fog_only_flags); ++j ) { // fog only mode
            defines = join_flags({ vbo_flags[i], fog_only_flags[j] });
            name    = "vert_fog_only_" + std::string(vbo_ids[i]) + fog_only_ids[j];
            ids     = join_indexes("vk.shaders.vert.fog", { i, j });

            create_shader_task("fog_vert.tmpl", "vert", name.c_str(), ids.c_str(), defines.c_str()); 
        }
    }

    for ( i = 0; i < ARRAY_LEN(fog_only_flags); ++i ) { // vbo
        defines = join_flags({ fog_only_flags[i] });
        name    = "frag_fog_only_" + std::string(fog_only_ids[i]);
        ids     = join_indexes("vk.shaders.frag.fog", { i });
        create_shader_task("fog_frag.tmpl", "frag", name.c_str(), ids.c_str(), defines.c_str());
    }

    // ident / fixed vertex shaders
    for ( i = 0; i < ARRAY_LEN(vbo_flags); ++i ) { // vbo
        for ( o = 0; o < ARRAY_LEN(light_flags); ++o ) { // light
            for ( j = 0; j < (ARRAY_LEN(tx_flags) - 1); ++j ) { // tx [0,1 only]
                for ( m = 0; m < ARRAY_LEN(mode_flags); ++m ) { // mode (ident / fixed)
                    for ( k = 0; k < ARRAY_LEN(env_flags); ++k ) { // env
                        for ( l = 0; l < ARRAY_LEN(fog_flags); ++l ) { // fog
                            defines = join_flags({ vbo_flags[i], light_flags[o], tx_flags[j], mode_flags[m], env_flags[k], fog_flags[l] });
                            name    = "vert_" + std::string(vbo_ids[i]) + light_ids[o] + tx_ids[j] + "_" + mode_ids[m] + env_ids[k] + fog_ids[l];
                            ids     = join_indexes("vk.shaders.vert." + std::string(mode_ids[m]), { i, o, j, k, l });

                            create_shader_task("gen_vert.tmpl", "vert", name.c_str(), ids.c_str(), defines.c_str());
                        }
                    }
                }
            }
        }
    }

    // ident / fixed fragment shaders
    for ( i = 0; i < ARRAY_LEN(vbo_flags); ++i ) { // vbo
        for ( o = 0; o < ARRAY_LEN(light_flags); ++o ) { // light
            for ( j = 0; j < (ARRAY_LEN(tx_flags) - 1); ++j) { // tx [0,1 only]
                for ( m = 0; m < ARRAY_LEN(mode_flags); ++m ) { // mode (ident / fixed)
                    for ( k = 0; k < ARRAY_LEN(fog_flags); ++k ) { // fog
                        defines = join_flags({ vbo_flags[i], light_flags[o], tx_flags[j], mode_flags[m], fog_flags[k] });

                        if ( j == 0 ) 
                            defines += " -DUSE_ATEST";

                        name    = "frag_" + std::string(vbo_ids[i]) + light_ids[o] + tx_ids[j] + "_" + mode_ids[m] + fog_ids[k];
                        ids     = join_indexes("vk.shaders.frag." + std::string(mode_ids[m]), { i, o, j, k });

                        create_shader_task("gen_frag.tmpl", "frag", name.c_str(), ids.c_str(), defines.c_str());
                    }
                }
            }
        }
    }



    // generic vertex shaders
    for ( i = 0; i < ARRAY_LEN(vbo_flags); ++i ) { // vbo
        defines = join_flags({ vbo_flags[i] });
        name    = "refraction_" + std::string(vbo_ids[i]);
        ids     = join_indexes("vk.shaders.refraction_vs", { i });
        create_shader_task("refraction.tmpl", "vert", name.c_str(), ids.c_str(), defines.c_str());
        for ( o = 0; o < ARRAY_LEN(light_flags); ++o ) { // light
            for ( j = 0; j < ARRAY_LEN(tx_flags); ++j ) { // tx
                for ( k = 0; k < ARRAY_LEN(env_flags); ++k ) { // env
                    for ( l = 0; l < ARRAY_LEN(fog_flags); ++l ) { // fog
                        defines = join_flags({ vbo_flags[i], light_flags[o], tx_flags[j], env_flags[k], fog_flags[l] });
                        name    = "vert_" + std::string(vbo_ids[i]) + light_ids[o] + tx_ids[j] + env_ids[k] + fog_ids[l];
                        ids     = join_indexes("vk.shaders.vert.gen", { i, o, j, 0, k, l });

                        create_shader_task("gen_vert.tmpl", "vert", name.c_str(), ids.c_str(), defines.c_str());

                        if ( j != 0 ) // tx
                        { 
                            defines_cl = join_flags({ vbo_flags[i], light_flags[o], tx_flags[j], cl_flags[j], env_flags[k], fog_flags[l] });
                            name_cl    = "vert_" + std::string(vbo_ids[i]) + light_ids[o] + tx_ids[j] + "_" + cl_ids[j] + env_ids[k] + fog_ids[l];
                            ids_cl     = join_indexes("vk.shaders.vert.gen", { i, o, j, 1, k, l });

                            create_shader_task("gen_vert.tmpl", "vert", name_cl.c_str(), ids_cl.c_str(), defines_cl.c_str());
                        }
                    }
                }
            }
        }
    }

    // generic fragment shaders
    for ( i = 0; i < ARRAY_LEN(vbo_flags); ++i ) { // vbo
        for ( o = 0; o < ARRAY_LEN(light_flags); ++o ) { // light
            for ( j = 0; j < ARRAY_LEN(tx_flags); ++j) { // tx
                for ( k = 0; k < ARRAY_LEN(fog_flags); ++k ) { // fog
                    defines = join_flags({ vbo_flags[i], light_flags[o], tx_flags[j], fog_flags[k] });

                    if ( j == 0 ) 
                        defines += " -DUSE_ATEST";

                    name    = "frag_" + std::string(vbo_ids[i]) + light_ids[o] + tx_ids[j] + fog_ids[k];
                    ids     = join_indexes("vk.shaders.frag.gen", { i, o, j, 0, k });

                    create_shader_task("gen_frag.tmpl", "frag", name.c_str(), ids.c_str(), defines.c_str());

                    if ( j != 0 ) // tx
                    { 
                        defines_cl  = join_flags({ vbo_flags[i], light_flags[o], tx_flags[j], cl_flags[j], fog_flags[k] });
                        name_cl     = "frag_" + std::string(vbo_ids[i]) + light_ids[o] + tx_ids[j] + "_" + cl_ids[j] + fog_ids[k];
                        ids_cl      = join_indexes("vk.shaders.frag.gen", { i, o, j, 1, k });

                        create_shader_task("gen_frag.tmpl", "frag", name_cl.c_str(), ids_cl.c_str(), defines_cl.c_str());
                    }
                }
            }
        }
    }
}

static void compile_and_convert_individual_shaders( void )
{
    const char *stages[] = { "vert", "frag", "geom", "comp" };
    const char *stage_exts[] = { ".vert", ".frag", ".geom", ".comp" };

    std::error_code ec;

    if (!fs::exists(glsl_root_path, ec) || !fs::is_directory(glsl_root_path, ec)) {
        fprintf(stderr, "GLSL directory does not exist: %s\n", glsl_root_path.string().c_str() );

        ++failed_count;
        return;
    }

    // Collect files first to ensure deterministic ordering.
    std::vector<fs::path> files;

    for (const auto& entry : fs::directory_iterator(glsl_root_path)) {
        if (entry.is_regular_file())
            files.push_back(entry.path());
    }

    std::sort(files.begin(), files.end());

    for (size_t i = 0; i < ARRAY_LEN(stages); ++i) {
        for (const auto& file : files) {
            if (file.extension() != stage_exts[i])
                continue;

            const std::string base_name = file.stem().string();
            const std::string out_var   = base_name + "_" + stages[i] + "_spv";

            create_shader_task( file.filename().string(), stages[i], out_var.c_str(), nullptr, "");
        }
    }
}

static void compile_and_convert_shaders( void ) 
{
    compile_and_convert_individual_shaders();
    compile_and_convert_template_shaders();

    wait_for_threads();
}

// -----------------------------------------------------------------------------
// Write shader data
// -----------------------------------------------------------------------------

static void write_all_shaders_to_file( const char *out_file )
{
    uint32_t i, written_count;
    size_t j;
    spirvOut *output;
    FILE *f_out;

    f_out = fopen(out_file, "wb");
    
    if ( !f_out ) {
        fprintf( stderr, "Could not open output file for writing: %s\n", out_file );
        return;
    }

    const size_t line_length = 16;
    written_count = 0;

    for ( i = 0; i < task_count; ++i )
    {
        output = &output_shaders[i];

        if (output->data.empty())
            continue;

        const size_t size = output->data.size();

        fprintf(f_out,
            "const unsigned char %s[%zu] = {\n\t",
            output->c_var_name.c_str(),
            size
        );

        for ( j = 0; j < size; ++j ) 
        {
            fprintf(f_out, "0x%.2X", output->data[j]);

            if (j + 1 < size) {
                if ((j + 1) % line_length)
                    fputs(", ", f_out);
                else
                    fputs(",\n\t", f_out);
            }
        }

        fputs("\n};\n", f_out);

        ++written_count;
    }

    fclose( f_out );

    printf("written %u shaders to %s\n\n", written_count, out_file );
}

static void write_all_shaders_bindings_to_file( const char *out_file ) 
{
    uint32_t i;
    spirvOut *output;
    FILE *f_out;

    f_out = fopen(out_file, "wb");
    
    if ( !f_out ) {
        fprintf(stderr, "Could not open output file for writing: %s\n", out_file);
        return;
    }

    fprintf( f_out, "// this file is autogenerated during shader compilation\n" );
    fprintf( f_out, "static void vk_set_shader_name( VkShaderModule shader, const char *name ) {\n" );
    fprintf( f_out, "    VK_SET_OBJECT_NAME( shader, name, VK_DEBUG_REPORT_OBJECT_TYPE_SHADER_MODULE_EXT );\n" );
    fprintf( f_out, "}\n" );
    fprintf( f_out, "void vk_bind_generated_shaders( void ){\n" );

    uint32_t bound_shaders_count = 0;

    for ( i = 0; i < task_count; ++i ) 
    {
        output = &output_shaders[i];

        if ( output->data.empty() )
            continue;

        if ( output->c_binding_name.empty() )
            continue;

        fprintf( f_out, "    %s = SHADER_MODULE( %s );\n", output->c_binding_name.c_str(), output->c_var_name.c_str() );
        fprintf( f_out, "    vk_set_shader_name( %s, \"%s\" );\n", output->c_binding_name.c_str(), output->c_var_name.c_str() );

        ++bound_shaders_count;
    }

    fprintf( f_out, "}\n" );
    fclose( f_out );

    printf( "written %u of %u bindings to %s\n", bound_shaders_count, bind_shaders_count, out_file );
}

int main( int argc, const char* argv[] )
{
    if (argc < 5) {
        fprintf(stderr, "Usage: %s <glsl_path> <validator_path> <out_data> <out_bindings>\n", argv[0] );
        return 1;
    }

    glsl_root_path = argv[1];
    glsl_lang_validator = argv[2];

    out_data_path = argv[3];
    out_bindings_path = argv[4];

    if (!set_glsl_spirv_compiler_env(glsl_lang_validator))
        return 1;

    printf("glsl path: %s\n", glsl_root_path.string().c_str());
    printf("glsl compiler: %s\n", compiler.base_path.c_str());
    printf("out data: %s\n", out_data_path.string().c_str());
    printf("out bindings: %s\n\n", out_bindings_path.string().c_str());

    // Verify compiler exists / is executable.
    {
        std::vector<std::string> args = {
            compiler.base_path,
            "--version"
        };

        if (run_process(args) != 0) {
            fprintf(stderr,
                "Could not execute GLSL compiler: %s\n",
                compiler.base_path.c_str()
            );

            return 1;
        }
    }

    // Create output directories.
    std::error_code ec;
    fs::create_directories("spirv", ec);
    if ( ec ) {
        fprintf(stderr,"Could not create SPIR-V directory: %s\n", ec.message().c_str() );
        return 1;
    }

    if ( !out_data_path.parent_path().empty() )
        fs::create_directories( out_data_path.parent_path() );

    if ( !out_bindings_path.parent_path().empty() )
        fs::create_directories( out_bindings_path.parent_path() );

    // Remove previous generated files.
    fs::remove(out_data_path, ec);
    fs::remove(out_bindings_path, ec);

    // Compile shaders.
    compile_and_convert_shaders();

    printf("\nresult:\n");
    write_all_shaders_bindings_to_file( out_bindings_path.string().c_str() );
    write_all_shaders_to_file( out_data_path.string().c_str() );

    const uint32_t failures = failed_count.load();
    printf("succeeded: %u of %u\n\n", task_count - failures, task_count );

    if (task_limit_reached)
        return 1;

    return failures == 0 ? 0 : 1;
}
