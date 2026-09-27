{ writeShellApplication, coreutils, bash }:

writeShellApplication {
  name = "quest-with-nvidia";
  runtimeInputs = [ coreutils bash ];
  text = builtins.readFile ./quest-with-nvidia.sh;
}
