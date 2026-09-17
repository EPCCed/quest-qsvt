# Evaluation-only contract checks; no builds or network resolution are needed
# once the locked nixpkgs source is present.
{ nixpkgs }:
let
  lib = nixpkgs.lib;
  check = system:
    let
      pkgs = import nixpkgs { inherit system; config.allowUnfree = true; };
      env = import ./environment.nix { inherit pkgs; };
      deps = env.dependencies;
      alternate = import ./environment.nix {
        inherit pkgs;
        questOptions = { enableOpenmp = false; enableMpi = true; enableNuma = false; };
      };
      overridden = import ./environment.nix {
        inherit pkgs;
        packageOverrides = previous: {
          fmt = previous.fmt.overrideAttrs (_: { pname = "override-probe-fmt"; });
        };
      };
      rejectedPrecision = builtins.tryEval ((import ./environment.nix {
        inherit pkgs;
        questOptions.extraCmakeOptions.QUEST_FLOAT_PRECISION = 1;
      }).dependencies.quest.drvPath);
      floors = { hpx = "1.11.0"; fftw = "3.3.11"; fftwFloat = "3.3.11"; fftwLongDouble = "3.3.11"; caliper = "2.15.0"; eigen = "5.0.1"; boost = "1.90.0"; catch2 = "3.8.0"; fmt = "12.0.0"; spdlog = "1.16.0"; cli11 = "2.6.2"; range-v3 = "0.12.0"; pocketfft = "2023-09-25"; autodiff = "1.1.2"; h5pp = "1.11.3"; };
    in
    assert builtins.all (name: lib.versionAtLeast deps.${name}.version floors.${name}) (builtins.attrNames floors);
    assert deps.hdf5.version == "1.14.6";
    assert deps.autodiff.version == "1.1.2";
    assert deps.h5pp.version == "1.11.3";
    assert deps.graphviz.version == "14.1.4";
    assert deps.mermaid.version == "11.16.0";
    assert deps.quest.options.QUEST_FLOAT_PRECISION == 2;
    assert deps.quest.enableOpenmp && !deps.quest.enableMpi;
    assert !(builtins.elem deps.mpi env.cmakeDependencies);
    assert builtins.elem alternate.dependencies.mpi alternate.cmakeDependencies;
    assert !alternate.dependencies.quest.enableOpenmp && alternate.dependencies.quest.enableMpi;
    assert !rejectedPrecision.success;
    assert builtins.elem overridden.dependencies.fmt.drvPath (map (p: p.drvPath) overridden.dependencies.h5pp.propagatedBuildInputs);
    assert builtins.elem overridden.dependencies.fmt.drvPath (map (p: p.drvPath) overridden.dependencies.spdlog.propagatedBuildInputs);
    assert if pkgs.stdenv.hostPlatform.isDarwin then
      env.stdenv.cc.isClang
      && lib.versions.major env.stdenv.cc.version == "22"
      && lib.versions.major pkgs.llvmPackages_22.libcxx.version == "22"
      && lib.versions.major deps.openmp.version == "22"
      && env.stdenv.drvPath == pkgs.llvmPackages_22.libcxxStdenv.drvPath
    else env.stdenv.drvPath == pkgs.stdenv.drvPath;
    { inherit system; shell = env.shell.drvPath; quest = deps.quest.drvPath; mpiQuest = alternate.dependencies.quest.drvPath; };
in builtins.map check [ "aarch64-darwin" "aarch64-linux" "x86_64-linux" ]
