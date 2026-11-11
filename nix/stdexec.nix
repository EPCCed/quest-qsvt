# HPX 2.0's exact header dependency, supplied without CMake downloads.
{ lib, stdenvNoCC, fetchFromGitHub, hpxSource }:
stdenvNoCC.mkDerivation {
  pname = "stdexec";
  version = "unstable-04de75de";
  src = fetchFromGitHub {
    owner = "NVIDIA";
    repo = "stdexec";
    rev = "04de75de5807e73a229acf047c6976575e313359";
    hash = "sha256-uknI66hVGD6GOPSnWwXpRaWHQCMNnPKXMv+7e5HjHhs=";
  };
  # HPX is host-only even when QuEST uses CUDA. Match HPX's fetched-header
  # atomic policy so visible CUDA headers cannot change the host ABI.
  patches = [ "${hpxSource}/cmake/HPX_StdexecCudaStdAtomic.patch" ];
  # The pinned revision already contains the spin-loop inline correction;
  # HPX's other stdexec patches are for nvcc, which does not compile HPX here.
  dontConfigure = true;
  dontBuild = true;
  installPhase = ''
    runHook preInstall
    mkdir -p "$out/include" "$out/share/licenses/stdexec"
    cp -r include/. "$out/include/"
    cp LICENSE.txt "$out/share/licenses/stdexec/"
    runHook postInstall
  '';
  meta = {
    description = "Pinned stdexec headers for the HPX 2.0 execution runtime";
    homepage = "https://github.com/NVIDIA/stdexec";
    license = lib.licenses.WITH lib.licenses.asl20 lib.licenses.llvm-exception;
    platforms = lib.platforms.unix;
  };
}
