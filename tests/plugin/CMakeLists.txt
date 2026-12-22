# RenderCoreTest.dll: tries the library in the game. Not part of the package.
# Point COMMONLIB_SOURCE_DIR at a CommonLib checkout (alandtse/CommonLibVR, branch ng).
cmake_minimum_required(VERSION 3.25)
set(COMMONLIB_SOURCE_DIR "" CACHE PATH "CommonLib checkout")
project(RenderCoreTest LANGUAGES CXX)
set(CMAKE_CXX_STANDARD 23)

set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_SE OFF CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_AE ON CACHE BOOL "" FORCE)
set(ENABLE_SKYRIM_VR OFF CACHE BOOL "" FORCE)
set(SKSE_SUPPORT_PATCH_SAFETY OFF CACHE BOOL "" FORCE)
set(COMMONLIB_ENABLE_IPO OFF CACHE BOOL "" FORCE)
add_subdirectory("${COMMONLIB_SOURCE_DIR}" commonlib)
set(RENDER_CORE_IMAGES ON)
add_subdirectory(../.. render-core)

add_library(RenderCoreTest SHARED main.cpp)
target_compile_options(RenderCoreTest PRIVATE /W4 /utf-8 /Zc:preprocessor)
target_compile_definitions(RenderCoreTest PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(RenderCoreTest PRIVATE CommonLibSSE render::images)
render_core_add_game_layer(RenderCoreTest COMMONLIB CommonLibSSE)
