# LG TVs with webOS: 32-bit ARM, with the webosbrew toolchain in WEBOS_SDK
include($ENV{WEBOS_SDK}/share/buildroot/toolchainfile.cmake)
set(WEBOS ON)
add_compile_definitions(__WEBOS__)
# SDL comes along in the package, and the TV's own C++ library is too old
set(CMAKE_BUILD_RPATH "$ORIGIN/lib")
add_link_options(-static-libstdc++ -static-libgcc)
link_libraries(pthread rt dl)
