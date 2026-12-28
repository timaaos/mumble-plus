{ pkgs ? import <nixpkgs> { } }:

pkgs.mkShell {
  nativeBuildInputs = with pkgs; [
    cmake
    ninja
    pkg-config
    (python3.withPackages (ps: [ ps.protobuf ]))
    git
    qt6.qttools
  ];

  buildInputs = with pkgs; [
    qt6.qtbase
    qt6.qtsvg
    qt6.qtmultimedia
    qt6.qtwayland
    ffmpeg-full
    giflib
    boost
    cli11
    libcap
    libopus
    libsndfile
    flac
    libogg
    libvorbis
    mpg123
    nlohmann_json
    openssl
    poco
    protobuf
    spdlog
    sqlite
    utf8cpp
    alsa-lib
    libpulseaudio
    pipewire
    libX11
    libXext
    libXi
  ];

  # PipeWire and PulseAudio are loaded dynamically by Mumble's audio backends.
  shellHook = ''
    export LD_LIBRARY_PATH="${pkgs.lib.makeLibraryPath [ pkgs.pipewire pkgs.libpulseaudio ]}''${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
    export QT_PLUGIN_PATH="${pkgs.qt6.qtbase}/${pkgs.qt6.qtbase.qtPluginPrefix}:${pkgs.qt6.qtsvg}/${pkgs.qt6.qtbase.qtPluginPrefix}:${pkgs.qt6.qtmultimedia}/${pkgs.qt6.qtbase.qtPluginPrefix}:${pkgs.qt6.qtwayland}/${pkgs.qt6.qtbase.qtPluginPrefix}''${QT_PLUGIN_PATH:+:$QT_PLUGIN_PATH}"
  '';
}
