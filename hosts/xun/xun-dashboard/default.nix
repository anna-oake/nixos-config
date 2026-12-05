{
  stdenv,
  yaml-cpp,
  makeWrapper,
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
    makeWrapper
    qt6.wrapQtAppsHook
  ]
  ++ lib.optionals stdenv.hostPlatform.isLinux [
    pkg-config
    sox
  ];
  buildInputs = [
    yaml-cpp
    qt6.qtwebsockets
    qt6.qtbase
    qt6.qtdeclarative
    qt6.qtmultimedia
  ]
  ++ lib.optionals stdenv.hostPlatform.isLinux [
    qt6.qtwayland
    glib
    gst_all_1.gstreamer
    gst_all_1.gst-plugins-base
    libpulseaudio
    libssc
  ];

  cmakeFlags = lib.optionals stdenv.hostPlatform.isLinux [ "-DPIPEWIRE_BIN=${pipewire}/bin" ];
  doCheck = true;
  checkPhase = "cmake --build . --target xun-dashboard_qmllint";

  postInstall = ''
    share="$out/share/xun-dashboard"
    mkdir -p "$share"
  ''
  + lib.optionalString stdenv.hostPlatform.isLinux ''
    sox -n -r 48000 -c 1 tone.wav synth 0.7 sine 440 vol 0.1
    sox tone.wav "$share/left.wav" remix 1 0
    sox tone.wav "$share/right.wav" remix 0 1
  ''
  + ''
    install -m644 ../settings.yaml "$share/"
    makeWrapper "$out/bin/xun-dashboard" "$out/bin/xun-scrypted-cameras" --add-flags --list-cameras
    ln -s ${dinish}/share/fonts/truetype/DINishCondensed-Bold.ttf "$share/Display.ttf"
    ln -s ${departure-mono}/share/fonts/otf/DepartureMono-Regular.otf "$share/DepartureMono.otf"
  '';
  dontWrapQtApps = true;
  preFixup = ''
    wrapQtApp "$out/bin/xun-dashboard"
  '';
  meta.mainProgram = "xun-dashboard";
  qtWrapperArgs = [
    "--set-default"
    "QT_FFMPEG_RTSP_TRANSPORT"
    "tcp"
  ]
  ++ lib.optionals stdenv.hostPlatform.isDarwin [
    "--set"
    "QT_FFMPEG_DECODING_HW_DEVICE_TYPES"
    ","
  ]
  ++ lib.optionals stdenv.hostPlatform.isLinux [
    "--set-default"
    "QT_MEDIA_BACKEND"
    "gstreamer"
    "--prefix"
    "GST_PLUGIN_SYSTEM_PATH_1_0"
    ":"
    (lib.makeSearchPath "lib/gstreamer-1.0" [
      gst_all_1.gstreamer.out
      gst_all_1.gst-plugins-base
      gst_all_1.gst-plugins-good
      gst_all_1.gst-plugins-bad
      gst_all_1.gst-libav
      libcamera
    ])
  ];
}
