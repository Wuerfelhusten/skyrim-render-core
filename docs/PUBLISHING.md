# Publishing

How to release a version through a private vcpkg registry, a git repository that holds only
ports: `Wuerfelhusten/vcpkg-registry`, branch `master`.

```
vcpkg-registry/
  ports/skyrim-render-core/portfile.cmake
  ports/skyrim-render-core/vcpkg.json
  versions/baseline.json
  versions/s-/skyrim-render-core.json
```

Order matters: the port names a commit of the library, `versions/` names a git tree of the
port, and a project names a commit of the registry. Each has to exist before the next.

## 1. Release the library

Set the new version in `CMakeLists.txt` and `ports/skyrim-render-core/vcpkg.json`, commit and
push. Then note the full commit id, 40 characters:

```
git rev-parse HEAD
```

It must be reachable from a pushed branch or tag, and must stay so: old versions of the port
keep downloading it.

## 2. Update the port

In the registry, copy `vcpkg.json` from `ports/skyrim-render-core/` of the library. The
portfile is a different one, as the one in the library only builds the checkout it lies in:

```cmake
vcpkg_check_linkage(ONLY_STATIC_LIBRARY)
vcpkg_from_git(
    OUT_SOURCE_PATH SOURCE_PATH
    URL https://github.com/Wuerfelhusten/skyrim-render-core.git
    REF 0000000000000000000000000000000000000000 # the commit id from step 1, not a tag or branch
)
vcpkg_check_features(OUT_FEATURE_OPTIONS FEATURE_OPTIONS FEATURES images RENDER_CORE_IMAGES)
vcpkg_cmake_configure(SOURCE_PATH "${SOURCE_PATH}" OPTIONS -DRENDER_CORE_BUILD_TESTS=OFF ${FEATURE_OPTIONS})
vcpkg_cmake_install()
vcpkg_cmake_config_fixup()
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include" "${CURRENT_PACKAGES_DIR}/debug/share")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE" "${SOURCE_PATH}/EXCEPTIONS.md" "${SOURCE_PATH}/NOTICE.md")
```

`vcpkg_from_git` uses git's own login, so it works with a private repository;
`vcpkg_from_github` would need a token from everybody.

If only the port changes and the library stays the same, add or raise `"port-version"` in the
port's `vcpkg.json` instead of the version. Then commit the port, in the registry's folder:

```
vcpkg format-manifest ports/skyrim-render-core/vcpkg.json
git add ports
git commit -m "skyrim-render-core 0.1.0"
```

## 3. Add the version

```
vcpkg x-add-version skyrim-render-core --x-builtin-ports-root=ports --x-builtin-registry-versions-dir=versions
git add versions
git commit -m "Add skyrim-render-core 0.1.0 to the versions"
git push origin master
```

`x-add-version` records the port's folder as it lies on disk, committed or not and without a
warning, so commit the port first. Before pushing, the new `git-tree` must equal
`git rev-parse HEAD:ports/skyrim-render-core`, or nobody else can find it. It writes the
two files itself, also the first time. By hand they would be:

`versions/s-/skyrim-render-core.json`, newest version first. `git-tree` is the output of
`git rev-parse HEAD:ports/skyrim-render-core` after the commit in step 2:

```json
{
  "versions": [
    {
      "git-tree": "0000000000000000000000000000000000000000",
      "version-semver": "0.1.0",
      "port-version": 0
    }
  ]
}
```

`versions/baseline.json`:

```json
{
  "default": {
    "skyrim-render-core": {
      "baseline": "0.1.0",
      "port-version": 0
    }
  }
}
```

Never change an entry that was pushed: add a new version instead.

## 4. Use it

`vcpkg-configuration.json` beside the plugin's `vcpkg.json`:

```json
{
  "registries": [
    {
      "kind": "git",
      "repository": "https://github.com/Wuerfelhusten/vcpkg-registry.git",
      "reference": "master",
      "baseline": "0000000000000000000000000000000000000000",
      "packages": ["skyrim-render-core"]
    }
  ]
}
```

`baseline` is the registry's commit from step 3 (`git rev-parse HEAD`), and decides which
version is used. To update the plugin, put in the newer commit. All other ports still come from
vcpkg itself, through `"builtin-baseline"` in `vcpkg.json`.

Everyone who builds needs read access to the registry **and** the library. Try both once with
`git ls-remote <url>`, which also lets git store the login. vcpkg can't ask for it.

## Test before pushing

Steps 1 to 4 also work with local clones and `file:///` URLs, in the portfile and in
`vcpkg-configuration.json`. `tests/consumer` with such a configuration checks the whole route;
its own `vcpkg-configuration.json` uses the overlay instead.
