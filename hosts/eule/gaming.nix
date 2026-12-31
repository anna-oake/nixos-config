{
  config,
  lib,
  pkgs,
  ...
}:
{
  nixpkgs.overlays = lib.mkAfter [
    (_: prev: {
      jovianPackages = prev.jovianPackages.overrideScope (
        _: prevJovian: {
          gamescope = prevJovian.gamescope.overrideAttrs (old: {
            postPatch = (old.postPatch or "") + ''
              # Restore the SDR-on-HDR saturation behaviour preferred on eule's TV.
              # TODO see https://github.com/ValveSoftware/gamescope/issues/2520
              substituteInPlace src/color_helpers.cpp \
                --replace-fail \
                  'destColorLinear = glm::mix( destColorLinear, nativeColorLinear, amount );' \
                  'destColorLinear = glm::mix( destColorLinear, sourceColorLinear, amount );'
            '';
          });
          jovian-stubs = prevJovian.jovian-stubs.overrideAttrs (old: {
            buildCommand = old.buildCommand + ''
              install -m 755 ${./holo-update} $out/bin/holo-update
              install -m 755 ${./holo-update} $out/bin/steamos-polkit-helpers/steamos-update
            '';
          });
        }
      );
    })
  ];

  environment.systemPackages = [ pkgs.partydeck ];

  # Steam can count time asleep as idle before it processes the resume event.
  systemd.services.steam-resume-inhibitor = {
    description = "Prevent immediate resuspend while Steam resumes";
    wantedBy = [ "suspend.target" ];
    after = [ "systemd-suspend.service" ];
    serviceConfig.ExecStart =
      "${config.systemd.package}/bin/systemd-inhibit --what=sleep --mode=block "
      + "'--why=Waiting for Steam to process resume' ${pkgs.coreutils}/bin/sleep 5";
  };

  programs.couchplay = {
    enable = true;
    gamingMode.enable = true;

    # Steam's overlay needs libGL before the launcher can even start.
    # Use a static shell to drop the preload before running the real script.
    package = pkgs.symlinkJoin {
      name = "couchplay";
      paths = [ pkgs.couchplay ];
      postBuild = ''
        rm "$out/bin/couchplay-gamemode"
        cat > "$out/bin/couchplay-gamemode" <<'EOF'
        #!${pkgs.pkgsStatic.bash}/bin/bash
        unset LD_PRELOAD
        exec ${pkgs.couchplay}/bin/couchplay-gamemode "$@"
        EOF
        chmod +x "$out/bin/couchplay-gamemode"
      '';
    };
  };

  jovian = {
    hardware = {
      has.amd.gpu = true;
      amd.gpu.enableBacklightControl = false;
    };
    steam = {
      enable = true;
      autoStart = true;
      user = "gamer";
      desktopSession = "plasma";
    };
    decky-loader = {
      enable = true;
      user = "gamer";
      stateDir = "/home/gamer/decky-loader";
    };
    game-stream = {
      enable = true;
      webrtcPublicHost = "me.jorking.it";
    };
  };

  age.secrets."eule/gamer-password" = { };
  users.users.gamer = {
    isNormalUser = true;
    uid = 1001;
    group = "users";
    extraGroups = [
      "wheel"
      "networkmanager"
      "uinput"
      "netbird"
    ];
    hashedPasswordFile = config.age.secrets."eule/gamer-password".path;
    openssh.authorizedKeys.keys = [
      config.me.sshKey
    ];
  };
}
