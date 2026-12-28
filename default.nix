# Build this checkout with nix-build, or import it with the system's pkgs.
{ pkgs ? import <nixpkgs> { } }:

let
  inherit (pkgs) lib qt6;

  # GitHub source archives omit submodules. Use the revisions recorded by
  # the gitlinks for the three required by the Linux client.
  submodule = file: args:
    lib.optionalString (!(builtins.pathExists (./3rdparty + "/${args.repo}/${file}"))) ''
      mkdir -p "3rdparty/${args.repo}"
      cp -R "${pkgs.fetchFromGitHub args}/." "3rdparty/${args.repo}/"
    '';
in
pkgs.stdenv.mkDerivation {
  pname = "mumble-plus";
  version = "1.7.0";

  # Keep checked-out submodules but exclude local builds and downloaded models.
  src = lib.cleanSourceWith {
    src = lib.cleanSource ./.;
    filter = path: type:
      let name = baseNameOf path;
      in !(builtins.elem name [ "build" "rnnoise-src" "speexdsp" "__pycache__" ])
         && !(lib.hasPrefix "result" name && type == "symlink");
  };

  nativeBuildInputs = with pkgs; [
    cmake
    ninja
    librsvg
    pkg-config
    python3
    qt6.qttools
    qt6.wrapQtAppsHook
  ];

  buildInputs = with pkgs; [
    qt6.qtbase
    qt6.qtsvg
    qt6.qtmultimedia
    ffmpeg-full
    qt6.qtwayland
    alsa-lib
    boost
    cli11
    flac
    giflib
    libcap
    libogg
    libopus
    libpulseaudio
    libsndfile
    libvorbis
    libx11
    libxext
    libxi
    mpg123
    nlohmann_json
    openssl
    pipewire
    poco
    protobuf
    rnnoise
    spdlog
    speexdsp
    sqlite
    utf8cpp
  ];

  postUnpack = ''
    pushd "$sourceRoot"
    ${submodule "CompilerFlags.cmake" {
      owner = "Krzmbrzl";
      repo = "cmake-compiler-flags";
      rev = "c0e8552d47be4270a1c31b0be693c43faff51537";
      hash = "sha256-Mgn3In3tZuxG0oKH35TaHR/Hrx2lwviheFLZwKzHjww=";
    }}
    ${submodule "flags/4x3" {
      owner = "lipis";
      repo = "flag-icons";
      rev = "38dbe5f294c9692804d3516d617b3dd991c17ecc";
      hash = "sha256-20JL+mwPD3/gf24HOP2z/t/VkoqtgWpfxgYB/XWfYRI=";
    }}
    ${submodule "CMakeLists.txt" {
      owner = "wolfpld";
      repo = "tracy";
      rev = "897aec5b062664d2485f4f9a213715d2e527e0ca";
      hash = "sha256-K1lQNRS8+ju9HyKNVXtHqslrPWcPgazzTitvwkIO3P4=";
    }}
    popd
  '';

  postPatch = ''
    patchShebangs scripts
    substituteInPlace src/mumble/main.cpp \
      --replace-fail 'setDesktopFileName("info.mumble.Mumble")' 'setDesktopFileName("MumblePlus")'
  '';

  cmakeFlags = [
    "-Dclient=ON"
    "-Dserver=OFF"
    "-Dvideo=ON"
    "-Dvideo-codec=ON"
    "-Doverlay=OFF"
    "-Dplugins=OFF"
    "-Dbundled-rnnoise=OFF"
    "-Dbundled-speex=OFF"
    "-Djackaudio=OFF"
    "-Dportaudio=OFF"
    "-Dspeechd=OFF"
    "-Dzeroconf=OFF"
    "-Dupdate=OFF"
    "-Dcrash-report=OFF"
    "-Dwarnings-as-errors=OFF"
    "-Dlto=OFF"
    "-DFETCHCONTENT_FULLY_DISCONNECTED=ON"
  ];

  # Avoid file collisions with upstream Mumble in the same Nix profile.
  installPhase = ''
    runHook preInstall
    cmake --install . --prefix "$out" --component mumble_client
    mv "$out/bin/mumble" "$out/bin/mumble-plus"
    install -Dm644 auxiliary_files/info.mumble.Mumble.desktop "$out/share/applications/MumblePlus.desktop"
    substituteInPlace "$out/share/applications/MumblePlus.desktop" \
      --replace-fail 'Name=Mumble' 'Name=MumblePlus' \
      --replace-fail 'Exec=mumble %u' 'Exec=mumble-plus %u' \
      --replace-fail 'Icon=mumble' 'Icon=mumble-plus'
    icons="$out/share/icons/hicolor"
    install -Dm644 "$src/icons/mumble-plus.svg" "$icons/scalable/apps/mumble-plus.svg"
    mkdir -p "$icons/256x256/apps"
    rsvg-convert -w 256 -h 256 "$src/icons/mumble-plus.svg" -o "$icons/256x256/apps/mumble-plus.png"
    install -Dm644 "$src/LICENSE" "$out/share/doc/mumble-plus/LICENSE"
    runHook postInstall
  '';

  # These audio backends are loaded dynamically.
  preFixup = ''
    qtWrapperArgs+=(--prefix LD_LIBRARY_PATH : "${lib.makeLibraryPath [ pkgs.pipewire pkgs.libpulseaudio ]}")
  '';

  doInstallCheck = true;
  installCheckPhase = ''
    runHook preInstallCheck
    QT_QPA_PLATFORM=offscreen "$out/bin/mumble-plus" --version
    runHook postInstallCheck
  '';

  meta = {
    description = "MumblePlus voice chat client with profiles, themes, screen sharing and camera video";
    license = lib.licenses.bsd3;
    mainProgram = "mumble-plus";
    platforms = lib.platforms.linux;
  };
}
