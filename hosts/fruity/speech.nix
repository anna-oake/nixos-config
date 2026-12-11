{
  config,
  inputs,
  lib,
  pkgs,
  ...
}:
{
  imports = [
    "${inputs.macos-speech-server}/nix/module.nix"
  ];

  services.speech-server = {
    enable = true;
    package = pkgs.speech-server.overrideAttrs (old: {
      patches = (old.patches or [ ]) ++ [ ./patches/wyoming-close-on-eof.patch ];
    });

    settings = {
      servers = {
        http.host = "0.0.0.0";
        wyoming.host = "0.0.0.0";
      };
      tts.engine = "avspeech";
    };
  };

  system.activationScripts.launchd.text = lib.mkBefore config.system.activationScripts.speech-server-dirs.text;

  launchd.daemons.speech-server.serviceConfig.ProgramArguments = lib.mkForce [
    "/bin/sh"
    "-c"
    "/bin/wait4path /nix/store && exec ${lib.getExe config.services.speech-server.package} serve"
  ];
}
