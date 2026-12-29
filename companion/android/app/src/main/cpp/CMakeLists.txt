cmake_minimum_required(VERSION 3.22)
project(companion CXX)
set(CMAKE_CXX_STANDARD 20)
add_library(companion SHARED companion.cpp)
target_compile_options(companion PRIVATE -O2 -fwrapv -Wall)
target_link_libraries(companion aaudio jnigraphics log)
target_link_options(companion PRIVATE -Wl,-z,max-page-size=16384) # Android 15+ wants 16 KB pages
