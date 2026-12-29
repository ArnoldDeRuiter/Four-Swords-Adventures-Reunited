# LG TVs with webOS: 32-bit ARM, with the webosbrew toolchain in WEBOS_SDK
include($ENV{WEBOS_SDK}/share/buildroot/toolchainfile.cmake)
set(WEBOS ON)
add_compile_definitions(__WEBOS__)
# SDL comes along in the package, and the TV's own C++ library is too old
set(CMAKE_BUILD_RPATH "$ORIGIN/lib")
add_link_options(-static-libstdc++ -static-libgcc)
link_libraries(pthread rt dl)
# The toolchain's own choice is a Cortex-A9. TVs with OpenGL ES 3.2 have 64-bit processors, which know more instructions in 32-bit programs as well
add_compile_options(-mcpu=cortex-a53 -mtune=cortex-a76 -mfpu=auto -ffp-contract=off)
# The game's memory: a program begins at 0 and libraries come down from 0xC0000000, so this gigabyte is free at the start
set(GCN_MEM_BASE 0x40000000u)
