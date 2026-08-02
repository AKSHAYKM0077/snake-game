cmake_minimum_required(VERSION 3.16)
project(SnakeWasm LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Build the browser page as "index.html" so Vercel serves it at the site root.
add_executable(index src/main.cpp)
set_target_properties(index PROPERTIES SUFFIX ".html")

# SDL2 is provided by Emscripten's ports (fetched automatically).
target_compile_options(index PRIVATE "SHELL:-sUSE_SDL=2" -O2)
target_link_options(index PRIVATE
    "SHELL:-sUSE_SDL=2"
    "SHELL:-sWASM=1"
    "SHELL:-sALLOW_MEMORY_GROWTH=1"
    -O2
    "SHELL:--shell-file ${CMAKE_SOURCE_DIR}/shell.html")
