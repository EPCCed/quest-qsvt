# Sources and versions translated from the former uv.lock. Python is built by Nix;
# entering the shell never resolves or downloads Python packages.
{ pkgs }:
let
  inherit (pkgs) lib;
  sources = builtins.fromJSON (builtins.readFile ./python-sources.json);
  python = pkgs.python312.override {
    packageOverrides = final: prev:
      let
        # Matplotlib 3.10 requires meson-python < 0.17; isolate its backend so
        # NumPy and SciPy can retain the newer backend required by their sources.
        matplotlibBackend = prev.meson-python.overridePythonAttrs (old: {
          version = "0.16.0";
          src = pkgs.fetchPypi {
            pname = "meson_python";
            version = "0.16.0";
            hash = "sha256-kGjBfjbInWx/9wn/+yqKmSXozQsCYpco5c6vLsUFy18=";
          };
          build-system = old.build-system ++ [ final.packaging ];
          dependencies = old.dependencies ++ [ final.packaging ];
          doCheck = false;
        });
      in (lib.mapAttrs (name: source:
        (if name == "scipy" then prev.scipy.override {
          # SciPy 1.17 pins the Boost headers used by its native special functions.
          boost191 = pkgs.boost189;
        } else if name == "matplotlib" then prev.matplotlib.override {
          meson-python = matplotlibBackend;
        } else builtins.getAttr name prev).overridePythonAttrs (old: {
          inherit (source) version;
          src = pkgs.fetchurl { inherit (source) url hash; };
          doCheck = false;
        } // lib.optionalAttrs (builtins.elem name [ "numpy" "scipy" ]) {
          # The newer nixpkgs patch sets target different upstream releases;
          # these pinned packages are built natively on each supported system.
          patches = [];
        } // lib.optionalAttrs (name == "matplotlib") {
          # The libraqm option was introduced after the pinned 3.10 series.
          mesonFlags = lib.filter (flag: !(lib.hasPrefix "-Dsystem-libraqm=" flag)) old.mesonFlags;
        })
      ) (builtins.removeAttrs sources [ "pyqsp" ])) // {
        pyqsp = final.buildPythonPackage {
          pname = "pyqsp";
          inherit (sources.pyqsp) version;
          src = pkgs.fetchurl { inherit (sources.pyqsp) url hash; };
          pyproject = true;
          build-system = [ final.setuptools ];
          dependencies = with final; [ numpy scipy matplotlib ];
          pythonImportsCheck = [ "pyqsp" ];
        };
        nlft-qsp = final.buildPythonPackage {
          pname = "nlft-qsp";
          version = "1.0.4";
          src = pkgs.fetchFromGitHub {
            owner = "LorenzoLaneve";
            repo = "nlft-qsp";
            rev = "9c039ab89ddb820cc598a1e5bb7fd89593bd234e";
            hash = "sha256-vFkuIBJoUzdlzLCQLCz0h8d3bBLPH9nirU3FAQ4jdYU=";
          };
          pyproject = true;
          build-system = [ final.setuptools ];
          dependencies = with final; [ numpy scipy matplotlib mpmath ];
          pythonImportsCheck = [ "nlft_qsp" ];
        };
      };
  };
in python.withPackages (p: with p; [ numpy scipy h5py matplotlib mpmath pyqsp nlft-qsp ])
