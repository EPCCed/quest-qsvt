{ baseHdf5 }:

# Nixpkgs splits HDF5's libraries, headers/CMake files, and tools into out,
# dev, and bin. Upstream's generated CMake export assumes one install prefix.
baseHdf5.overrideAttrs (old: {
  # CMake's ordinary prefix search does not inspect dev/lib/cmake directly.
  cmakeFlags = old.cmakeFlags ++ [
    "-DHDF5_INSTALL_CMAKE_DIR=${placeholder "dev"}/lib/cmake/hdf5"
  ];

  postFixup = (old.postFixup or "") + ''
    cmake_dir="$dev/lib/cmake/hdf5"
    config="$cmake_dir/hdf5-config.cmake"
    targets="$cmake_dir/hdf5-targets.cmake"
    release="$cmake_dir/hdf5-targets-release.cmake"
    test -f "$config" && test -f "$targets" && test -f "$release"

    # The package metadata must describe the actual split outputs, including
    # imported tools which CMake checks even for a library-only consumer.
    sed "s|^get_filename_component(PACKAGE_PREFIX_DIR .*|set(PACKAGE_PREFIX_DIR \"$dev\")|" \
      "$config" > "$config.with-prefix"
    mv "$config.with-prefix" "$config"
    substituteInPlace "$config" \
      --replace-fail "\''${PACKAGE_PREFIX_DIR}/$dev/lib/cmake/hdf5" "\''${CMAKE_CURRENT_LIST_DIR}" \
      --replace-fail "\"\''${PACKAGE_PREFIX_DIR}/bin\"" "\"$bin/bin\""
    substituteInPlace "$targets" \
      --replace-fail "set(_IMPORT_PREFIX \"$out\")" "set(_IMPORT_PREFIX \"$dev\")"
    substituteInPlace "$release" \
      --replace-fail "\''${_IMPORT_PREFIX}/lib/" "$out/lib/" \
      --replace-fail "\''${_IMPORT_PREFIX}/bin/" "$bin/bin/"

    # The shared HDF5 export names libaec targets but does not discover them.
    # Keep this store dependency explicit for consumers given only HDF5's dev
    # prefix; Nix guarantees the referenced libaec output remains available.
    {
      printf '%s\n' 'include(CMakeFindDependencyMacro)'
      printf '%s\n' 'find_dependency(libaec CONFIG PATHS "${baseHdf5.libaec}/lib/cmake/libaec" NO_DEFAULT_PATH)'
      cat "$config"
    } > "$config.with-dependencies"
    mv "$config.with-dependencies" "$config"
  '';
})
