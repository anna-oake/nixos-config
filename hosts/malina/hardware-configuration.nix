{
  inputs,
  lib,
  ...
}:
{
  imports = [
    inputs.nixos-hardware.nixosModules.raspberry-pi-5
  ];

  disko.simple = {
    device = "/dev/mmcblk0";
    rootType = "btrfs";
    impermanence.enable = true;
  };

  hardware.raspberry-pi.firmware = {
    enable = true;
    path = "/boot";
    uboot.enable = true;
  };

  hardware.raspberry-pi.configtxt = {
    settings.all.dtparam = lib.mkForce [
      "audio=off"
      "hdmi=off"
    ];

    deviceTreeOverlays.all = lib.mkForce [
      { disable-bt = { }; }
    ];
  };

  boot.initrd.systemd.tpm2.enable = false;

  # TODO: remove once the Pi kernel includes the fix from https://github.com/NixOS/nixos-hardware/issues/2099
  nixpkgs.overlays = [
    (final: prev: {
      kernelPatches = {
        tools_128bit_types = rec {
          name = "tools-add-128-bit-integer-types-for-aarch64";
          patch = final.fetchpatch {
            name = name + ".patch";
            url = "https://github.com/torvalds/linux/commit/10a47fb67340bca274276faf855d7d460afd9a7a.patch";
            hash = "sha256-w6ZnvodW2kS3bqtZVvVN5qDt1Zc7fJvnywki3MBsER0=";
          };
        };
      }
      // prev.kernelPatches;
    })
  ];

  zramSwap.enable = true;

  nixpkgs.hostPlatform = lib.mkDefault "aarch64-linux";
}
