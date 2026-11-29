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
      devShells = eachSystem (system: {
        default = (mkEnvironment { inherit system; }).shell;
      } // nixpkgs.lib.optionalAttrs (isLinux system) {
        gpu = (mkEnvironment { inherit system; questOptions = gpuOptions; }).shell;
      });
      packages = eachSystem (system:
        let e = mkEnvironment { inherit system; }; in {
          inherit (e.dependencies) quest h5pp pocketfft autodiff python hpx stdexec jemalloc fftw fftwFloat fftwLongDouble caliper;
          default = e.dependencies.quest;
        } // nixpkgs.lib.optionalAttrs (isLinux system) {
          quest-gpu = (mkEnvironment { inherit system; questOptions = gpuOptions; }).dependencies.quest;
        });
    };
}
