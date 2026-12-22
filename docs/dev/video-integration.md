# MumblePlus video integration

Proposal for the desktop client and Murmur. The existing Qt preview is local only.
The first release should let two people share screens in the same channel while
either or both also use a camera. A third person using stock Mumble must still
be able to talk, hear and chat without receiving video.

## Architecture decision

Every video packet goes through Murmur, even for two people on the same LAN.
The only remote media endpoint a client connects to is its Mumble server.
There is no P2P mode, peer address exchange, STUN, TURN or extra listening port.
Use Mumble's existing session, TLS control connection and encrypted UDP transport.
Route video separately from voice so a camera can run with a muted microphone
and a screen share can never follow a whisper or linked-channel route.

```text
Camera  → capture → encoder ─┐                 ┌→ viewer A (camera + screen)
                             ├→ Murmur relay ──┼→ viewer B (screen only)
Window  → capture → encoder ─┘                 └→ viewer C (voice only, no video)
```

The publisher uploads each active rendition once, independent of viewer count.
Murmur checks subscriptions and protects each outgoing copy using the viewer's
existing session. It never needs pixels, codecs or a GPU. The client does not
promise end-to-end confidentiality from the server operator.

## Reference implementations

- [Mumble draft PR 7162](https://github.com/mumble-voip/mumble/pull/7162)
  is the closest implementation. Its commits cover video fragmentation,
  capability negotiation, relay, permissions, keyframe requests, TCP queue
  limits and viewer subscriptions. Use it as a design comparison and
  source of test cases. Design against our own requirements and benchmark the
  result. Review wire compatibility before allocating identifiers and never
  advertise compatibility with an untested draft revision.
- [FancyMumble's server](https://github.com/Fancy-Mumble/mumble-server)
  uses a WebRTC selective forwarding unit. Borrow the separation between
  publishing and watching. Keep our existing Murmur deployment and ports.
- [Kallisti](https://github.com/kallisti-chat/kallisti) demonstrates concurrent
  streams alongside Mumble clients. For MumblePlus, keep desktop audio out of
  the first release so stock users hear exactly the existing voice mix.
- [LiveKit subscriptions](https://docs.livekit.io/transport/media/subscribe/)
  inform the visibility policy. [Jitsi's codec evaluation](https://jitsi.org/blog/av1-and-more-how-does-jitsi-meet-pick-video-codecs/)
  suggests measuring CPU, bandwidth and readability before adding codecs.

## What people see

1. Join a channel with the camera and screen off. Show passive status icons
   beside names. No automatic focus, tab change or remote video download.
2. Open Video to see one grid containing cameras and screen shares. Give each
   tile an owner and source label. Keep positions stable when people speak.
   An optional Show everyone mode can add avatar tiles without subscriptions.
3. Click a tile to enlarge it above a strip of the other feeds. Click again
   to return to the grid. Keep the channel list visible. If the focused feed
   stops, return to the grid without picking another feed.
4. Camera and Share screen are independent. Preview the exact source privately,
   show the destination channel, then require Start. A cancelled picker or a
   denied request sends no frames. Show the local preview without a server echo.
5. Switching to Chat or folding the panel pauses incoming video after a short
   grace period. Keep explicit broadcasts running with visible stop controls
   on the profile bar. Closing a private preview still stops capture. Never
   carry a broadcast into another channel or restart it after reconnecting.
   Keep the existing splitter height and folded tab behavior.

## Data path

- **Negotiate first.** A client advertises a video protocol revision and
  actual decoder support in an optional handshake field. The server explicitly
  confirms a compatible revision, codecs, permissions and limits. Without
  confirmation only local preview is available. Never send new message types
  to unnegotiated peers. Check the fork's existing fields in `src/Mumble.proto`
  before assigning numbers.
- **Authorize each stream.** Murmur binds a stream ID to the authenticated
  session, current channel and source kind. Issue a fresh ID on restart.
  Allow at most one camera and one display or window per publisher initially.
  A stream announcement carries metadata only. Viewers subscribe by ID.
  Restrict forwarding to authorized subscribers in the same channel. Linked
  channels, listeners and whisper targets do not inherit access. Revoke routes
  on moves, permission changes, stop and disconnect before forwarding again.
- **Prefer voice.** Use a separate video dispatch path in `ServerHandler.cpp`
  and `src/murmur/Server.cpp`. Reserve voice capacity, pace video and bound
  queued bytes, packet rates, concurrent streams and aggregate server egress.
  Reuse transport ownership and locking. No codec work on audio or socket
  threads. Murmur forwards compressed packets without decoding.
- **Handle loss.** Stay within the current 1,024-byte UDP limit including
  framing, encryption overhead and server-added fields. Bound fragment count,
  encoded frame size, dimensions, decoded memory and frame age. Discard stale or
  incomplete frames. Coalesce and rate-limit keyframe requests on join or loss.
  A late frame must never recreate a stopped stream.
- **Account for TCP-only users.** Add a separately tested, capped tunnel mode
  after UDP works. Check each leg independently. Start with one selected feed
  at reduced bitrate. Drop whole video frames before they enter a congested TCP
  queue and pause video if voice suffers. Already queued bytes cannot be
  overtaken. Until this passes testing, show a clear UDP-required message
  and keep voice working. Never silently use the generic voice fallback.

## Implementation boundaries in this fork

- `src/mumble/VideoPreview.cpp` currently owns one capture session and stops
  it on hide. Give each source its own controller and expose a video sink for
  local rendering and encoding. Keep at most one unencoded frame waiting per
  source. Replace it with a newer frame under load. Avoid a CPU readback for
  the local preview. Measure conversion, scaling and memory copies on Wayland.
- `src/mumble/ServerHandler.cpp` currently tunnels a datagram automatically
  when UDP is unavailable. Give video an explicit transport policy. Media
  workers submit bounded batches to the transport owner. Do not queue an
  unbounded Qt event per fragment or hold the UDP lock across a frame.
- `src/murmur/Server.cpp` currently clears `aiUdpFlag` on entry to the TCP
  tunnel handler, before examining the message type. A tunneled video packet
  must never switch voice to TCP. Keep the audio behavior for valid audio,
  track video availability independently and test silent viewers using only
  the existing connectivity probes. Never require someone to unmute to watch.
- Cache eligible subscribers per stream on control changes and use stable
  session and stream generations, never queued raw user pointers. Revalidate
  membership at dispatch. Share immutable encoded fragment data across sends.
  Bound the work per iteration, including fan-out, so the voice thread can
  service its socket promptly. Follow [Murmur locking](MurmurLocking.md).
- Enforce limits on both senders and receivers. Account for copies against
  the aggregate egress budget. Prefer discarding obsolete raw frames before
  encoding. If abandoning an encoded reference frame, recover at a decodable
  boundary instead of blindly forwarding its dependents.

## Quality and feedback

With no subscribers, keep the local preview and live indicator visible, pause
the encoder and send no media. Show the publisher the viewer count. On the
first subscription, resume with a keyframe. Local preview must be clearly
distinguished from a live stream that currently has zero viewers.

Keep a stable tile for every advertised stream. Focus is a viewer preference.
Changing it must never change another viewer's layout or restart the source.
Keep the previous frame only while switching renditions of the same authorized
stream. On stop or revocation, clear pixels and pending callbacks immediately.

For text sharing, reduce frame rate before resolution. For a camera or game,
reduce resolution first. Under sustained congestion, suspend nonfocused tiles
before the focused stream. Use a labelled placeholder and a resume action.
Restore quality gradually after recovery. If video must pause, say why and
leave voice connected. With one rendition, a slow viewer can pause its own
subscription without forcing a lower resolution on everyone else.

## Benchmark gates

These are initial engineering targets, not measured results. Compare against
the same build and call with video disabled. Record CPU, memory, upload,
relay egress, encode time, dropped frames and capture-to-display latency.
Use a common clock on a local test rig for the latency measurement.

| Scenario | Initial acceptance target |
| --- | --- |
| Two shares and four cameras, ten viewers | Under a controlled 40 ms RTT and sufficient bandwidth, p95 voice playout delay rises by at most 10 ms and voice loss by at most 0.5 percentage points. |
| One 720p share at 10 fps | p95 capture-to-display below 300 ms at 40 ms RTT without induced loss. A new viewer sees a decodable frame within 1 second. |
| Uplink abruptly capped below requested video rate | Voice stays usable. Video backs off or pauses. No growth in queue age or memory over repeated cycles. |
| 0%, 1% and 5% loss, burst loss, reordering and UDP blocked on one leg | No stalls in audio, no keyframe request storm, and a clear reduced-quality or paused state. |
| Twenty focus changes, folding, then moving channels | No extra encoder per viewer, no stale video after the move and no media forwarded to unsubscribed recipients. |

## Delivery and acceptance

| Step | Change | Proof before proceeding |
| --- | --- | --- |
| 1. Native grid | Split capture lifetime from `VideoPreview::hideEvent`. Add a stream model, separate camera and display sessions, and a Qt grid driven by synthetic feeds. | Four cameras and two shares, stable focus, stop while folded, late permission callbacks, compact and wide layouts. No network or real devices needed for tests. |
| 2. Local codec | Prototype one low-latency VP8 software path. Compare direct libvpx against the draft's FFmpeg path before picking the dependency. Start with 360p at 15 fps for cameras and 720p at 10 fps for text sharing. | Local encode, fragment, reassemble and decode. Measure CPU, queue delay, text readability and recovery under simulated loss. Check the Linux, Windows and macOS packages actually include the chosen decoder. |
| 3. Control and relay | Negotiate support, publish, subscribe and revoke using synthetic packets before enabling capture over the network. Keep video opt-in on Murmur. | Stock client with Plus server, Plus client with stock server, mixed channels, denied publisher, unauthorized subscriber, session reuse and moves. Zero media delivered to stock or unsubscribed clients. |
| 4. Live UDP | Connect Qt capture and the codec to the relay. Keep a manual stop control available in every layout. | Two publishers each share a camera and screen. Viewers focus different feeds. Compare voice loss and delay with a voice-only baseline under a saturated link. |
| 5. Fallback and scaling | Test TCP-only sender, receiver and both. Add a thumbnail layer only if measurements justify a second encode. | No unbounded backlog. Hidden feeds stop consuming bandwidth. Test partial outages, rapid switches and reconnects. |

One encoded stream per source means smaller tiles save no network bandwidth
by themselves. For example, four cameras at 300 kb/s and two shares at
1.2 Mb/s total 3.6 Mb/s per viewer. Ten receiving viewers cost the relay
about 36 Mb/s outbound before transport overhead. When capacity is limited,
show avatars or paused tiles for excess feeds and prioritize the selected one.

## Build constraints

The existing `-Dvideo=ON` path needs Qt 6.6 or newer. The current Ubuntu
AppImage uses Qt 6.4.2. Add a newer Qt build to CI before promising video in
that artifact. Preserve voice-only builds. Keep capture and transport behind
separate interfaces for a future Android backend or browser gateway.
