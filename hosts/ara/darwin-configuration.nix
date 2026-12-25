{
  inputs,
  pkgs,
  ...
}:
{
  imports = [
    inputs.self.darwinModules.default
    ./wallpaper.nix
  ];

  profiles.workstation.enable = true;

  homebrew.casks = [ "kicad" ];
  environment.systemPackages = [ pkgs.konnect ];

  nixpkgs.hostPlatform = "aarch64-darwin";

  nixpkgs.overlays = [
    (_: prev: {
      # TODO: remove once resolved https://github.com/NixOS/nixpkgs/issues/607201
      gfxstream = prev.gfxstream.overrideAttrs (old: {
        postPatch = old.postPatch + ''
          substituteInPlace host/gl/glestranslator/EGL/MacNative.m \
            --replace-fail 'IOSurfaceRef* surface = (IOSurfaceRef*)iosurface;' 'IOSurfaceRef surface = (IOSurfaceRef)iosurface;'
        '';
      });

      # TODO: remove once gitstatus ships a libgit2 fork compatible with clang 23
      gitstatus = prev.gitstatus.overrideAttrs (old: {
        buildInputs = map (
          dep:
          if dep == prev.gitstatus.romkatv_libgit2 then
            dep.overrideAttrs (libgit2: {
              postPatch = (libgit2.postPatch or "") + ''
                substituteInPlace src/config_file.c \
                  --replace-fail '__atomic_store(&entry->payload, &entries,' '__atomic_store_n(&entry->payload, entries,'
              '';
            })
          else
            dep
        ) old.buildInputs;
      });
    })
  ];

  nix.linux-builder = {
    enable = true;

    systems = [
      "aarch64-linux"
    ];

    speedFactor = 10;

    ephemeral = false;

    config = {
      virtualisation = {
        cores = 10;
        darwin-builder = {
          memorySize = 12 * 1024;
          diskSize = 80 * 1024;
        };
      };
    };
  };

  # Do not remove
  system.stateVersion = 5;
}
