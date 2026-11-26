{
  description = "QuEST-QSVT reproducible development dependencies";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixpkgs-unstable";
  outputs = { nixpkgs, ... }:
    let
      systems = [ "aarch64-darwin" "aarch64-linux" "x86_64-linux" ];
      eachSystem = nixpkgs.lib.genAttrs systems;
      gpuOptions = { enableCuda = true; enableCuQuantum = true; enableMpi = true; enableSubcomm = true; };
      isLinux = system: nixpkgs.lib.hasSuffix "-linux" system;
      mkEnvironment = { system, questOptions ? {}, packageOverrides ? (_: {}) }:
        import ./nix/environment.nix {
          pkgs = import nixpkgs { inherit system; config.allowUnfree = true; };
          inherit questOptions packageOverrides;
        };
    in {
      lib.mkEnvironment = mkEnvironment;
      checks = eachSystem (system:
        let
          pkgs = import nixpkgs { inherit system; };
          e = mkEnvironment { inherit system; };
        in {
          cmake-dependency-prefixes = pkgs.callPackage ./nix/check-cmake-dependency-prefixes.nix {
            inherit (e.dependencies) hpx hwloc openssl fmt asio;
            cmakePrefixPath = e.env.CMAKE_PREFIX_PATH;
          };
          hdf5-consumer = pkgs.callPackage ./nix/check-hdf5-consumer.nix {
            inherit (e) stdenv;
            inherit (e.dependencies) hdf5 h5pp;
          };
          quest-consumer = pkgs.callPackage ./nix/check-quest-consumer.nix {
            inherit (e) stdenv;
            inherit (e.dependencies) quest;
          };
        });
      devShells = eachSystem (system: {
        default = (mkEnvironment { inherit system; }).shell;
      } // nixpkgs.lib.optionalAttrs (isLinux system) {
        gpu = (mkEnvironment { inherit system; questOptions = gpuOptions; }).shell;
      });
      packages = eachSystem (system:
        let e = mkEnvironment { inherit system; }; in {
          inherit (e.dependencies) quest h5pp pocketfft autodiff python mermaid graphviz hpx stdexec jemalloc fftw fftwFloat fftwLongDouble caliper;
          default = e.dependencies.quest;
        } // nixpkgs.lib.optionalAttrs (isLinux system) {
          quest-gpu = (mkEnvironment { inherit system; questOptions = gpuOptions; }).dependencies.quest;
        });
    };
}
