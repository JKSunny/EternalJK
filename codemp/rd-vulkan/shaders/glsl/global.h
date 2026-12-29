#ifndef SHADER_SHARED_H
#define SHADER_SHARED_H

#ifndef GLOBAL_SHADER_C
	#define GLSL
    #define USE_VK_PBR
    #define USE_VK_IMGUI
    #define USE_RTX  
#endif

#ifdef GLSL
    #define VK_DLIGHT_GPU

    #define M_PI 3.1415926535897932384626433832795
    #define M_HALF_PI 1.57079632679

    #if defined(USE_LIGHTMAP) || defined(USE_LIGHT_VECTOR) || defined(USE_LIGHT_VERTEX)
	    #define USE_LIGHT
    #endif

    #if defined(USE_LIGHT) && !defined(USE_FAST_LIGHT)
	    #define PER_PIXEL_LIGHTING 
    #endif
#endif

#if defined(USE_VBO_GHOUL2) || defined(USE_VBO_MDV)
	#define USE_VBO_MODEL
#endif

// descriptor idx
#define VK_DESC_STORAGE					0
#define VK_DESC_UNIFORM					0
#define VK_DESC_TEXTURE0				1
#define VK_DESC_TEXTURE1				2
#define VK_DESC_TEXTURE2				3
#define VK_DESC_FOG_COLLAPSE			4
#ifdef USE_VK_PBR
#define VK_DESC_PBR_BRDFLUT				5
#define VK_DESC_PBR_NORMAL				6
#define VK_DESC_PBR_PHYSICAL			7
#define VK_DESC_PBR_CUBEMAP				8
#define VK_DESC_PBR_DELUXE				9
#define VK_DESC_READBACK				10
//#define VK_DESC_PBR_IRRADIANCE		10
#define VK_DESC_COUNT					11	// use 11 for irradiance testing
#else
#define VK_DESC_COUNT					5
#endif

#define VK_DESC_TEXTURE_BASE			VK_DESC_TEXTURE0
#define VK_DESC_FOG_ONLY				VK_DESC_TEXTURE1
#define VK_DESC_FOG_DLIGHT				VK_DESC_TEXTURE1

// uniform binding idx
#define VK_DESC_UNIFORM_MAIN_BINDING		0
#define VK_DESC_UNIFORM_CAMERA_BINDING		1
#define VK_DESC_UNIFORM_LIGHT_BINDING		2
#define VK_DESC_UNIFORM_ENTITY_BINDING		3
#define VK_DESC_UNIFORM_BONES_BINDING		4
#define VK_DESC_UNIFORM_FOGS_BINDING		5
#define VK_DESC_UNIFORM_GLOBAL_BINDING		6
#define VK_DESC_UNIFORM_COUNT				7

#ifdef GLSL
    #ifdef USE_TX2
	    #define USE_TX1
    #endif

    #ifdef USE_CL2
	    #define USE_CL1
    #endif

    #define STRUCT(content, name) struct name { content };
    #define INT(n)		int n;
    #define UINT(n)		uint n;
    #define FLOAT(n)	float n;
    #define VEC2(n)		vec2 n;
    #define VEC3(n)		vec3 n;
    #define VEC4(n)		vec4 n;
    #define MAT4(n)		mat4 n;
    #define MAT4X3(n)	mat4x3 n;
    #define MAT3X4(n)	mat3x4 n;
    #define UVEC2(n)	uvec2 n;
    #define UVEC3(n)	uvec3 n;
    #define UVEC4(n)	uvec4 n;
	#define IVEC3(n)	ivec3 n;
	#define IVEC4(n)	ivec4 n;
    #define PAD1(n)
    #define PAD2(n)
    #define PAD3(n)

    #ifdef USE_RTX
        #define BOOL(n)		bool n;
        #define uint32_t	uint
        #define MAX_LIGHT_STYLES 64
    #endif
#else
    #define STRUCT(content, name) typedef struct { content } name;
    #define INT(n)		int32_t n;
    #define UINT(n)		unsigned int n;
    #define FLOAT(n)	float n;
    #define VEC2(n)		vec2_t n;
    #define VEC3(n)		vec3_t n;
    #define VEC4(n)		vec4_t n;
    #define MAT4(n)		mat4_t n;
    #define MAT3X4(n)	mat3x4_t n;
    #define UVEC2(n)	unsigned int n[2];
    #define UVEC3(n)	unsigned int n[3];
    #define UVEC4(n)	unsigned int n[4];
	#define IVEC3(n)	ivec3_t n;
	#define IVEC4(n)	ivec4_t n;
    #define PAD1(n)     int n;
    #define PAD2(n)     vec2_t n;
    #define PAD3(n)     vec3_t n;

    #ifdef USE_RTX
        #define MAT4X3(n)	float n[12];
        #define BOOL(n)		unsigned int n;
    #endif
#endif

// readback
#define MAX_READBACK_COUNT 128

#define READBACK_ENTRY_T(n) vkReadbackEntry_t n;
STRUCT (  
    FLOAT	( depth )
    UINT	( shaderIndex )
, vkReadbackEntry_t )

STRUCT (  
    UINT	            ( count )
    READBACK_ENTRY_T	( entry[MAX_READBACK_COUNT] )
, vkReadback_t )

// entity
STRUCT (
    VEC4	( ambientLight )
    VEC4	( directedLight )
    VEC4	( localLightOrigin )
    VEC4	( localViewOrigin )
    MAT4	( modelMatrix )
, vkUniformEntity_t )

// non-vbo entity fallback
STRUCT(
    MAT4(modelMatrix)
, vkEntityMatrix_t)

// bones
STRUCT(
    MAT3X4( boneMatrices[72] )
, vkUniformBones_t)

// camera
STRUCT(
    VEC4( viewOrigin )
, vkUniformCamera_t)

// fog
#define FOG_ENTRY_T(n) vkUniformFogEntry_t n;

STRUCT (
    VEC4	( plane )
    VEC4	( color )
    FLOAT	( depthToOpaque )
    INT 	( hasPlane )
    PAD2	( pad0 )
, vkUniformFogEntry_t )

STRUCT (
	INT		        ( num_fogs )
    PAD3	        ( pad0 )
    FOG_ENTRY_T     ( fogs[256] ) // MAX_MAP_FOGS; shared layout stays below the 16 KiB Vulkan UBO minimum
, vkUniformFog_t )

#undef FOG_ENTRY_T

// surface sprites
STRUCT (
    VEC2	( fxGrow )
    FLOAT	( fxDuration )
    FLOAT	( fadeStartDistance )
    FLOAT	( fadeEndDistance )
    FLOAT	( fadeScale )
    FLOAT	( wind )
    FLOAT	( windIdle )
    FLOAT	( fxAlphaStart )
    FLOAT	( fxAlphaEnd )
    PAD2	( pad0 )
, SurfaceSpriteBlock )

// global
STRUCT (
    VEC4	( matrix )
    VEC4	( offTurb )
, vktcMod_t )

STRUCT (
    VEC3	( vector0 )
    PAD1    ( pad0 )
    VEC3	( vector1 )
    INT	    ( type )
, vktcGen_t )

#if defined(PER_PIXEL_LIGHTING) || defined(USE_LIGHT_VECTOR) || defined(USE_VBO_MODEL) || defined(IS_REFRACTION_GLSL)
    #define TCMOD_T(n)          vktcMod_t n;
    #define TCGEN_T(n)          vktcGen_t n;
    #define BUMDLE_T(n)         vkBundle_t n;
    #define DISINTEGRATION_T(n) vkDisintegration_t n;
    #define DEFORM_T(n)         vkDeform_t n;

    STRUCT (
        VEC4	( baseColor )
        VEC4	( vertColor )
        TCMOD_T	( tcMod )
        TCGEN_T	( tcGen )
        INT	    ( rgbGen )
        INT	    ( alphaGen )
        INT	    ( numTexMods )
        PAD1    ( pad0 )
    , vkBundle_t )

    STRUCT (
        VEC3	( origin )
        FLOAT	( threshold )
    , vkDisintegration_t )

    STRUCT (
	    FLOAT	( base )
	    FLOAT	( amplitude )
	    FLOAT	( phase )
	    FLOAT	( frequency )

	    VEC3	( vector )
	    FLOAT	( time )

	    INT		( type )
	    INT		( func )
        PAD2    ( pad0 )
    , vkDeform_t )

    STRUCT (
        BUMDLE_T            ( bundle[3] )
        DISINTEGRATION_T    ( disintegration )
        DEFORM_T            ( deform )
        FLOAT               ( portalRange )
        FLOAT               ( parallaxBias )
        PAD2                ( pad0 )
		VEC4				( specularScale )
		VEC4				( normalScale )
        VEC4                ( cubemapInfo )
    , vkUniformGlobal_t )

    #undef TCMOD_T
    #undef TCGEN_T
    #undef BUMDLE_T
    #undef DISINTEGRATION_T
    #undef DEFORM_T
#endif

// light
#ifdef VK_DLIGHT_GPU
    #define LIGHT_ENTRY_T(n) vkUniformLightEntry_t n;

    STRUCT (
	    VEC4				( origin )
	    VEC3				( color )
	    FLOAT				( radius )
    , vkUniformLightEntry_t )

    STRUCT (
	    UINT				( num_lights )
        PAD3                ( pad0 )
	    LIGHT_ENTRY_T		( light[64] )
    , vkUniformLight_t )

    #undef LIGHT_ENTRY_T
#else
    STRUCT (  
	    VEC4				( item )
    , vkUniformLight_t )
#endif


// depth extract
// ~sunny, implement z-prepass later. see issue: #68
STRUCT (
	VEC4	( projection )
    VEC2    ( inv_size )
    VEC2    ( pad0 )
, vkExtractDepth_t )

// SSAO
STRUCT (
	VEC4	( projection )

    VEC2    ( texture_scale )   // aka pad0
    FLOAT   ( frame_noise )
	FLOAT	( radius )

	FLOAT	( bias )
	FLOAT	( intensity )
	FLOAT	( power )
	FLOAT	( samples )

	FLOAT	( reverse_depth )
	FLOAT	( inv_width )
	FLOAT	( inv_height )
	FLOAT	( depth_falloff )

	UINT	( mode )
	UINT	( slices )
	UINT	( steps )
, vkExtractSSAO_t )

STRUCT (  
    VEC4	( projection )

    VEC2    ( texture_scale )   // aka pad0
    FLOAT	( depth_radius )
    FLOAT	( depth_sharpness )

    FLOAT	( inv_width )
    FLOAT	( inv_height )
, vkBlurSSAO_t )

// lightgrid
#define LIGHTGRID_DEBUG_MODE_DISABLED   0
#define LIGHTGRID_DEBUG_MODE_AMBIENT    1
#define LIGHTGRID_DEBUG_MODE_DIRECTED   2
#define LIGHTGRID_DEBUG_MODE_DIRECTION  3
#define LIGHTGRID_DEBUG_MODE_COUNT      4

STRUCT (
    VEC4	( ambientLight )
    VEC4	( directedLight )
    VEC4	( lightDir )
, vkLightGridSample_t )
#endif

#if !defined(GLSL) && !defined(USE_RTX)
    #undef STRUCT
#endif