# Shared dependency policy for both entry points. Override QuEST through
# `questOptions` (devenv's quest-qsvt.quest option or flake lib.mkEnvironment).
{ pkgs, questOptions ? {}, packageOverrides ? (_: {}) }:
let
  inherit (pkgs) lib;
  darwin = pkgs.stdenv.hostPlatform.isDarwin;
  stdenv = if darwin then pkgs.llvmPackages_23.libcxxStdenv else pkgs.stdenv;
  sameCompiler = package: if darwin then package.override { inherit stdenv; } else package;
  hpxSource = pkgs.fetchFromGitHub {
    owner = "TheHPXProject"; repo = "hpx"; tag = "v2.0.0";
    hash = "sha256-9ot3584DGSbT2Bqp0ejS8KyWzQn0fy1aYHcQ6TP1Bho=";
  };
  base = final: {
    cudaPackages = pkgs.cudaPackages;
    eigen = pkgs.eigen_5;
    catch2 = sameCompiler pkgs.catch2_3;
    boost = sameCompiler pkgs.boost190;
    jemalloc = sameCompiler pkgs.jemalloc;
    hwloc = pkgs.hwloc;
    openssl = pkgs.openssl;
    asio = pkgs.asio;
    stdexec = pkgs.callPackage ./stdexec.nix { inherit hpxSource; };
    # HPX's installed C++ API and shared libraries must use the same runtime as
    # consumers. Keep its local task runtime independent of MPI/networking and
    # QuEST's MPI policy. Use jemalloc consistently in builds and consumers.
    hpx = (pkgs.hpx.override { inherit stdenv; inherit (final) boost hwloc asio; }).overrideAttrs (old: {
      version = "2.0.0";
      src = hpxSource;
      # The nixpkgs HPX 1.11 Asio patch is already incorporated upstream.
      patches = [ ./hpx-external-stdexec.patch ];
      buildInputs = [ final.asio final.boost ];
      propagatedBuildInputs = (old.propagatedBuildInputs or []) ++ [ final.stdexec final.jemalloc ];
      cmakeFlags = (old.cmakeFlags or []) ++ [
        "-DHPX_WITH_CXX_STANDARD=20"
        "-DHPX_WITH_CXX_MODULES=OFF"
        "-DHPX_WITH_MALLOC=jemalloc"
        "-DJEMALLOC_ROOT=${lib.getDev final.jemalloc}"
        "-DStdexec_ROOT=${final.stdexec}"
        "-DHPX_WITH_NETWORKING=OFF"
        "-DHPX_WITH_EXAMPLES=OFF"
        "-DHPX_WITH_TESTS=OFF"
        "-DHPX_WITH_FETCH_ASIO=OFF"
        "-DHPX_WITH_FETCH_BOOST=OFF"
        "-DHPX_WITH_FETCH_HWLOC=OFF"
        "-DHPX_WITH_FETCH_STDEXEC=OFF"
        "-DHPX_WITH_FETCH_APEX=OFF"
      ];
      meta = old.meta // { platforms = lib.platforms.unix; };
    });
    fftw = pkgs.fftw.override {
      inherit stdenv;
      llvmPackages = if darwin then pkgs.llvmPackages_23 else pkgs.llvmPackages;
    };
    fftwFloat = final.fftw.override { precision = "single"; };
    fftwLongDouble = final.fftw.override { precision = "long-double"; };
    caliper = stdenv.mkDerivation {
      pname = "caliper";
      version = "2.15.0";
      src = pkgs.fetchFromGitHub {
        owner = "LLNL"; repo = "Caliper"; tag = "v2.15.0";
        hash = "sha256-O5CmG9TPPbe5TwIhRwMw5f6USa/wOSn23XEKv9PkYjc=";
      };
      nativeBuildInputs = [ pkgs.cmake pkgs.ninja pkgs.python3 ];
      # The graph observer only needs Caliper's core tracing services. Avoid
      # bundled GOTCHA and unrelated MPI/GPU instrumentation dependencies.
      cmakeFlags = [
        "-DWITH_GOTCHA=OFF"
        "-DWITH_MPI=OFF"
        "-DBUILD_TESTING=OFF"
        "-DBUILD_DOCS=OFF"
      ];
    };
    fmt = sameCompiler pkgs.fmt;
    spdlog = pkgs.spdlog.override { inherit stdenv; inherit (final) fmt; };
    hdf5 = pkgs.callPackage ./hdf5.nix {
      baseHdf5 = if !darwin then pkgs.hdf5 else (sameCompiler pkgs.hdf5).overrideAttrs (old: {
        # HDF5's relative install RPATHs assume bin/ and lib/ share a prefix.
        # nixpkgs splits the tools into $bin, so give each Mach-O CLI the actual
        # library output path (also used for libhdf5_tools' transitive links).
        postFixup = (old.postFixup or "") + ''
          for tool in "$bin"/bin/*; do
            if [[ -f "$tool" ]] && isMachO "$tool"; then
              install_name_tool -add_rpath "$out/lib" "$tool"
            fi
          done
        '';
        doInstallCheck = true;
        installCheckPhase = ''
          runHook preInstallCheck
          "$bin/bin/h5ls" --version
          "$bin/bin/h5dump" --version
          runHook postInstallCheck
        '';
      });
    };
    range-v3 = pkgs.range-v3;
    cli11 = pkgs.cli11;
    glaze = pkgs.glaze.override { inherit (final) openssl; };
    openmp = if darwin then pkgs.llvmPackages_23.openmp else pkgs.llvmPackages.openmp;
    mpi = (pkgs.mpich.override { inherit stdenv; }).overrideAttrs (old:
      lib.optionalAttrs darwin {
        # Native Darwin's sockets provider hangs in OFI finalization; the TCP
        # provider passes the same two-rank MPI_Init/MPI_Finalize probe.
        configureFlags = old.configureFlags ++ [ "--with-device=ch4:ofi:tcp" ];
        # Darwin versions precede .dylib; the upstream libmpi.dylib* glob
        # only finds a symlink, leaving remove-references-to without files.
        # MPICH 5 also puts the embedded configure line in libpmpi.
        postFixup = builtins.replaceStrings
          [ "-name 'libmpi.dylib*'" ] [ "-name 'lib*mpi*.dylib'" ]
          old.postFixup;
      });
    autodiff = (pkgs.autodiff.override { inherit stdenv; eigen = final.eigen; catch2_3 = final.catch2; }).overrideAttrs (_: {
      cmakeFlags = [ "-DAUTODIFF_BUILD_TESTS=OFF" "-DAUTODIFF_BUILD_EXAMPLES=OFF" "-DAUTODIFF_BUILD_PYTHON=OFF" "-DAUTODIFF_BUILD_DOCS=OFF" ];
      nativeBuildInputs = [ pkgs.cmake ];
      buildInputs = [ final.eigen ];
    });
    pocketfft = stdenv.mkDerivation {
      pname = "pocketfft";
      version = "2023-09-25";
      src = pkgs.fetchFromGitHub {
        owner = "mreineck"; repo = "pocketfft";
        rev = "0fa0ef591e38c2758e3184c6c23e497b9f732ffa";
        hash = "sha256-Fu786IHiU6Bl66gZ/UJmqOROjlya3viLyzOxwdZVi9c=";
      };
      dontBuild = true;
      installPhase = ''
        runHook preInstall
        install -Dm644 pocketfft_hdronly.h $out/include/pocketfft_hdronly.h
        install -Dm644 LICENSE.md $out/share/licenses/pocketfft/LICENSE.md
        runHook postInstall
      '';
    };
    h5pp = stdenv.mkDerivation {
      pname = "h5pp"; version = "1.11.3";
      src = pkgs.fetchFromGitHub {
        owner = "DavidAce"; repo = "h5pp"; tag = "v1.11.3";
        hash = "sha256-vH1kLIZv1cSJr8MYg0z0fB1JDxEd3G8FmXjZQB5fqy8=";
      };
      # Bundled find modules predate Eigen 5 and modern fmt/spdlog targets.
      # Use upstream configs both while building and in installed consumers.
      postPatch = ''
        substituteInPlace cmake/SetupDependencies.cmake \
          --replace-fail 'find_package(Eigen3 REQUIRED)' 'find_package(Eigen3 CONFIG REQUIRED)' \
          --replace-fail 'find_package(fmt REQUIRED)' 'find_package(fmt CONFIG REQUIRED)' \
          --replace-fail 'find_package(spdlog REQUIRED)' 'find_package(spdlog CONFIG REQUIRED)'
        substituteInPlace cmake/h5ppDeps.cmake.in \
          --replace-fail 'find_dependency(Eigen3 REQUIRED)' 'find_dependency(Eigen3 CONFIG REQUIRED)' \
          --replace-fail 'find_dependency(fmt REQUIRED)' 'find_dependency(fmt CONFIG REQUIRED)' \
          --replace-fail 'find_dependency(spdlog REQUIRED)' 'find_dependency(spdlog CONFIG REQUIRED)'
        # Nix's zlib supplies headers/libraries, not a CMake config. With
        # PREFER_CONFIG enabled, h5pp otherwise imports a host distro's ZLIB.
        substituteInPlace cmake/HDF5TargetUtils.cmake \
          --replace-fail 'find_package(ZLIB ''${HDF5_ZLIB_REQUIRED} QUIET BYPASS_PROVIDER)' \
                         'find_package(ZLIB ''${HDF5_ZLIB_REQUIRED} MODULE QUIET BYPASS_PROVIDER)'
      '';
      nativeBuildInputs = [ pkgs.cmake pkgs.ninja ];
      propagatedBuildInputs = with final; [ hdf5 eigen fmt spdlog ];
      cmakeFlags = [ "-DH5PP_ENABLE_EIGEN3=ON" "-DH5PP_ENABLE_FMT=ON" "-DH5PP_ENABLE_SPDLOG=ON" ];
    };
    quest = pkgs.callPackage ./quest.nix ({ inherit stdenv; inherit (final) openmp mpi cudaPackages; } // questOptions);
    quest-with-nvidia = pkgs.callPackage ./quest-with-nvidia.nix {};
    python = import ./python.nix { inherit pkgs; };
    graphviz = pkgs.graphviz.overrideAttrs (old: {
      version = "14.1.4";
      postPatch = old.postPatch + ''
        chmod +x lib/common/make_colortbl.py lib/common/entities.py
        patchShebangs lib/common/make_colortbl.py lib/common/entities.py
      '';
      src = pkgs.fetchFromGitLab {
        owner = "graphviz"; repo = "graphviz"; tag = "14.1.4";
        hash = "sha256-ZVeHoEOF5aE0/DjHq+/MBEWs45bU2r0UScb+j99U5UQ=";
      };
    });
    browser = if darwin then pkgs.google-chrome else pkgs.chromium;
    # Fontconfig's default configuration includes host and user font directories.
    # Isolate Linux figure layout from those fonts, including host alias rules.
    figure-fontconfig = pkgs.writeText "quest-qsvt-figure-fonts.conf" ''
      <?xml version="1.0"?>
      <!DOCTYPE fontconfig SYSTEM "urn:fontconfig:fonts.dtd">
      <fontconfig>
        <dir>${pkgs.dejavu_fonts.minimal}/share/fonts</dir>
        <cachedir prefix="xdg">fontconfig</cachedir>
      </fontconfig>
    '';
    # Preserve the complete renderer closure used for committed SVGs, including
    # Mermaid 11.16.1 and Puppeteer 25.5.0 beneath CLI 11.16.0.
    mermaid = pkgs.buildNpmPackage {
      pname = "mermaid-cli";
      version = "11.16.0";
      src = ./mermaid;
      npmDepsHash = "sha256-OkEiRnktJc2uRxWvrcGh2gxdtOCV0KNHdbabVtz89Ss=";
      dontNpmBuild = true;
      env.PUPPETEER_SKIP_DOWNLOAD = "true";
      installPhase = ''
        runHook preInstall
        mkdir -p $out/lib/mermaid-cli $out/bin
        cp -r node_modules $out/lib/mermaid-cli/
        makeWrapper ${lib.getExe pkgs.nodejs} $out/bin/mmdc \
          --add-flags "$out/lib/mermaid-cli/node_modules/@mermaid-js/mermaid-cli/src/cli.js" \
          --set PUPPETEER_EXECUTABLE_PATH ${lib.getExe final.browser}
        runHook postInstall
      '';
      meta.mainProgram = "mmdc";
    };
    doxygen-awesome-css = pkgs.fetchFromGitHub {
      owner = "jothepro"; repo = "doxygen-awesome-css";
      rev = "d52eafe3e9303399fda15661f3d7bb8fe3d7eabc";
      hash = "sha256-AlnoIgH4DeIWM+Da7y7P6vkey0a0rlko9/slKHce49E=";
    };
  };
  dependencies = lib.fix (final: let previous = base final; in previous // packageOverrides previous);
  cmakeDependencies = with dependencies; [ eigen catch2 boost hpx stdexec jemalloc fftw fftwFloat fftwLongDouble caliper fmt spdlog hdf5 range-v3 cli11 glaze autodiff pocketfft h5pp quest ]
    ++ dependencies.quest.cmakeDependencies
    # HPX records hwloc's dev root, but its find module also needs the split
    # library output when CMAKE_LIBRARY_PATH from Nix setup hooks is absent.
    # Select lib explicitly: getDev below preserves an already selected output.
    ++ [ dependencies.hwloc (lib.getLib dependencies.hwloc) ]
    # Glaze's installed SSL-enabled config discovers OpenSSL at consumer time.
    ++ [ dependencies.openssl (lib.getLib dependencies.openssl) ]
    # HPX's public targets also export Asio headers to consumers.
    ++ [ dependencies.asio ];
  # The generated inverse catalog has a canonical formatter independent of the
  # compiler toolchain. Expose only its versioned command, preserving Clang 23
  # compiler tools on Darwin and the selected compiler/runtime dependencies.
  catalogFormatter = pkgs.writeShellScriptBin "clang-format-22" ''
    exec ${pkgs.llvmPackages_22.clang-tools}/bin/clang-format "$@"
  '';
  packages = cmakeDependencies ++ (with pkgs; [ cmake ninja pkg-config doxygen git ])
    ++ [ catalogFormatter ]
    ++ (with dependencies; [ python graphviz mermaid browser ])
    ++ dependencies.quest.developmentTools
    ++ lib.optional dependencies.quest.enableCuda dependencies.quest-with-nvidia
    ++ lib.optionals darwin [ pkgs.llvmPackages_23.clang-tools ];
  env = {
    # Keep development discovery order, then expose split libraries from the
    # same direct package values. Do not derive getLib from selected dev outputs.
    CMAKE_PREFIX_PATH = lib.makeSearchPath "" (lib.unique (map toString (
      (map lib.getDev cmakeDependencies) ++ (map lib.getLib cmakeDependencies)
    )));
    DOXYGEN_AWESOME_CSS_DIR = "${dependencies.doxygen-awesome-css}";
    PYTHONNOUSERSITE = "1";
    PUPPETEER_EXECUTABLE_PATH = lib.getExe dependencies.browser;
  } // lib.optionalAttrs (!darwin) {
    FONTCONFIG_FILE = "${dependencies.figure-fontconfig}";
  };
in {
  inherit stdenv dependencies cmakeDependencies packages env;
  shell = (pkgs.mkShell.override { inherit stdenv; }) ({ inherit packages; } // env);
}
