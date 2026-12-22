# render_core_add_game_layer(<target> COMMONLIB <commonlib target>)
#
# Compiles the game layer into <target> against the project's own CommonLib. It ships as
# source because a prebuilt library would bring a second, incompatible CommonLib ABI.
function(render_core_add_game_layer a_target)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "COMMONLIB" "")
    if(NOT ARG_COMMONLIB OR NOT TARGET ${ARG_COMMONLIB})
        message(FATAL_ERROR "render_core_add_game_layer: COMMONLIB must name your CommonLib target")
    endif()
    # A global property, so it works wherever find_package() was called.
    get_property(directory GLOBAL PROPERTY RENDER_CORE_GAME_DIR)
    file(GLOB sources "${directory}/src/*.cpp")
    target_sources(${a_target} PRIVATE ${sources})
    # They include CommonLib themselves and must not depend on the plugin's own header.
    set_source_files_properties(${sources} PROPERTIES SKIP_PRECOMPILE_HEADERS ON)
    target_include_directories(${a_target} PRIVATE "${directory}/include")
    target_link_libraries(${a_target} PRIVATE render::core ${ARG_COMMONLIB})
endfunction()
