{ stdenv, cmake, ninja, ctestCheckHook, hdf5, h5pp }:

stdenv.mkDerivation {
  pname = "hdf5-installed-consumer";
  version = hdf5.version;
  src = ./tests/hdf5-consumer;
  nativeBuildInputs = [ cmake ninja ctestCheckHook ];
  buildInputs = [ hdf5 h5pp ];
  doCheck = true;
  ctestFlags = [ "--no-tests=error" ];
}
