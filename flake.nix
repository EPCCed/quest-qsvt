{
  inputs = {
    nixpkgs = {
      url = "github:nixos/nixpkgs/nixos-unstable";
    };
    flake-compat = {
        url = "https://flakehub.com/f/edolstra/flake-compat/1.tar.gz";
    };
    flake-utils = {
      url = "github:numtide/flake-utils";
    };
    quest = {
        url = "github:eessmann/QuEST/nix-flake";
        inputs.nixpkgs.follows = "nixpkgs";
    };
  };
  outputs = inputs @ { nixpkgs, flake-utils, ... }: flake-utils.lib.eachDefaultSystem (system:
    let
      pkgs = import nixpkgs {
        inherit system;
      };
      pname = "rr-qsvt";
      version = "0.0.1";
      src = ./.;
      buildInputs = [
        pkgs.fmt
        pkgs.spdlog
        pkgs.catch2_3
        pkgs.eigen
        pkgs.spectra
        inputs.quest.outputs.defaultPackage.aarch64-darwin
      ];
      nativeBuildInputs = with pkgs; [
        cmake
        ninja
        cppcheck
        doxygen
      ];
      rr-qsvt = pkgs.stdenv.mkDerivation {
        inherit buildInputs nativeBuildInputs pname version src;
      };

    in rec {
      defaultApp = flake-utils.lib.mkApp {
        drv = defaultPackage;
      };
      defaultPackage = rr-qsvt;
      devShell = pkgs.mkShell {
        inherit buildInputs nativeBuildInputs;
      };
    }
  );
}