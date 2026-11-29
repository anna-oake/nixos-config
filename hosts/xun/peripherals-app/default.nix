{
  stdenv,
  pkg-config,
  wrapGAppsHook4,
  gtk4,
  gst_all_1,
  lib,
  libcamera,
  libpulseaudio,
  libssc,
  pipewire,
  sox,
}:

stdenv.mkDerivation {
  pname = "xun-peripherals";
  version = "0.1";
  src = ./main.c;
  dontUnpack = true;

  nativeBuildInputs = [
    pkg-config
    wrapGAppsHook4
    sox
  ];
  buildInputs = [
    gtk4
    gst_all_1.gstreamer
    gst_all_1.gst-plugins-base
    libcamera
    libpulseaudio
    libssc
  ];

  preFixup = ''
    gappsWrapperArgs+=(--prefix GST_PLUGIN_SYSTEM_PATH_1_0 : ${
      lib.makeSearchPath "lib/gstreamer-1.0" [
        gst_all_1.gstreamer
        gst_all_1.gst-plugins-base
        libcamera
      ]
    })
  '';

  buildPhase = ''
    runHook preBuild
    "$CC" -std=c11 -Wall -Wextra \
      -DPIPEWIRE_BIN='"${pipewire}/bin"' \
      -DTONE_DIR='"'$out/share/xun-peripherals'"' \
      "$src" -o xun-peripherals \
      $(pkg-config --cflags --libs gtk4 libssc libpulse-mainloop-glib gstreamer-app-1.0 gstreamer-video-1.0)
    runHook postBuild
  '';

  installPhase = ''
    runHook preInstall
    install -Dm755 xun-peripherals "$out/bin/xun-peripherals"
    mkdir -p "$out/share/xun-peripherals"
    sox -n -r 48000 -c 1 tone.wav synth 0.7 sine 440 vol 0.1
    sox tone.wav "$out/share/xun-peripherals/left.wav" remix 1 0
    sox tone.wav "$out/share/xun-peripherals/right.wav" remix 0 1
    runHook postInstall
  '';
}
