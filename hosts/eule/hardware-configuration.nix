{
  config,
  lib,
  pkgs,
  ...
}:
{
  disko.simple = {
    # fucking around disk:
    # device = "/dev/disk/by-id/usb-KIOXIA_EXCERIA_PLUS_635FC19CFPH4-0:0";

    # production disk:
    device = "/dev/disk/by-id/nvme-WD_BLACK_SN850X_HS_2000GB_2348ML455804";
    rootType = "btrfs";
    impermanence.enable = true;
  };

  hardware.enableRedistributableFirmware = lib.mkDefault true;

  boot.initrd.availableKernelModules = [
    "xhci_pci"
    "nvme"
    "usb_storage"
    "sd_mod"
    "ahci"
    "usbhid"
    "uas"
  ];
  boot.kernelModules = [
    "kvm-amd"
  ];

  hardware.firmware = [
    pkgs.rtl8761bu-firmware
  ];

  services.udev.extraRules = ''
    # Allow the TV to wake eule via the USB CEC adapter.
    ACTION=="add", SUBSYSTEM=="usb", ATTR{idVendor}=="2548", ATTR{idProduct}=="1001", \
      ATTR{power/wakeup}="enabled"

    # Allow this Realtek BT dongle to wake the system
    ACTION=="add|change", SUBSYSTEM=="usb", ATTRS{idVendor}=="0bda", ATTRS{idProduct}=="a729", \
      ATTR{power/wakeup}="enabled"
  '';

  networking.interfaces.enp14s0.wakeOnLan.enable = true;

  nixpkgs.hostPlatform = lib.mkDefault "x86_64-linux";
  hardware.cpu.amd.updateMicrocode = lib.mkDefault config.hardware.enableRedistributableFirmware;
}
