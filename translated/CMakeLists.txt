# The game's own code, translated to C for processors that aren't a PowerPC. First for the PC. See docs/switch-android-plan.md
#
#   cmake -S . -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j8
#
# It needs your own disc in ../private/disc, and fsa-decomp in ../private/fsa-decomp
cmake_minimum_required(VERSION 3.20)
project(four-swords C CXX)
add_subdirectory(gcn-recomp)
gcn_add_game(
  NAME four-swords
  TITLE "Four Swords Adventures"
  LABEL "Four Swords Adventures: Reunited"
  DISC_ID G4SE01
  DOL_SHA1 d86b3d9f785566e34264035e140ef3daf3cc19f0
  SYMBOLS ${CMAKE_SOURCE_DIR}/../private/fsa-decomp/config/G4SE01/symbols.txt
  TABLES ${CMAKE_SOURCE_DIR}/tables
  IMAGE_DIR ${CMAKE_SOURCE_DIR}/../private/disc
  FPS 60
  SOURCES ${CMAKE_SOURCE_DIR}/source/gbas.cpp ${CMAKE_SOURCE_DIR}/source/game-hooks.cpp
    ${CMAKE_SOURCE_DIR}/source/card.cpp ${CMAKE_SOURCE_DIR}/source/movies.cpp ${CMAKE_SOURCE_DIR}/source/maps.cpp ${CMAKE_SOURCE_DIR}/source/clouds.cpp ${CMAKE_SOURCE_DIR}/source/tests.cpp)

file(GLOB GBA_SOURCES ${CMAKE_SOURCE_DIR}/../gba/src/*.cpp)
add_library(gba STATIC ${GBA_SOURCES})
set_target_properties(gba PROPERTIES CXX_STANDARD 17)
target_compile_options(gba PRIVATE -Ofast)
if(NINTENDO_SWITCH OR WEBOS OR WIN32)
  set(BIOS_FILE gba_bios.bin)
else()
  set(BIOS_FILE ${CMAKE_SOURCE_DIR}/../private/bios/gba_bios.bin)
endif()
foreach(target four-swords four-swords_bench)
  if(TARGET ${target})
    target_link_libraries(${target} PRIVATE gba)
    target_compile_definitions(${target} PRIVATE FOUR_SWORDS_BIOS_FILE="${BIOS_FILE}")
  endif()
endforeach()

# Only the TV needs this. It leaves squares of the clouds out that are outside the picture
option(FOUR_SWORDS_FAST_CLOUDS "Skip clouds that can't be seen, unless choices.txt says not to" ${WEBOS})
if(FOUR_SWORDS_FAST_CLOUDS)
  foreach(target four-swords four-swords_bench)
    if(TARGET ${target})
      target_compile_definitions(${target} PRIVATE FOUR_SWORDS_FAST_CLOUDS)
    endif()
  endforeach()
endif()

# What needs a window. The benchmark has none
if(TARGET four-swords)
  foreach(file tv device-tv players menu choices screensaver controls-sdl controls-switch)
    target_sources(four-swords PRIVATE ${CMAKE_SOURCE_DIR}/source/${file}.cpp)
  endforeach()
  set(LETTERS ${CMAKE_SOURCE_DIR}/../app/source/graphics/letters.bin)
  target_compile_definitions(four-swords PRIVATE FOUR_SWORDS_LETTERS="${LETTERS}")
  set_source_files_properties(source/tv.cpp PROPERTIES OBJECT_DEPENDS ${LETTERS})
endif()

if(WIN32)
  enable_language(RC)
  target_sources(four-swords PRIVATE ${CMAKE_SOURCE_DIR}/windows.rc)
endif()
if(NINTENDO_SWITCH)
  nx_generate_nacp(OUTPUT four-swords.nacp NAME "Four Swords Adventures: Reunited" AUTHOR "Reunited" VERSION "4.0.0")
  nx_create_nro(four-swords NACP four-swords.nacp)
endif()
