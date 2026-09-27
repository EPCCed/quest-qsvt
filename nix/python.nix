# Standard scientific packages follow the locked Nixpkgs package set.
{ pkgs }:
let
  python = pkgs.python312;

  # These QSP reference packages are not available in Nixpkgs.
  pyqsp = python.pkgs.buildPythonPackage rec {
    pname = "pyqsp";
    version = "0.2.0";
    src = pkgs.fetchPypi {
      inherit pname version;
      hash = "sha256-W0kBqI+YRnqEg4RwqXzLqYU2SaIietW8ss3vxmLsbV4=";
    };
    pyproject = true;
    build-system = [ python.pkgs.setuptools ];
    dependencies = with python.pkgs; [ numpy scipy matplotlib ];
    pythonImportsCheck = [ "pyqsp" ];
  };

  nlft-qsp = python.pkgs.buildPythonPackage {
    pname = "nlft-qsp";
    version = "1.0.4";
    src = pkgs.fetchFromGitHub {
      owner = "LorenzoLaneve";
      repo = "nlft-qsp";
      rev = "9c039ab89ddb820cc598a1e5bb7fd89593bd234e";
      hash = "sha256-vFkuIBJoUzdlzLCQLCz0h8d3bBLPH9nirU3FAQ4jdYU=";
    };
    pyproject = true;
    build-system = [ python.pkgs.setuptools ];
    dependencies = with python.pkgs; [ numpy scipy matplotlib mpmath ];
    pythonImportsCheck = [ "nlft_qsp" ];
  };
in python.withPackages (p: [
  p.numpy
  p.scipy
  p.h5py
  p.matplotlib
  p.mpmath
  pyqsp
  nlft-qsp
])
