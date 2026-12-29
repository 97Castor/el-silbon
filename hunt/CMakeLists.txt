cmake_minimum_required(VERSION 3.21)
project(ElSilbonHunt CXX RC)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")  # no VC++ redist needed

file(STRINGS ../figure/Cargo.toml version REGEX "^version")
string(REGEX MATCH "[0-9.]+" version "${version}")
string(REPLACE "." "," numbers "${version}")

add_library(ElSilbon SHARED src/hunt.cpp src/version.rc)
set_target_properties(ElSilbon PROPERTIES SUFFIX ".asi")
target_include_directories(ElSilbon PRIVATE SDK/inc)
target_link_libraries(ElSilbon PRIVATE "${CMAKE_SOURCE_DIR}/SDK/lib/ViceHook.lib")
target_compile_definitions(ElSilbon PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS EL_VERSION="${version}" EL_NUMBERS=${numbers},0)
target_compile_options(ElSilbon PRIVATE $<$<COMPILE_LANGUAGE:CXX>:/W4 /WX /utf-8>)
target_link_options(ElSilbon PRIVATE /PDBALTPATH:ElSilbon.pdb)  # no path of this computer in it

# A small world of its own to try the hunt in, with no game: world.exe ElSilbon.asi (test/world.cpp)
add_library(world_vicehook SHARED test/world.cpp)
add_executable(world test/run.cpp)
foreach(t world_vicehook world)
  set_target_properties(${t} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/world$<0:>" ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/world/lib$<0:>")
  target_compile_definitions(${t} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN _CRT_SECURE_NO_WARNINGS)
  target_compile_options(${t} PRIVATE /W4 /utf-8 /O2)
endforeach()
set_target_properties(world_vicehook PROPERTIES OUTPUT_NAME ViceHook)
