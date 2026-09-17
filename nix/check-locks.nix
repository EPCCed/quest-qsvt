# Evaluated by both normal entry points, so lock drift fails before shell entry.
let
  devenv = (builtins.fromJSON (builtins.readFile ../devenv.lock)).nodes.nixpkgs.locked;
  flake = (builtins.fromJSON (builtins.readFile ../flake.lock)).nodes.nixpkgs.locked;
in
assert builtins.getAttr "rev" devenv == builtins.getAttr "rev" flake;
assert builtins.getAttr "narHash" devenv == builtins.getAttr "narHash" flake;
true
