{
  config,
  lib,
  pkgs,
  ...
}:
{
  config = lib.mkIf config.profiles.workstation.enable {
    programs.adrafinil.enable = true;
    programs.arqbackup.enable = true;

    services.netbird.enable = true;

    programs.t3code.enable = true;

    homebrew.masApps = {
      "Xcode" = 497799835;
      "TestFlight" = 899247664;
      "Numbers" = 409203825;
      "Windows App" = 1295203466;
      # Safari extensions:
      "1Password for Safari" = 1569813296;
      "Control Panel for Twitter" = 1668516167;
      "Userscripts" = 1463298887;
      "Kagi for Safari" = 1622835804;
    };

    environment.systemPackages = with pkgs; [
      raycast
      hexfiend
      keka
      utm
      spotify
      element-desktop
      cleanshot
      qlmarkdown
      ipatool
      fairplay-decrypt
      hex
      cua-driver
    ];

    homebrew.casks = [
      "telegram"
      "ghostty"
      "github"
      "bambu-studio"
      "httpie-desktop"
      "ocenaudio"
      "loopback"
      "transmit"
      "mist"
      "plex"
      "protonvpn"
      "dosbox"
      "autodesk-fusion"
      "helium-browser"
      "mqttx"
      "modrinth"
      "chatgpt"
      "codex-app"
      "discord"
      "slack"
      "obs"
      "rustdesk"
      "claude"
      "steam"
    ];
  };
}
