cmake_minimum_required(VERSION 3.25)
project(skyrim-render-core VERSION 0.1.0 LANGUAGES CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)

option(RENDER_CORE_BUILD_TESTS "Build the tests" ${PROJECT_IS_TOP_LEVEL})
option(RENDER_CORE_IMAGES "Build render::images (PNG and BC7 files, needs DirectXTex)" ${PROJECT_IS_TOP_LEVEL})

# No CommonLib and no UI framework in here.
add_library(render_core STATIC
    src/Async.cpp src/Camera.cpp src/Device.cpp src/Geometry.cpp src/Renderer.cpp src/StateGuard.cpp src/Surface.cpp)
add_library(render::core ALIAS render_core)
set_target_properties(render_core PROPERTIES EXPORT_NAME core OUTPUT_NAME render_core)
target_compile_features(render_core PUBLIC cxx_std_23)
target_compile_definitions(render_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(render_core PRIVATE /W4 /permissive- /utf-8)
target_include_directories(render_core PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>" "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(render_core PUBLIC d3d11 PRIVATE d3dcompiler)

set(RENDER_CORE_TARGETS render_core)
if(RENDER_CORE_IMAGES)
    find_package(directxtex CONFIG REQUIRED)
    add_library(render_images STATIC src/Save.cpp)
    add_library(render::images ALIAS render_images)
    set_target_properties(render_images PROPERTIES EXPORT_NAME images OUTPUT_NAME render_images)
    target_compile_options(render_images PRIVATE /W4 /permissive- /utf-8)
    target_link_libraries(render_images PUBLIC render_core PRIVATE Microsoft::DirectXTex ole32)
    list(APPEND RENDER_CORE_TARGETS render_images)
endif()

# add_subdirectory() users get the same render_core_add_game_layer() as package users.
set(RENDER_CORE_GAME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/game" CACHE INTERNAL "Game layer sources")
include(cmake/RenderCoreGame.cmake)

install(TARGETS ${RENDER_CORE_TARGETS} EXPORT skyrim-render-coreTargets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
if(NOT RENDER_CORE_IMAGES)
    install(CODE "file(REMOVE \"\$ENV{DESTDIR}\${CMAKE_INSTALL_PREFIX}/${CMAKE_INSTALL_INCLUDEDIR}/render/Save.h\")")
endif()
install(DIRECTORY game/ DESTINATION ${CMAKE_INSTALL_DATADIR}/skyrim-render-core/game)
install(EXPORT skyrim-render-coreTargets NAMESPACE render:: DESTINATION ${CMAKE_INSTALL_DATADIR}/skyrim-render-core)
configure_package_config_file(cmake/skyrim-render-coreConfig.cmake.in skyrim-render-coreConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_DATADIR}/skyrim-render-core PATH_VARS CMAKE_INSTALL_DATADIR)
write_basic_package_version_file(skyrim-render-coreConfigVersion.cmake COMPATIBILITY SameMinorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/skyrim-render-coreConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/skyrim-render-coreConfigVersion.cmake" cmake/RenderCoreGame.cmake
    DESTINATION ${CMAKE_INSTALL_DATADIR}/skyrim-render-core)

if(RENDER_CORE_BUILD_TESTS)
    set(RENDER_CORE_TESTS camera parity flow)
    if(RENDER_CORE_IMAGES)
        list(APPEND RENDER_CORE_TESTS save)
    endif()
    foreach(name IN LISTS RENDER_CORE_TESTS)
        add_executable(${name}_tests tests/${name}_tests.cpp)
        target_include_directories(${name}_tests PRIVATE tests)
        target_link_libraries(${name}_tests PRIVATE render::core)
        target_compile_options(${name}_tests PRIVATE /utf-8)
        add_test(NAME ${name} COMMAND ${name}_tests)
    endforeach()
    if(RENDER_CORE_IMAGES)
        target_link_libraries(save_tests PRIVATE render::images Microsoft::DirectXTex)
    endif()
endif()
