# Developing MumblePlus

MumblePlus supports experimental screen, window and camera sharing with a
MumblePlus server. Standard Mumble clients can still join for voice and chat.

## Video sharing

The `linux-dev` preset and desktop release workflows enable `-Dvideo=ON` and
`-Dvideo-codec=ON`. They require Qt 6.6 or newer with Multimedia, Widgets and
Concurrent, plus FFmpeg with libvpx, libavcodec, libavutil and libswscale.
The Nix shell includes these dependencies. Run `mumble --check-video` to test
Qt capture initialization and a synthetic VP8 round trip without recording.

Set `experimentalvideo=true` in the server INI and restart the server to enable
sharing. The client and server negotiate support during login. Video uses the
existing encrypted UDP and TLS connections. No extra ports are required.

Open the sharing menu beside mute and deafen or use the **Video** menu.
Choose **Share screen** or **Share camera** and select a source.
Sharing starts automatically once capture produces a frame and the server
approves the request. The camera and display can run simultaneously. Click
the active source in the menu to stop it, or use **Stop sharing** to end both
broadcasts while keeping remote feeds open.

### Sharing sound

After starting a screen share, use the same menu to turn on **Share application
sound** or **Share desktop sound except Mumble**. Sound starts off and resets
when the share stops. The menu uses the existing capture selection. A window
shares the owning application's sound, which can include other windows of that
app. Desktop sharing can include notifications and other applications.
Viewers click the speaker on a playing tile to mute it or change its volume.
The setting is local to that playback and independent of microphone volume.

- Windows uses process loopback (Windows build 20348 or newer). A window
  includes its owning process and descendants. Desktop capture excludes the
  publishing Mumble process and its descendants. Sound is refused for a window
  whose process tree contains the publishing client, such as its launcher.
- macOS 13 and later uses ScreenCaptureKit with current-process audio excluded.
- Linux uses individual PulseAudio playback streams, including those provided
  by compatible PipeWire servers. It skips Mumble and unidentified processes.
  X11 window capture matches the owning process ID. The Wayland portal
  does not expose the chosen window ID to Qt. The desktop sound option
  therefore covers other applications even if the portal is showing a window.
- If a native window ID is unavailable for a window selected inside Mumble,
  its audio option is hidden. No microphone is opened by screen sharing.
  Older servers and clients continue to use the existing voice mix.

### Watching streams

On desktop drag the divider up to fold the grid or down to reopen it.
**Video > Show video panel** toggles the same panel. In compact mode use the Video tab.
Cameras play automatically. Each screen tile shows a blurred snapshot
from the start of the share. Click it to start watching. Older publishers
without thumbnail support show a plain tile until playback starts.
Click a playing tile to toggle focus. The crossed-eye button stops reception
and leaves a blurred thumbnail. Click it to resume. The pop-out button moves
the feed into its own window. F11 toggles fullscreen, Escape exits fullscreen
and closing the window returns the feed to the grid. Hover an active source
button to see its viewer count.

The grid always includes avatars for people in your channel
who have no active camera or screen share. This also works in a voice-only
conversation on a video-enabled server. Avatar tiles use the channel list's
profile pictures and speaking indicators without subscribing to any streams.
TCP fallback supports one incoming feed at a time. Moving channels stops active
broadcasts. Folding either panel pauses incoming feeds after half a second. Separate windows and your broadcasts stay live.

On Wayland, screen/window selection is delegated to the system ScreenCast portal
through Qt's FFmpeg backend; the compositor's portal implementation and PipeWire
must be running. On other platforms, Qt enumerates screens and capturable
windows. Camera access requests the platform's permission before activation.
Capture availability depends on Qt's platform backend and OS permissions;
permission denial and capture errors are displayed in the preview area.

See the [video integration plan](video-integration.md) for the remaining
performance and compatibility checks.

## Appearance

When disconnected, the default sidebar layout shows the server browser.
The public directory is disabled by default. When enabled, it appears alongside favorites and local servers.
Search by name or host. Public entries stay visible even with no users or
ping replies. Right-click the server list and toggle **Show public servers**.
If fetching the directory fails, use **Retry public server list** in the same
menu. The directory is fetched from Mumble. Querying individual
public servers for latency and user counts requires ping consent.
Use **Add server** at the top or select a server to edit or connect.
At 600 logical pixels and above, the selected server has a details panel
on the left. Narrower windows keep the actions below the list. Switching
servers during a call still opens the standalone chooser.
The sidebar layout starts with the separate Talking UI hidden. You can still
open it from the Configure menu or with a shortcut.

On login the client stores the last validated server avatar and plain-text
description in the local Mumble blob cache, keyed by host and port. Favorites
on the same endpoint share that profile. A later login refreshes it or clears
fields that the server no longer advertises. Live latency and user counts
come from the existing server pings when available.

The default sidebar layout places channels/users on the left (approximately
320 logical pixels wide) and the video/chat area on the right. A bottom user
strip shows your name and current channel, with mute, deafen and settings
buttons bound to the existing actions. The themed title bar keeps the Mumble
icon, menus and window controls. The separate icon toolbar stays hidden in
sidebar mode. Normal rows are at least 36 logical pixels high, with 28-pixel
square avatars. The bottom profile picture is 60 pixels wide. Both sizes use
slightly rounded corners for display only. The fallback tile changes color when speaking.
Uploaded pictures show voice activity with a colored border. The active theme sets the
colors for speech, whispers, shouts and muted speech. Minimal view retains
the compact voice icons.

Click your picture or username to switch profiles, create one or choose
**Edit profile**. The same controls appear in the server browser. Creating
a profile generates a certificate. The original profile uses your existing
Mumble certificate. Switching during a call asks before reconnecting.
To delete a profile, select it, open the editor and choose **Delete…**.
At least one profile must remain. Open the profile menu and choose
**Export profile…** before deleting a profile to keep its registrations.
The PKCS#12 backup contains your private key, certificate, username, bio and
avatar. Use a strong password and keep the file private. A blank password
allows anyone with the file to use your identity.

Choose **Import profile…** from the same menu to review a backup before saving.
An existing certificate updates its matching profile. A regular Mumble backup
also works and lets you fill in missing details. Stock Mumble can read the key
and certificate, but may discard the extra profile data on re-export. Server
passwords are separate and never included in this backup.

The local file next to the settings JSON has a `.profiles` suffix. It contains
usernames, bios, avatars and the private keys for additional profiles. Protect
it as you would your Mumble certificate backup. The original certificate stays
in Mumble settings. Profiles share the server list. A favorite never selects
a username or certificate. Murmur still controls registrations and permissions
and may enforce the registered name for a certificate.

A saved profile publishes its picture and plain-text **About me** using normal
Mumble avatar and comment messages after login. Changes apply on Save. Every
server you join can retain that data. Removing a local profile does not erase
it remotely. The client skips fields over the server's limits. Select **Change
avatar**, then drag and zoom a PNG or GIF before choosing **Use picture**.
The editor produces a 256 × 256 square up to 128 KiB. The input limit is
8 MiB and 4096 pixels per dimension. GIFs are limited to 60 frames and a
total of 32 Mi pixels. Building requires giflib 5.1+, included in the Nix shell.

On a server password prompt, **Save password on this device** remembers the
password after authentication. It is stored in the local SQLite database in
plain text, shared by profiles for that hostname and port. Use the server's
**…** menu to forget it or sign in as SuperUser for one session. SuperUser
credentials are never saved by this flow. Legacy favorite passwords are only
reused for the original profile with a matching name.

Large embedded chat images fit inside a 300 × 180 preview. Click an image
to open the original in the image viewer. External images stay blocked.

Hover over a user for their avatar, name and a short plain-text description.
Click the comment icon to read the complete formatted comment.

The list and profile strip share an avatar player. It pauses on the current
frame at rest and resumes during speech, whispers and shouts. The crop editor
previews the animation using the GIF frame delays. Frame delays have an 80 ms minimum.
Speaking uses a steady theme-colored outline around profile pictures.
The client looks up the existing Mumble texture hash in its cache and requests
missing images from the server. No extra ports or protocol changes are needed.
Unsupported formats and dimensions use the fallback avatar in this view.
The server and stock clients retain their existing avatar behavior.

Below 600 logical pixels the full-width profile sits above the channels.
Drag the divider above Chat and Video down to leave only the tabs.
Drag it back up or select either tab to reopen the pane. Folding or returning to Chat pauses incoming video.
Choosing a source opens Video. The menu button replaces the menus
when they would crowd the window controls.

Set `servername="My server"` in the server INI for a custom display name
(up to 128 UTF-8 bytes, shared across virtual servers). This leaves public
registration and the actual root channel name unchanged. MumblePlus sends
ServerSync field 51004 when a client requests the description. An empty
name falls back to the existing root title or host. Server information
identifies MumblePlus even with video disabled.

The top channel keeps its join and context actions. The information button
shows connection details and the optional `serverdescription` from the server
INI. Restart Murmur after editing it. The description is limited to 4096
UTF-8 bytes and shared across virtual servers. When HTML is enabled the
existing Mumble HTML checks and document resource restrictions apply.
The client requests the description in Authenticate field 51002 and receives
it in ServerSync field 51002. The greeting appears only in chat.

Set `serveravatar=server.png` in the server INI and restart Murmur. Use a
256×256 PNG up to 256 KiB relative to the INI directory. This setting applies
to all virtual servers. Clients request the image in Authenticate field 51001.
Murmur sends it only on request, in ServerSync field 51001. Both are optional
fork extensions on the existing connection. Without a usable image the sidebar
and information dialog show the initial of the root name or host.

Set `serverbanner=banner.png` beside the avatar setting and restart Murmur to
display a banner above the server name in the channel list and in Server
Information. The image must be a 768×256 PNG up to 256 KiB. Relative paths
resolve from the INI directory. Mount the image in the container as well
when using Docker.

In **Edit profile**, choose **Add banner**, drag the image into position,
adjust the zoom and save the profile. The client stores the cropped 300×100
PNG locally and includes it in profile exports. The banner is visible to
other compatible clients across the server. Murmur keeps it for the session.
Select the image again to change or remove it.

Clients opt in with `Authenticate.profile_banners`. The server confirms
support in `ServerSync.profile_banners` and can include `server_banner`.
The client then sends its own `UserState.profile_banner` (32 KiB maximum).
An empty byte string clears it. Voice and video settings are independent
of banner support.

Disable **Use channel sidebar layout** to return to the saved legacy layout.
The four legacy layout selectors have been removed from the settings page.

The main window uses a themed title bar by default in normal view, with
minimize, maximize/restore, close, double-click maximize, and window-system
dragging/resizing. The title bar uses the original Mumble headset path in the theme's icon color.
Press **Ctrl+Shift+M** to enter or exit Minimal View, including while menus are
hidden. The window keeps its visibility when switching frame styles. With
sidebar layout enabled, the client restores the window geometry and rebuilds
the fixed dock layout. To recover from a bad saved layout, start the rebuilt
client with `--no-window-states` to open in normal view without restoring the
saved geometry or docks.
The close button goes through Mumble's existing close handling, including its
configured tray/quit behavior. Hover over the Mumble icon to see the window title.

Disable **Use themed window title bar** under **Settings > Configure > User
Interface** for native decorations. As a startup recovery override, launch with
`MUMBLE_NATIVE_TITLEBAR=1`; this does not overwrite the stored preference.
Dialogs retain their native window decorations in this milestone. Real window
manager/compositor behavior needs testing on each supported desktop; offscreen
tests cover controls, menu ownership, and fallback layout, not OS gestures.

The same settings page offers [bundled palette themes](../../themes/Palettes/README.md)
in a thumbnail gallery. Enable **Switch themes with the system** to choose
separate light and dark preferences. The palette styles reuse the matching
default Mumble stylesheet with only its color values changed.

## Branches

- `master` is the main branch for this fork.
- `feature/video` contains video development and is merged into `master` after
  validation.

Future features use separate branches based on `master`. The `upstream` remote
points to official Mumble; selectively merge or cherry-pick its fixes into the
fork. No pull request to the upstream project is required. The earlier `custom`
branch is unused. Do not infer video support from Mumble's version number or
release name.

## Install the NixOS client

### From GitHub without a flake input

For a channel-based NixOS configuration, add this entry to your existing
`environment.systemPackages` list, then run `sudo nixos-rebuild switch`.

```nix
environment.systemPackages = [
  (import (builtins.fetchTarball "https://github.com/timaaos/mumble/archive/master.tar.gz") { inherit pkgs; })
];
```

This tracks master subject to Nix's fetch cache. For a pure flake evaluation
without adding an input, use a full commit ID in place of `REV` below.
Update the ID when you want to upgrade.

```nix
environment.systemPackages = [
  (builtins.getFlake "github:timaaos/mumble/REV").packages.${pkgs.stdenv.hostPlatform.system}.default
];
```

### Using flakes

With flakes enabled, run the master branch directly or install it in
your user profile. Nix fetches the three required submodules at pinned
revisions when the source archive omits them.

```sh
nix run github:timaaos/mumble/master
nix profile add github:timaaos/mumble/master
```

For a flake-based NixOS configuration, add this input to your flake.

```nix
inputs.mumble-plus.url = "github:timaaos/mumble/master";
```

Expose your flake inputs to your NixOS module through
`specialArgs = { inherit inputs; };` in `nixosSystem`. In the module,
include `inputs` in the function arguments and add the package.

```nix
environment.systemPackages = [
  inputs.mumble-plus.packages.${pkgs.stdenv.hostPlatform.system}.default
];
```

Run `nix flake update mumble-plus` in your system flake when you want a newer
revision. Rebuild with your usual `nixos-rebuild switch` command.

### From a local checkout

From a checkout with submodules, build and try the Qt 6 client using your
configured nixpkgs channel. The initial build is independent of the development
build in `build/linux-dev`.

```sh
git submodule update --init --recursive
nix-build
./result/bin/mumble-plus
```

To keep this build in your user profile, run `nix profile add "$(readlink -f result)"`.
Launch **MumblePlus** from the desktop menu or run `mumble-plus`. The package
includes local video previews, PipeWire, PulseAudio and ALSA support. It uses
the nixpkgs RNNoise and SpeexDSP libraries. This package builds only the client.

For a system-wide installation using a non-flake NixOS configuration, add
the following package to your existing list, adjusting the checkout path.

```nix
environment.systemPackages = [
  (import /media/add/prog/mumble/source { inherit pkgs; })
];
```

Rebuild your system with `sudo nixos-rebuild switch` after changing the
configuration or updating the checkout. The launcher and binary have their
own names. The client uses the same settings, certificates and database paths
as Mumble, so close Mumble before running MumblePlus and back up your profile
before switching.

## Linux development baseline

From the repository root on NixOS, enter the development shell:

```sh
nix-shell
```

The shell uses the configured `nixpkgs` channel; it is not a locked dependency
snapshot. A working Nix daemon and network access may be needed on first use.
It supplies Qt 6, the compiler environment, and the native dependencies for the
`linux-dev` preset. Mumble's dependency provider fetches missing supported
dependencies at the revisions in `dependencies.json`. In particular, the server
requires SOCI 4.1.4 or newer; an older distribution package is insufficient.
The provider can build the required SOCI version with SQLite support.
The first configuration also downloads RNNoise's model from `media.xiph.org`;
the `[download ...]` progress messages can appear before configuration finishes.

On other Linux distributions, install the dependencies in
[the Linux build instructions](build-instructions/build_linux.md) instead.

Configure, build, and test:

```sh
git submodule update --init --recursive
cmake --preset linux-dev
cmake --build --preset linux-dev --parallel 2
ctest --preset linux-dev
```

The preset builds both applications and the offline tests in `build/linux-dev`.
It uses Debug, standalone translation units, SQLite, and warnings as errors.
It disables optional overlays, positional audio plugins, Ice RPC, service
discovery, Speech Dispatcher, JACK, and PortAudio. ALSA, PipeWire, and PulseAudio
retain their upstream defaults. These choices reduce development dependencies;
they do not change the project's default configuration or release requirements.
Tests use Qt's offscreen platform without changing the client's display backend.

After a successful build, the executables are:

```sh
./build/linux-dev/mumble
./build/linux-dev/mumble-server --help
```

Use an explicit test configuration and database when starting a local server;
do not point development builds at an existing production database.

## Required compatibility

| Client | Server | Required behavior |
| --- | --- | --- |
| Standard Mumble | Fork | Existing voice, text, channels, and ACL behavior |
| Fork | Standard Mumble | Existing features work; video remains unavailable |
| Fork | Fork, video disabled | Existing features work; video remains unavailable |
| Fork | Fork, video enabled | Existing features plus negotiated video |

New protocol messages may only be sent after the receiving endpoint explicitly
advertises support. Standard clients must never receive video payloads or
fork-specific message types. Compatibility requires integration tests against
unmodified upstream binaries, not only tests between forked endpoints.

## Video milestones

1. **Baseline:** compile both applications, run the offline suite, and verify
   voice and text using standard and forked clients on a development server.
2. **Media prototype:** compare native WebRTC against direct SRTP/RTP to a
   server-managed forwarding service. Measure package size, idle memory,
   capture/encode CPU, latency, packet-loss recovery, and behavior under
   bandwidth pressure. Include hardware and software encoding. Select the
   implementation based on those results.
3. **Negotiation and authorization:** specify an extension namespace, protocol
   revision, feature negotiation, stream lifecycle, and service interface.
   Enforce publish/watch permissions using authenticated server state. Bound
   signaling sizes, rates, and pending requests. Advertised capability alone
   never grants permission.
4. **Screen-sharing slice:** publish one selected screen or window to multiple
   viewers in the same channel. Include a sharing indicator, Stop sharing,
   automatic grid playback and per-stream stop controls. Start with Linux Wayland portal/PipeWire
   and X11 capture, targeting configurable quality up to 1080p at 30 fps.
5. **Camera video:** add camera selection, preview, participant video, and
   concurrent screen/camera tracks using the same media transport.
6. **Release:** validate Windows and macOS capture and packaging, network
   fallbacks, resource limits, and the full compatibility matrix.

Voice and existing control traffic retain their current transports. Video uses
a separate encrypted media path and bounded queues. The media service forwards
encoded streams only to active subscribers, avoiding server-side transcoding.
Forwarding increases server egress with the number of subscribers; set limits
and measure behavior before choosing capacity targets.

The deployment target is no additional public listening ports: reuse the
configured Mumble TCP and UDP port number. A separate media service communicates
with Murmur over local IPC. The prototype must demonstrate compatible socket
sharing and authenticated dispatch before selecting a transport; WebRTC's
standard packet demultiplexing alone does not cover Mumble's encrypted UDP
packets. Preserve the standard-client path and avoid routing arbitrary UDP
traffic by an assumed identifying prefix. TCP-only video fallback remains a
design decision: sharing the control connection can delay voice tunneled over
TCP and control messages, even if video has a lower application-level priority.

Media access must end when users disconnect, are kicked, change channels, lose
permission, or when the media service restarts. Revalidate authorization on
reconnect and subscription changes; possession of an old session identifier is
insufficient. Keep media work out of the server's voice thread and follow
[the locking rules](MurmurLocking.md) when accessing shared state.

Acceptance includes packet loss, blocked UDP, changing bandwidth, stalled viewers,
late joins requiring a keyframe, and service failure while voice continues.
Choose measurable voice-latency and video-resource budgets from the baseline
before evaluating the implementation. Recording and remote
control are deferred.


## Fork builds

Pushes to master run one unsigned release build per platform (Linux x86-64,
Windows x86-64 and macOS ARM64). Dispatch MumblePlus with linux_arm enabled
to substitute ARM64 Linux. Dispatch the FreeBSD workflow separately. Artifacts
expire after five days. Desktop builds include video and run the packaged client with `--check-video`.
No upstream build number, signing service or publication token is required.

## MumblePlus server on Docker Compose

The Linux x86-64 build on master publishes `ghcr.io/<owner>/<repository>-server:latest`
and a tag containing the full commit SHA. The first GHCR package is private by
default. Make it public or authenticate Docker with a token that can read packages.

The image runs as UID 1000 and reads `MUMBLE_CUSTOM_CONFIG_FILE`, defaulting
to `/config/murmur.ini`. Keep the existing database path, bind mounts, and
TCP and UDP port mappings. Murmur resolves relative paths beside the INI.
For a read-only config directory, set `logfile=/data/murmur.log` or use
`logfile=` for console logging only. Check that the container user can read the config
and write the database directory, including SQLite journal files. If the old
container used a different UID and GID, set Compose's `user` to that numeric pair.

Pull the image before downtime. Stop the old container and back up the complete
data directory and config before starting the new server. Add
`experimentalvideo=true` under the general settings in the INI to enable video.
Stock clients can continue to use voice and chat. To roll back, stop the new
server and restore the backup and previous image tag before restarting.
