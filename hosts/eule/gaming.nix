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

  programs.couchplay = {
    enable = true;
    gamingMode.enable = true;
  };

  jovian = {
    steamos.enableHdmiCecIntegration = false;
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
