{
  config,
  lib,
  pkgs,
  ...
}:
let
  useChromium = false;
  app = pkgs.callPackage ./xun-dashboard { };
  keyboard = pkgs.wvkbd.overrideAttrs (old: {
    postPatch = (old.postPatch or "") + ''
      # show() performs a Wayland round trip. Defer it until dispatch returns
      # so another IM activation cannot create a second layer while it runs.
      substituteInPlace main.c \
        --replace-fail 'static bool im_auto = false;' 'static bool im_auto = false, im_visible, im_visibility_pending;' \
        --replace-fail 'im_activate(void *data, struct zwp_input_method_v2 *zwp_input_method_v2)
      {
          show();' 'im_activate(void *data, struct zwp_input_method_v2 *zwp_input_method_v2)
      {
          im_visible = true;' \
        --replace-fail 'im_deactivate(void *data, struct zwp_input_method_v2 *zwp_input_method_v2)
      {
          hide();' 'im_deactivate(void *data, struct zwp_input_method_v2 *zwp_input_method_v2)
      {
          im_visible = false;' \
        --replace-fail 'im_done(void *data, struct zwp_input_method_v2 *zwp_input_method_v2)
      {' 'im_done(void *data, struct zwp_input_method_v2 *zwp_input_method_v2)
      {
          im_visibility_pending = true;' \
        --replace-fail '    while (run_display) {' '    while (run_display) {
              while (im_visibility_pending) {
                  im_visibility_pending = false;
                  if (im_visible)
                      show();
                  else
                      hide();
              }'
    '';
  });
  startApp = pkgs.writeShellScript "start-xun-dashboard" ''
    ${pkgs.wlr-randr}/bin/wlr-randr --output DSI-1 --transform 90
    export QT_QPA_PLATFORM=wayland
    exec ${app}/bin/xun-dashboard
  '';
  startBrowser = pkgs.writeShellScript "start-xun-chromium" ''
    exec ${pkgs.chromium}/bin/chromium --ozone-platform=wayland --enable-wayland-ime --no-first-run --enable-features=AcceleratedVideoDecoder,PreferV4L2VideoAcceleration,UseOutOfProcessVideoDecoding
  '';
  browserSession = pkgs.writeText "xun-browser-sway.conf" ''
    output DSI-1 transform 270 scale 1.5
    input type:touch map_to_output DSI-1
    input "0:0:Novatek_NT36532_Touchscreen" calibration_matrix -1 0 1 0 -1 1
    default_border none
    default_floating_border none
    exec ${keyboard}/bin/wvkbd-mobintl --auto --hidden -L 175 -H 175
    exec ${startBrowser}
  '';
in
{
  age.secrets."xun/scrypted-token".owner = "peripherals";
  environment.systemPackages = [ app ];

  users.users.peripherals = {
    isNormalUser = true;
    linger = true;
    description = "Tablet hardware test session";
  };

  services.cage = {
    enable = true;
    user = "peripherals";
    program = startApp;
    restartIfChanged = true;
  };

  systemd.services."getty@tty1".enable = false;
  environment.etc."xun-dashboard/settings.yaml".source = ./xun-dashboard/settings.yaml;
  systemd.services.cage-tty1.serviceConfig = {
    LoadCredential = "SCRYPTED_TOKEN:${config.age.secrets."xun/scrypted-token".path}";
    # logind can briefly refuse the DRM device during boot.
    Restart = "on-failure";
    RestartSec = "5s";
    # Reuse the tty1 login session for the temporary browser compositor.
    ExecStart = lib.mkIf useChromium (lib.mkForce "${pkgs.sway}/bin/sway --config ${browserSession}");
  };

  services.logind.settings.Login.HandlePowerKey = "suspend";
  # The kiosk has no authentication agent when another user is logged in over SSH.
  security.polkit.extraConfig = ''
    polkit.addRule(function(action, subject) {
      if (subject.user === "peripherals" && subject.local && subject.active &&
          ["org.freedesktop.login1.power-off-multiple-sessions",
           "org.freedesktop.login1.reboot-multiple-sessions"].includes(action.id))
        return polkit.Result.YES;
    });
  '';
  services.udev.extraRules = ''
    SUBSYSTEM=="input", KERNEL=="event*", KERNELS=="spi0.0", ENV{ID_INPUT_TOUCHSCREEN}=="1", ENV{LIBINPUT_CALIBRATION_MATRIX}="0 1 0 -1 0 1"
  '';
  services.upower.enable = true;

  security.rtkit.enable = true;
  services.pipewire = {
    enable = true;
    alsa.enable = true;
    pulse.enable = true;
    wireplumber.extraConfig."60-xun-volume"."wireplumber.settings" = {
      "device.routes.default-sink-volume" = 1.0;
    };
  };
  systemd.user.services.wireplumber.environment.ALSA_CONFIG_UCM2 =
    config.environment.sessionVariables.ALSA_CONFIG_UCM2;
}
