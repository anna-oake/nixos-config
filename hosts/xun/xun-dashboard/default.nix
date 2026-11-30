{
  stdenv,
  cmake,
  ninja,
  pkg-config,
  qt6,
  gst_all_1,
  lib,
  libcamera,
  libpulseaudio,
  libssc,
  pipewire,
  sox,
  glib,
  departure-mono,
  dinish,
}:
stdenv.mkDerivation {
  pname = "xun-dashboard";
  version = "0.1";
  src = ./.;

  nativeBuildInputs = [
    cmake
    ninja
    pkg-config
    qt6.wrapQtAppsHook
    sox
  ];
  buildInputs = [
    qt6.qtbase
    qt6.qtdeclarative
    qt6.qtwayland
    glib
    gst_all_1.gstreamer
    gst_all_1.gst-plugins-base
    libpulseaudio
    libssc
  ];

  cmakeFlags = [ "-DPIPEWIRE_BIN=${pipewire}/bin" ];
  doCheck = true;
  checkPhase = "cmake --build . --target xun-dashboard_qmllint";

  postInstall = ''
    share="$out/share/xun-dashboard"
    mkdir -p "$share"
    sox -n -r 48000 -c 1 tone.wav synth 0.7 sine 440 vol 0.1
    sox tone.wav "$share/left.wav" remix 1 0
    sox tone.wav "$share/right.wav" remix 0 1
    ln -s ${dinish}/share/fonts/truetype/DINishCondensed-Bold.ttf "$share/Display.ttf"
    ln -s ${departure-mono}/share/fonts/otf/DepartureMono-Regular.otf "$share/DepartureMono.otf"
  '';
  qtWrapperArgs = [
    "--prefix"
    "GST_PLUGIN_SYSTEM_PATH_1_0"
    ":"
    (lib.makeSearchPath "lib/gstreamer-1.0" [
      gst_all_1.gstreamer
      gst_all_1.gst-plugins-base
      libcamera
    ])
  ];
}
