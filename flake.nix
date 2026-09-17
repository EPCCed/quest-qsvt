{
  description = "QuEST-QSVT reproducible development dependencies";
  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixpkgs-unstable";
  outputs = { self, nixpkgs }:
    let
      systems = [ "aarch64-darwin" "aarch64-linux" "x86_64-linux" ];
      eachSystem = nixpkgs.lib.genAttrs systems;
      mkEnvironment = { system, questOptions ? {}, packageOverrides ? (_: {}) }:
        import ./nix/environment.nix {
          pkgs = import nixpkgs { inherit system; config.allowUnfree = true; };
          inherit questOptions packageOverrides;
        };
    in {
      lib.mkEnvironment = mkEnvironment;
      lib.environmentContract = import ./nix/check-environment.nix { inherit nixpkgs; };
      checks = eachSystem (system:
        let pkgs = import nixpkgs { inherit system; }; in {
          environment-policy = pkgs.writeText "quest-qsvt-environment-policy.json"
            # This is evaluation evidence, not a request to realize every
            # system's derivations whose store paths appear in the JSON.
            (builtins.unsafeDiscardStringContext (builtins.toJSON self.lib.environmentContract));
        });
      devShells = eachSystem (system: { default = (mkEnvironment { inherit system; }).shell; });
      packages = eachSystem (system:
        let e = mkEnvironment { inherit system; }; in {
          inherit (e.dependencies) quest h5pp pocketfft autodiff python mermaid graphviz hpx fftw fftwFloat fftwLongDouble caliper;
          default = e.dependencies.quest;
        });
    };
}
