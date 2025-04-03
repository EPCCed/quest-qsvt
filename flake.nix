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
    # Add QuEST v4 quantum simulator as a flake input
    quest = {
      url = "github:QuEST-Kit/QuEST/v4";
      flake = false;
    };
  };
  outputs = inputs @ { self, nixpkgs, flake-utils, quest, ... }: 
    flake-utils.lib.eachDefaultSystem (system:
      let
        pkgs = import nixpkgs {
          inherit system;
          overlays = [ self.overlays.default ];
        };
        
        pname = "rr-qsvt";
        version = "0.1.0";
        src = ./.;
        
        # Build QuEST v4 as a separate package
        quest-pkg = pkgs.stdenv.mkDerivation {
          pname = "quest";
          version = "4.0.0";
          src = inputs.quest;
          
          nativeBuildInputs = [ pkgs.cmake pkgs.ninja ];
          
          cmakeFlags = [
            "-DUSER_OPENMP=ON"
            "-DCMAKE_BUILD_TYPE=Release"
          ];

          installPhase = ''
            # Install library files
            mkdir -p $out/lib
            cp -r build/QuEST/libQuEST.* $out/lib/
            
            # Install header files
            mkdir -p $out/include/QuEST
            cp -r QuEST/include/* $out/include/QuEST/
            
            # Install CMake config files
            mkdir -p $out/lib/cmake/QuEST
            cat > $out/lib/cmake/QuEST/QuESTConfig.cmake << EOF
            set(QuEST_INCLUDE_DIRS "$out/include")
            set(QuEST_LIBRARIES "$out/lib/libQuEST.a")
            add_library(QuEST::QuEST STATIC IMPORTED)
            set_target_properties(QuEST::QuEST PROPERTIES
              IMPORTED_LOCATION "$out/lib/libQuEST.a"
              INTERFACE_INCLUDE_DIRECTORIES "$out/include")
            EOF
          '';
          
          meta = with pkgs.lib; {
            description = "Quantum Exact Simulation Toolkit v4";
            homepage = "https://github.com/QuEST-Kit/QuEST";
            license = licenses.mit;
          };
        };

        # Main rr-qsvt package
        rr-qsvt = pkgs.stdenv.mkDerivation {
          inherit pname version src;
          
          nativeBuildInputs = with pkgs; [
            cmake
            ninja
            pkg-config
            doxygen
            graphviz
          ];
          
          buildInputs = with pkgs; [
            fmt
            spdlog
            catch2_3
            eigen
            boost187
            openmp
            quest-pkg
          ];
          
          cmakeFlags = [
            "-DCMAKE_BUILD_TYPE=Release"
            "-Drr_qsvt_ENABLE_DOCS=ON"
            "-DCMAKE_PREFIX_PATH=${pkgs.fmt}/lib/cmake/fmt;${pkgs.spdlog}/lib/cmake/spdlog;${pkgs.catch2_3}/lib/cmake/Catch2;${pkgs.eigen}/share/eigen3/cmake;${quest-pkg}/lib/cmake/QuEST"
          ];
          
          meta = with pkgs.lib; {
            description = "Quantum Singular Value Transformation";
            homepage = "https://github.com/user/rr-qsvt";
            license = licenses.mit;
          };
        };
        
      in rec {
        # Export the package
        packages = {
          inherit rr-qsvt quest-pkg;
          default = rr-qsvt;
        };
        
        # Export app
        apps.default = flake-utils.lib.mkApp {
          drv = packages.default;
          name = pname;
        };
        
        # Development shell
        devShells.default = pkgs.mkShell {
          packages = with pkgs; [
            cmake
            ninja
            pkg-config
            cppcheck
            doxygen
            graphviz
            gdb
            fmt
            spdlog
            catch2_3
            eigen
            boost187
            openmp
          ];
          
          inputsFrom = [ packages.quest-pkg packages.rr-qsvt ];
          
          shellHook = ''
            export CMAKE_PREFIX_PATH=$CMAKE_PREFIX_PATH:${quest-pkg}/lib/cmake/QuEST
            echo "rr-qsvt development environment activated!"
          '';
        };
      }
    ) // {
      # Add an overlay to make the packages available in nixpkgs
      overlays.default = final: prev: {
        rr-qsvt = self.packages.${final.system}.rr-qsvt;
        quest-pkg = self.packages.${final.system}.quest-pkg;
      };
    };
}