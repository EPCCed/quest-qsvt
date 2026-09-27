{ lib, stdenv, cmake, ninja, ctestCheckHook, quest }:

stdenv.mkDerivation {
  pname = "quest-installed-consumer";
  version = quest.version;
  src = ./tests/quest-consumer;
  nativeBuildInputs = [ cmake ninja ctestCheckHook ];
  buildInputs = [ quest ];
  cmakeFlags = [
    (lib.cmakeBool "EXPECT_MPI" quest.enableMpi)
    (lib.cmakeBool "EXPECT_SUBCOMM" quest.enableSubcomm)
    (lib.cmakeBool "EXPECT_CUDA" quest.enableCuda)
    (lib.cmakeBool "EXPECT_CUQUANTUM" quest.enableCuQuantum)
  ];
  doCheck = true;
  # Nix build sandboxes have no GPU or MPI transport access. These run outside
  # the sandbox as explicit hardware/launcher acceptance checks.
  ctestFlags = [ "--no-tests=error" "-R" "^quest\\.(feature_contract|cpu_smoke)$" ];
}
