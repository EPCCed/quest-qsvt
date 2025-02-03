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
  };
  outputs = { nixpkgs, flake-utils, ... }: flake-utils.lib.eachDefaultSystem (system:
    let
      pkgs = import nixpkgs {
        inherit system;
      };
      pname = "rr-qsvt";
      version = "0.0.1";
      src = ./.;
      buildInputs = with pkgs; [
        fmt
        spdlog
        catch2_3
        eigen
      ];
      nativeBuildInputs = with pkgs; [
        llvmPackages_19.clangUseLLVM
        llvmPackages_19.clang-tools
        llvmPackages_19.openmp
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