{ inputs, pkgs, ... }:
{
  imports = [
    inputs.self.nixosModules.default
    ./hardware-configuration.nix
    ./peripherals.nix
    ./wifi.nix
  ];

  profiles.server.enable = true;

  boot.splash = {
    enable = true;
    themePackage = pkgs.plymouth-feet-theme;
    theme = "feet";
  };

  infra.deploy.fqdn = [ "iot-xun.lan.al" ];

  system.stateVersion = "26.11";
}
