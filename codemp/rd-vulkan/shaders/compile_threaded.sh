#!/bin/bash
set -e

tools_dir=tools
bh="$tools_dir/compile_threaded"
bh_cpp="$tools_dir/compile_threaded.cpp"

mkdir -p "$tools_dir"

g++ -std=c++17 -pthread -Wall -Wextra -o "$bh" "$bh_cpp"

glsl="glsl/"
cl="$(command -v glslangValidator)" # sudo apt install glslang-tools
outf="spirv/shader_data.c"
outfb="spirv/shader_binding.c"

"$bh" "$glsl" "$cl" "$outf" "$outfb"