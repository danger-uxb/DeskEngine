cmake_minimum_required(VERSION 3.16)
project(DeskEngine CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(SDL2_MINGW_ROOT)
  # The SDL2 MinGW development package's CMake files carry build-machine paths,
  # so define the targets directly from the unpacked folder.
  add_library(SDL2::SDL2 SHARED IMPORTED)
  set_target_properties(SDL2::SDL2 PROPERTIES
    IMPORTED_LOCATION "${SDL2_MINGW_ROOT}/bin/SDL2.dll"
    IMPORTED_IMPLIB "${SDL2_MINGW_ROOT}/lib/libSDL2.dll.a"
    INTERFACE_INCLUDE_DIRECTORIES "${SDL2_MINGW_ROOT}/include/SDL2")
  add_library(SDL2::SDL2main STATIC IMPORTED)
  set_target_properties(SDL2::SDL2main PROPERTIES
    IMPORTED_LOCATION "${SDL2_MINGW_ROOT}/lib/libSDL2main.a"
    INTERFACE_LINK_LIBRARIES "mingw32")
else()
  find_package(SDL2 REQUIRED CONFIG)
endif()

set(ENGINE_SOURCES src/daw.cpp src/palette.cpp src/worldgen.cpp src/worldfill.cpp src/play.cpp src/play_script.cpp src/play_combat.cpp src/ini.cpp src/savegame.cpp src/audio.cpp src/pixelscale.cpp)

add_executable(deskengine WIN32 src/main.cpp ${ENGINE_SOURCES})
if(MINGW)
  target_link_libraries(deskengine PRIVATE mingw32 SDL2::SDL2main SDL2::SDL2 winmm ole32)
elseif(TARGET SDL2::SDL2main)
  target_link_libraries(deskengine PRIVATE SDL2::SDL2main SDL2::SDL2)
else()
  target_link_libraries(deskengine PRIVATE SDL2::SDL2)
endif()

add_executable(layout_dump tools/layout_dump.cpp src/worldgen.cpp)

if(MINGW)
  target_link_options(deskengine PRIVATE -static-libgcc -static-libstdc++)
  target_link_options(layout_dump PRIVATE -static-libgcc -static-libstdc++ -static)
endif()
