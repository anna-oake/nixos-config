{
  inputs,
  pkgs,
  hostName,
  config,
  ...
}:
{
  # common configuration for macOS machines

  imports = [
    inputs.nix-things.darwinModules.default
    inputs.nix-homebrew.darwinModules.nix-homebrew
    inputs.self.commonModules.default
  ];

  macos-layouts = {
    enable = true;
    packages = with pkgs; [
      ilya-birman-typography-layout
    ];
  };

  monitoring.metrics.gpu = "apple";

  # networking
  networking.computerName = hostName;

  # homebrew
  nix-homebrew = {
    user = config.me.username;
    enable = true;

    taps = with inputs; {
      "homebrew/homebrew-core" = homebrew-core;
      "homebrew/homebrew-cask" = homebrew-cask;
    };

    mutableTaps = false;
  };

  homebrew = {
    enable = true;
    onActivation = {
      cleanup = "zap";
      autoUpdate = true;
      upgrade = true;
    };

    taps = builtins.attrNames config.nix-homebrew.taps;

    casks = [
      "rustdesk"
    ];
  };
}
