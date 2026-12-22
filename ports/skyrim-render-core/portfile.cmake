# Development overlay: builds the checkout this folder lies in, so it can't go into a registry
# (docs/PUBLISHING.md has the portfile for that). vcpkg hashes only this folder: after a change
# to the sources alone it reuses the old build. Use add_subdirectory() while you work on them.
get_filename_component(SOURCE_PATH "${CURRENT_PORT_DIR}/../.." ABSOLUTE)

vcpkg_check_linkage(ONLY_STATIC_LIBRARY)
vcpkg_check_features(OUT_FEATURE_OPTIONS FEATURE_OPTIONS FEATURES images RENDER_CORE_IMAGES)
vcpkg_cmake_configure(SOURCE_PATH "${SOURCE_PATH}" OPTIONS -DRENDER_CORE_BUILD_TESTS=OFF ${FEATURE_OPTIONS})
vcpkg_cmake_install()
vcpkg_cmake_config_fixup()
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include" "${CURRENT_PACKAGES_DIR}/debug/share")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE" "${SOURCE_PATH}/EXCEPTIONS.md" "${SOURCE_PATH}/NOTICE.md")
