cmake_minimum_required(VERSION 3.25)
project(skyrim-render-core VERSION 0.1.0 LANGUAGES CXX)
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(CTest)

option(RENDER_CORE_BUILD_TESTS "Build the tests" ${PROJECT_IS_TOP_LEVEL})

# No CommonLib and no UI framework in here.
add_library(render_core STATIC src/Camera.cpp)
add_library(render::core ALIAS render_core)
set_target_properties(render_core PROPERTIES EXPORT_NAME core OUTPUT_NAME render_core)
target_compile_features(render_core PUBLIC cxx_std_23)
target_compile_definitions(render_core PUBLIC NOMINMAX WIN32_LEAN_AND_MEAN)
target_compile_options(render_core PRIVATE /W4 /permissive- /utf-8)
target_include_directories(render_core PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>" "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>")
target_link_libraries(render_core PUBLIC d3d11)

# add_subdirectory() users get the same render_core_add_game_layer() as package users.
set(RENDER_CORE_GAME_DIR "${CMAKE_CURRENT_SOURCE_DIR}/game" CACHE INTERNAL "Game layer sources")
include(cmake/RenderCoreGame.cmake)

install(TARGETS render_core EXPORT skyrim-render-coreTargets)
install(DIRECTORY include/ DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(DIRECTORY game/ DESTINATION ${CMAKE_INSTALL_DATADIR}/skyrim-render-core/game)
install(EXPORT skyrim-render-coreTargets NAMESPACE render:: DESTINATION ${CMAKE_INSTALL_DATADIR}/skyrim-render-core)
configure_package_config_file(cmake/skyrim-render-coreConfig.cmake.in skyrim-render-coreConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_DATADIR}/skyrim-render-core PATH_VARS CMAKE_INSTALL_DATADIR)
write_basic_package_version_file(skyrim-render-coreConfigVersion.cmake COMPATIBILITY SameMinorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/skyrim-render-coreConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/skyrim-render-coreConfigVersion.cmake" cmake/RenderCoreGame.cmake
    DESTINATION ${CMAKE_INSTALL_DATADIR}/skyrim-render-core)

if(RENDER_CORE_BUILD_TESTS)
    add_executable(camera_tests tests/camera_tests.cpp)
    target_link_libraries(camera_tests PRIVATE render::core)
    add_test(NAME camera COMMAND camera_tests)
endif()
