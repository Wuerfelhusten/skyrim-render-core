cmake_minimum_required(VERSION 3.25)
project(skyrim-render-core VERSION 0.1.0 LANGUAGES CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

# On by default only when this is the project itself, not inside a plugin.
option(RENDER_CORE_BUILD_TESTS "Build the tests" ${PROJECT_IS_TOP_LEVEL})
option(RENDER_CORE_IMAGES "Build render::images (PNG and BC7 files, needs DirectXTex)" ${PROJECT_IS_TOP_LEVEL})
option(RENDER_CORE_INSTALL "Create the install rules" ${PROJECT_IS_TOP_LEVEL})

function(render_core_library a_target a_export)
    add_library(render::${a_export} ALIAS ${a_target})
    set_target_properties(${a_target} PROPERTIES EXPORT_NAME ${a_export})
    target_compile_features(${a_target} PUBLIC cxx_std_23)
    # PRIVATE: they would change what windows.h means in the plugin's own sources.
    target_compile_definitions(${a_target} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_compile_options(${a_target} PRIVATE /W4 /permissive- /utf-8)
endfunction()

# No CommonLib and no UI framework in here.
add_library(render_core STATIC
    src/Async.cpp
    src/Camera.cpp
    src/Decode.cpp
    src/DecodeMaterial.cpp
    src/Device.cpp
    src/Geometry.cpp
    src/KeyShadow.cpp
    src/MaskProbe.cpp
    src/Renderer.cpp
    src/StateGuard.cpp
    src/StudioCube.cpp
    src/Surface.cpp)
render_core_library(render_core core)
target_include_directories(render_core PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>" "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(render_core PUBLIC d3d11 PRIVATE d3dcompiler)
set(RENDER_CORE_TARGETS render_core)

if(RENDER_CORE_IMAGES)
    find_package(directxtex CONFIG REQUIRED)
    add_library(render_images STATIC src/Save.cpp)
    render_core_library(render_images images)
    target_link_libraries(render_images PUBLIC render_core PRIVATE Microsoft::DirectXTex ole32)
    list(APPEND RENDER_CORE_TARGETS render_images)
endif()

# add_subdirectory() users get the same render_core_add_game_layer() as package users.
set_property(GLOBAL PROPERTY RENDER_CORE_GAME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/game")
include(cmake/RenderCoreGame.cmake)

if(RENDER_CORE_INSTALL)
    set(RENDER_CORE_SHARE ${CMAKE_INSTALL_DATADIR}/skyrim-render-core)
    install(TARGETS ${RENDER_CORE_TARGETS} EXPORT skyrim-render-coreTargets)
    if(RENDER_CORE_IMAGES)
        install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
    else()
        install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR} PATTERN Save.h EXCLUDE)
    endif()
    install(DIRECTORY game/ DESTINATION ${RENDER_CORE_SHARE}/game)
    install(EXPORT skyrim-render-coreTargets NAMESPACE render:: DESTINATION ${RENDER_CORE_SHARE})
    configure_package_config_file(cmake/skyrim-render-coreConfig.cmake.in skyrim-render-coreConfig.cmake
        INSTALL_DESTINATION ${RENDER_CORE_SHARE} PATH_VARS CMAKE_INSTALL_DATADIR)
    write_basic_package_version_file(skyrim-render-coreConfigVersion.cmake COMPATIBILITY SameMinorVersion)
    install(FILES "${CMAKE_CURRENT_BINARY_DIR}/skyrim-render-coreConfig.cmake"
        "${CMAKE_CURRENT_BINARY_DIR}/skyrim-render-coreConfigVersion.cmake" cmake/RenderCoreGame.cmake
        DESTINATION ${RENDER_CORE_SHARE})
endif()

if(RENDER_CORE_BUILD_TESTS)
    enable_testing()
    # Every tests/<name>_tests.cpp is a test of its own.
    file(GLOB test_sources CONFIGURE_DEPENDS tests/*_tests.cpp)
    foreach(source IN LISTS test_sources)
        cmake_path(GET source STEM name)
        if(name STREQUAL "save_tests" AND NOT RENDER_CORE_IMAGES)
            continue()
        endif()
        add_executable(${name} ${source})
        target_compile_definitions(${name} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
        target_compile_options(${name} PRIVATE /utf-8 /permissive-)
        target_link_libraries(${name} PRIVATE render::core d3dcompiler)
        if(RENDER_CORE_IMAGES)
            target_link_libraries(${name} PRIVATE render::images Microsoft::DirectXTex)
        endif()
        string(REPLACE "_tests" "" test_name ${name})
        add_test(NAME ${test_name} COMMAND ${name})
        set_tests_properties(${test_name} PROPERTIES SKIP_RETURN_CODE 77)
    endforeach()
endif()
