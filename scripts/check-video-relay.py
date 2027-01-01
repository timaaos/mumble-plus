#!/usr/bin/env python3
"""Check the MumblePlus TCP video relay on loopback using a disposable server."""

import argparse
from contextlib import ExitStack
import importlib.util
import secrets
import socket
import ssl
import struct
import subprocess
import sys
import tempfile
import time
import zlib
from pathlib import Path


class Client:
    def __init__(self, port, name, revision, enabled=True, password=""):
        # Only connect to the temporary server with its freshly generated certificate.
        context = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        context.check_hostname = False
        context.verify_mode = ssl.CERT_NONE
        self.socket = context.wrap_socket(socket.create_connection(("127.0.0.1", port), timeout=3))
        self.send(0, proto.Version(version_v1=0x10700))
        auth = proto.Authenticate(username=name, opus=True, password=password)
        if revision:
            auth.request_server_description = True
            auth.profile_banners = True
            auth.screen_audio = name != "Idle"
            auth.video_protocol_revision = revision
            auth.video_tcp_only = True
        self.banners = bool(revision)
        self.send(2, auth)
        sync = proto.ServerSync.FromString(self.read(5))
        self.session = sync.session
        assert sync.profile_banners == self.banners
        assert sync.HasField("server_name") == bool(revision)
        if revision:
            assert sync.server_name == "Relay test"
        assert sync.video_protocol_revision == (revision if enabled else 0)
        assert sync.screen_audio == bool(enabled and revision and auth.screen_audio)
        if enabled and revision:
            self.read(127, control.RESET)

    def barrier(self):
        # A reply ensures the server processed earlier requests on this connection.
        self.send(3, proto.Ping(timestamp=1))
        assert proto.Ping.FromString(self.read(3)).timestamp == 1

    def send(self, kind, data):
        if not isinstance(data, bytes):
            data = data.SerializeToString()
        self.socket.sendall(struct.pack("!HI", kind, len(data)) + data)

    def receive(self, size):
        data = bytearray()
        while len(data) < size:
            part = self.socket.recv(size - len(data))
            if not part:
                raise EOFError("Server closed connection")
            data.extend(part)
        return bytes(data)

    def read(self, kind, operation=None):
        while True:
            message, size = struct.unpack("!HI", self.receive(6))
            data = self.receive(size)
            if message == 9 and not self.banners:
                assert not proto.UserState.FromString(data).HasField("profile_banner")
            if message == 4:
                raise RuntimeError(proto.Reject.FromString(data))
            if message in (1, 127) and message != kind:
                raise AssertionError(f"Unexpected media message {message} while waiting for {kind}")
            if message == kind and (operation is None or control.FromString(data).operation == operation):
                return data

    def expect_silence(self):
        self.socket.settimeout(0.3)
        try:
            while True:
                try:
                    first = self.receive(1)
                except TimeoutError:
                    return
                # Once a message starts, a timeout means the connection stalled.
                self.socket.settimeout(3)
                message, size = struct.unpack("!HI", first + self.receive(5))
                assert message not in (1, 127), f"Unexpected media message {message}"
                self.receive(size)
                self.socket.settimeout(0.3)
        finally:
            self.socket.settimeout(3)


def video_packets(stream, width, height, rate):
    codec_path = Path(__file__).with_name("check-video-codec.py")
    spec = importlib.util.spec_from_file_location("video_codec", codec_path)
    codec = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(codec)
    encoded = codec.ffmpeg("-f", "lavfi", "-i", f"testsrc2=size={width}x{height}:rate=10",
                           "-frames:v", "1", "-c:v", "libvpx", "-deadline", "realtime",
                           "-cpu-used", "6", "-lag-in-frames", "0", "-b:v", rate, "-f", "ivf", "pipe:1")
    payload = next(codec.frames(encoded))[12:]
    assert payload[0] & 1 == 0
    parts = [payload[i:i + 960] for i in range(0, len(payload), 960)]
    assert 1 < len(parts) <= 96
    assert len(payload) + len(parts) * 64 <= 64000, "Test frame exceeds TCP burst budget"
    packets = [b"\x7f" + udp.VideoFragment(stream_id=stream, frame_number=1, fragment_index=index,
                                      fragment_count=len(parts), keyframe=True, payload=part).SerializeToString()
               for index, part in enumerate(parts)]
    assert all(len(packet) + 4 <= 1024 for packet in packets), "Encrypted datagram exceeds UDP budget"
    return packets


def check(port, password):
    admin = Client(port, "SuperUser", 0, password=password)
    admin.send(7, proto.ChannelState(parent=0, name="Separate"))
    while True:
        channel = proto.ChannelState.FromString(admin.read(7))
        if channel.name == "Separate":
            break
    assert channel.channel_id
    sender = Client(port, "Sender", 1)
    viewer = Client(port, "Viewer", 1)
    idle = Client(port, "Idle", 1)
    stock = Client(port, "Stock", 0)
    future = Client(port, "Future", 2, enabled=False)
    # Synchronize before testing standalone banner updates, including removal.
    viewer.barrier()

    def chunk(kind, data):
        return struct.pack("!I", len(data)) + kind + data + struct.pack("!I", zlib.crc32(kind + data))

    banner = (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack("!IIBBBBB", 300, 100, 8, 2, 0, 0, 0))
              + chunk(b"IDAT", zlib.compress(bytes(901 * 100))) + chunk(b"IEND", b""))
    for image in (banner, b""):
        sender.send(9, proto.UserState(session=sender.session, profile_banner=image))
        update = proto.UserState.FromString(viewer.read(9))
        assert update.session == sender.session and update.HasField("profile_banner")
        assert update.profile_banner == image
        stock.barrier()
    print("PASS: profile banner updates restricted to compatible clients")
    future.send(127, control(operation=control.PUBLISH, source=control.CAMERA,
                             width=640, height=360, request_id=1, channel_id=0))
    future.barrier()
    sender.send(127, control(operation=control.PUBLISH, source=control.CAMERA,
                             width=640, height=360, request_id=99, channel_id=123))
    denied = control.FromString(sender.read(127, control.REJECT_PUBLISH))
    assert denied.request_id == 99
    sender.send(127, control(operation=control.PUBLISH, source=control.CAMERA,
                             width=640, height=360, request_id=1, channel_id=0, preview_rgb=b"x" * 432))
    camera = control.FromString(sender.read(127, control.ANNOUNCE))
    assert not camera.preview_rgb
    stream = camera.stream_id
    assert stream
    viewer.read(127, control.ANNOUNCE)
    idle.read(127, control.ANNOUNCE)
    sender.send(127, control(operation=control.PUBLISH, source=control.DISPLAY,
                             width=1280, height=720, request_id=2, channel_id=0, preview_rgb=b"rgb" * 144))
    screen = control.FromString(sender.read(127, control.ANNOUNCE)).stream_id
    assert screen and screen != stream
    for recipient in (viewer, idle):
        entry = control.FromString(recipient.read(127, control.ANNOUNCE))
        assert entry.stream_id == screen and entry.preview_rgb == b"rgb" * 144

    def subscribe(stream_id):
        viewer.send(127, control(operation=control.SUBSCRIBE, stream_id=stream_id))
        update = control.FromString(sender.read(127, control.REQUEST_KEYFRAME))
        assert update.stream_id == stream_id and update.viewer_count == 1
        assert update.tcp_only

    camera_packets = video_packets(stream, 640, 360, "180k")
    screen_packets = video_packets(screen, 1280, 720, "480k")

    def transmit(packets, number):
        expected = []
        for packet in packets:
            fragment = udp.VideoFragment.FromString(packet[1:])
            fragment.frame_number = number
            data = b"\x7f" + fragment.SerializeToString()
            expected.append(data)
            sender.send(1, data)
        return expected

    viewer.send(127, control(operation=control.SUBSCRIBE, stream_id=999999, request_id=42))
    rejection = control.FromString(viewer.read(127, control.REJECT_SUBSCRIBE))
    assert rejection.stream_id == 999999 and rejection.request_id == 42
    subscribe(stream)
    sound = udp.VideoFragment(stream_id=stream, frame_number=1, fragment_count=1, screen_audio=True,
                              payload=b"\xf8\xff\xfe")
    sender.send(1, b"\x7f" + sound.SerializeToString())  # Cameras cannot publish sound.
    malformed = udp.VideoFragment(stream_id=stream, frame_number=1, fragment_count=1,
                                  keyframe=True, payload=b"invalid")
    sender.send(1, b"\x7f" + malformed.SerializeToString())
    sender.barrier()
    for packet in camera_packets:
        idle.send(1, packet)
    idle.barrier()
    viewer.expect_silence()
    for packet in reversed(camera_packets[1:]):
        sender.send(1, packet)
    sender.barrier()
    viewer.barrier()
    sender.send(1, camera_packets[0])
    assert [viewer.read(1) for _ in camera_packets] == camera_packets

    def change_camera_transport(tcp_only):
        # When keyframe requests are throttled, the server sends VIEWERS first, then a deferred
        # REQUEST_KEYFRAME. Consume the latter before testing another stream.
        viewer.send(127, control(operation=control.TRANSPORT, tcp_only=tcp_only))
        update = control.FromString(sender.read(127, control.REQUEST_KEYFRAME))
        assert update.stream_id == stream and update.viewer_count == 1 and update.tcp_only == tcp_only, update

    change_camera_transport(False)
    change_camera_transport(True)
    subscribe(screen)
    sound.stream_id = screen
    audio_packet = b"\x7f" + sound.SerializeToString()
    idle.send(1, audio_packet)  # Neither owner nor negotiated for sound.
    idle.barrier()
    viewer.expect_silence()
    # A revision-one viewer without screen_audio can still watch this display.
    idle.send(127, control(operation=control.SUBSCRIBE, stream_id=screen))
    joining = control.FromString(sender.read(127, control.REQUEST_KEYFRAME))
    assert joining.stream_id == screen and joining.viewer_count == 2, joining
    sender.send(1, audio_packet)
    assert viewer.read(1) == audio_packet
    idle.expect_silence()
    idle.send(127, control(operation=control.UNSUBSCRIBE, stream_id=screen))
    leaving = control.FromString(sender.read(127, control.VIEWERS))
    assert leaving.stream_id == screen and leaving.viewer_count == 1
    transmit(camera_packets, 2)
    expected = transmit(screen_packets, 1)
    assert [viewer.read(1) for _ in expected] == expected

    # A legacy peer still receives voice and can send chat during a share.
    voice = udp.Audio(target=0, frame_number=1, opus_data=b"\xf8\xff\xfe")
    sender.send(1, b"\x00" + voice.SerializeToString())
    for recipient in (stock, future, viewer, idle):
        packet = recipient.read(1)
        assert packet[0] == 0
        received = udp.Audio.FromString(packet[1:])
        assert received.sender_session == sender.session and received.opus_data == voice.opus_data
    stock.send(11, proto.TextMessage(session=[sender.session], message="Voice and video"))
    chat = proto.TextMessage.FromString(sender.read(11))
    assert chat.actor == stock.session and chat.message == "Voice and video"
    viewer.expect_silence()
    idle.expect_silence()
    stock.expect_silence()
    future.expect_silence()
    # Exhaust the control budget before stopping the screen broadcast.
    for _ in range(32):
        sender.send(127, control(operation=control.REQUEST_KEYFRAME, stream_id=screen))
    sender.send(127, control(operation=control.STOP, stream_id=screen))
    assert control.FromString(viewer.read(127, control.STOP)).stream_id == screen
    sender.send(127, control(operation=control.PUBLISH, source=control.DISPLAY,
                             width=1280, height=720, request_id=4, channel_id=0))
    limited = control.FromString(sender.read(127, control.REJECT_PUBLISH))
    assert limited.request_id == 4 and limited.rate_limited
    expected = transmit(camera_packets, 3)
    assert [viewer.read(1) for _ in expected] == expected
    for _ in range(32):
        viewer.send(127, control(operation=control.REQUEST_KEYFRAME, stream_id=screen))
    change_camera_transport(False)
    viewer.send(127, control(operation=control.UNSUBSCRIBE, stream_id=stream))
    sender.read(127, control.VIEWERS)
    transmit(camera_packets, 4)
    sender.barrier()
    viewer.expect_silence()
    sender.send(9, proto.UserState(session=sender.session, channel_id=channel.channel_id))
    assert control.FromString(viewer.read(127, control.STOP)).stream_id == stream
    sender.read(127, control.RESET)
    # Use an independent viewer so rate limiting cannot mask a channel isolation failure.
    assert control.FromString(idle.read(127, control.STOP)).stream_id == screen
    assert control.FromString(idle.read(127, control.STOP)).stream_id == stream
    idle.send(127, control(operation=control.SUBSCRIBE, stream_id=stream, request_id=43))
    assert control.FromString(idle.read(127, control.REJECT_SUBSCRIBE)).request_id == 43
    sender.send(127, control(operation=control.PUBLISH, source=control.CAMERA,
                             width=640, height=360, request_id=3, channel_id=channel.channel_id))
    new_stream = control.FromString(sender.read(127, control.ANNOUNCE)).stream_id
    assert new_stream and new_stream != stream
    idle.send(127, control(operation=control.SUBSCRIBE, stream_id=new_stream, request_id=44))
    assert control.FromString(idle.read(127, control.REJECT_SUBSCRIBE)).request_id == 44
    idle.barrier()
    viewer.barrier()
    idle.expect_silence()
    viewer.expect_silence()
    idle.send(9, proto.UserState(session=idle.session, channel_id=channel.channel_id))
    idle.read(127, control.RESET)
    assert control.FromString(idle.read(127, control.ANNOUNCE)).stream_id == new_stream
    idle.send(127, control(operation=control.SUBSCRIBE, stream_id=new_stream, request_id=45))
    assert control.FromString(sender.read(127, control.REQUEST_KEYFRAME)).stream_id == new_stream
    sender.send(9, proto.UserState(session=sender.session, self_mute=True))
    sender.barrier()
    packets = video_packets(new_stream, 640, 360, "180k")
    for packet in packets:
        sender.send(1, packet)
    assert [idle.read(1) for _ in packets] == packets
    admin.send(9, proto.UserState(session=sender.session, mute=True))
    assert control.FromString(sender.read(127, control.STOP)).stream_id == new_stream
    assert control.FromString(idle.read(127, control.STOP)).stream_id == new_stream
    sender.send(127, control(operation=control.PUBLISH, source=control.CAMERA,
                             width=640, height=360, request_id=5, channel_id=channel.channel_id))
    assert control.FromString(sender.read(127, control.REJECT_PUBLISH)).request_id == 5
    publisher = Client(port, "Publisher", 1)
    publish = control(operation=control.PUBLISH, source=control.DISPLAY,
                      width=1280, height=720, request_id=1, channel_id=0, preview_rgb=b"abc" * 144)
    publisher.send(127, publish)
    original = control.FromString(publisher.read(127, control.ANNOUNCE)).stream_id
    assert control.FromString(viewer.read(127, control.ANNOUNCE)).stream_id == original
    publisher.socket.close()
    assert control.FromString(viewer.read(127, control.STOP)).stream_id == original
    publisher = Client(port, "Publisher", 1)
    publisher.send(127, publish)
    replacement = control.FromString(publisher.read(127, control.ANNOUNCE)).stream_id
    assert replacement and replacement != original
    returning = Client(port, "Returning", 1)
    catalog = control.FromString(returning.read(127, control.ANNOUNCE))
    assert catalog.stream_id == replacement and catalog.preview_rgb == publish.preview_rgb
    returning.barrier()
    returning.send(127, control(operation=control.SUBSCRIBE, stream_id=original, request_id=1))
    assert control.FromString(returning.read(127, control.REJECT_SUBSCRIBE)).request_id == 1
    returning.send(127, control(operation=control.SUBSCRIBE, stream_id=replacement, request_id=2))
    update = control.FromString(publisher.read(127, control.REQUEST_KEYFRAME))
    assert update.stream_id == replacement and update.viewer_count == 1
    packets = video_packets(replacement, 1280, 720, "480k")
    for packet in packets:
        publisher.send(1, packet)
    assert [returning.read(1) for _ in packets] == packets
    returning.send(127, control(operation=control.SUBSCRIBE, stream_id=replacement, request_id=3))
    returning.barrier()
    publisher.barrier()
    publisher.expect_silence()
    returning.socket.close()
    update = control.FromString(publisher.read(127, control.VIEWERS))
    assert update.stream_id == replacement and update.viewer_count == 0
    publisher.socket.close()
    future.socket.close()
    admin.socket.close()
    print("PASS: self-mute preserves video and moderator mute revokes publication")
    print("PASS: negotiation, TCP frame assembly, source switching, voice, chat, isolation, unsubscribe and stop")


def check_certificate_policy(port, password):
    # Client deliberately has no client certificate. The password is still mandatory.
    for name, supplied, expected in (("SuperUser", "wrong", proto.Reject.WrongUserPW),
                                     ("Guest", "", proto.Reject.NoCertificate)):
        try:
            Client(port, name, 0, password=supplied)
        except RuntimeError as error:
            reject = error.args[0]
            assert isinstance(reject, proto.Reject) and reject.type == expected, reject
        else:
            raise AssertionError(f"Unexpected certificate-free login for {name}")
    admin = Client(port, "SuperUser", 0, password=password)
    admin.barrier()
    admin.socket.close()
    print("PASS: certificate-required server accepts SuperUser by password only")


def check_disabled(port):
    client = Client(port, "Disabled", 1, enabled=False)
    client.send(127, control(operation=control.PUBLISH, source=control.CAMERA,
                             width=640, height=360, request_id=1, channel_id=0))
    client.barrier()
    client.expect_silence()
    print("PASS: video disabled by default")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("server", help="Server executable or Docker image")
    parser.add_argument("--container", action="store_true", help="Run the server in Docker")
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as directory, ExitStack() as cleanup:
        root = Path(directory)
        sys.path.insert(0, directory)
        source = Path(__file__).resolve().parents[1] / "src"
        subprocess.run(["protoc", f"-I{source}", f"--python_out={root}",
                        "Mumble.proto", "MumbleUDP.proto"], check=True)
        global proto, udp, control
        import Mumble_pb2 as proto
        import MumbleUDP_pb2 as udp
        control = proto.VideoControl
        # The first boot creates server 0 and its SuperUser. Keep that database
        # for the password setup and the video-enabled restart in both modes.
        if args.container:
            volume = "mumbleplus-test-" + secrets.token_hex(8) + "-data"
            subprocess.run(["docker", "volume", "create", volume], check=True)
            cleanup.callback(subprocess.run, ["docker", "volume", "rm", volume], check=True)
        for enabled, require_cert in ((False, False), (True, False), (False, True)):
            with socket.socket() as probe:
                probe.bind(("127.0.0.1", 0))
                port = probe.getsockname()[1]
            ini = root / "server.ini"
            database = "/data/db.sqlite" if args.container else root / "db.sqlite"
            settings = f"host=127.0.0.1\nport={port}\ndatabase={database}\n"
            # Murmur resolves relative logs beside the INI, which is read-only in Docker.
            if args.container:
                settings += "logfile=/data/murmur.log\n"
            settings += "servername=Relay test\n"
            if require_cert:
                settings += "certrequired=true\n"
            ini.write_text(settings + ("experimentalvideo=true\n" if enabled else ""))
            password = secrets.token_hex(24)
            if args.container:
                name = "mumbleplus-test-" + secrets.token_hex(8)
                command = ["docker", "run", "--rm", "-i", "--network=host",
                           "-v", f"{volume}:/data", "-v", f"{ini}:/config/murmur.ini:ro",
                           "-e", "MUMBLE_CUSTOM_CONFIG_FILE=/config/murmur.ini"]
                setup = [*command, args.server]
                launch = [*command, "--name", name, args.server]
            else:
                setup = [Path(args.server).resolve(), "--ini", ini]
                launch = [*setup, "--foreground"]
            if enabled or require_cert:
                subprocess.run([*setup, "--read-su-pw", "0"], input=password + "\n",
                               text=True, cwd=root, check=True, timeout=20)
            server = subprocess.Popen(launch, cwd=root, stdin=subprocess.DEVNULL)
            try:
                for _ in range(100):
                    if server.poll() is not None:
                        raise RuntimeError("Server exited during startup")
                    try:
                        with socket.create_connection(("127.0.0.1", port), timeout=1):
                            break
                    except ConnectionRefusedError:
                        time.sleep(0.1)
                if require_cert:
                    check_certificate_policy(port, password)
                elif enabled:
                    check(port, password)
                else:
                    check_disabled(port)
            finally:
                if args.container and server.poll() is None:
                    subprocess.run(["docker", "stop", "--timeout", "3", name], timeout=10)
                server.terminate()
                server.wait(timeout=5)


if __name__ == "__main__":
    main()
