{ pkgs, lib, config, ... }:
let
  environment = import ./nix/environment.nix {
    inherit pkgs;
    questOptions = config.quest-qsvt.quest;
    packageOverrides = config.quest-qsvt.packageOverrides;
  };
in {
  options.quest-qsvt = {
    quest = lib.mkOption {
      type = lib.types.attrs;
      default = {};
      description = "Arguments to nix/quest.nix; set in devenv.local.nix.";
    };
    packageOverrides = lib.mkOption {
      type = lib.types.functionTo lib.types.attrs;
      default = _: {};
      description = "Override named project dependencies in the shared environment.";
    };
  };
  config = {
    stdenv = environment.stdenv;
    hardeningDisable = environment.hardeningDisable;
    packages = environment.packages;
    env = environment.env;
  };
}
