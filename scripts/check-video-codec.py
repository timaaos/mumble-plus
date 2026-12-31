#!/usr/bin/env python3
"""Exercise low-latency VP8 with synthetic frames and a local fragment round trip."""

import argparse
import hashlib
import struct
import subprocess
import time


def ffmpeg(*args, data=None):
    return subprocess.run(
        ["ffmpeg", "-hide_banner", "-loglevel", "error", "-nostdin", *args],
        input=data, stdout=subprocess.PIPE, check=True,
    ).stdout


def frames(stream):
    if stream[:4] != b"DKIF" or stream[8:12] != b"VP80":
        raise ValueError("Expected a VP8 IVF stream")
    offset = struct.unpack_from("<H", stream, 6)[0]
    while offset < len(stream):
        size = struct.unpack_from("<I", stream, offset)[0]
        end = offset + 12 + size
        if not size or end > len(stream):
            raise ValueError("Invalid frame size")
        yield stream[offset:end]
        offset = end


def decode(stream):
    return ffmpeg("-f", "ivf", "-i", "pipe:0", "-f", "framemd5", "pipe:1", data=stream)


def check(width, height, fps, bitrate, seconds, tcp=False):
    started = time.perf_counter()
    encoded = ffmpeg(
        "-f", "lavfi", "-i", f"testsrc2=size={width}x{height}:rate={fps}",
        "-frames:v", str(seconds * fps), "-an", "-c:v", "libvpx",
        "-deadline", "realtime", "-cpu-used", "6", "-lag-in-frames", "0",
        "-g", str(fps), "-b:v", bitrate, "-f", "ivf", "pipe:1",
    )
    encode_time = time.perf_counter() - started
    packets = list(frames(encoded))
    max_wire_bytes = 0
    rebuilt = bytearray(encoded[:32])
    for packet in packets:
        # Model a small payload budget. The IVF header stays local.
        payload = packet[12:]
        fragments = [payload[offset:offset + 960] for offset in range(0, len(payload), 960)]
        if len(fragments) > 96:
            raise ValueError("Frame exceeds the client fragment limit")
        wire_bytes = len(payload) + len(fragments) * 64
        max_wire_bytes = max(max_wire_bytes, wire_bytes)
        if wire_bytes > (64000 if tcp else 96 * 1024):
            raise ValueError(f"Frame exceeds the relay burst allowance: {wire_bytes} bytes")
        arrived = dict(reversed(list(enumerate(fragments))))
        rebuilt.extend(packet[:12])
        rebuilt.extend(b"".join(arrived[index] for index in range(len(fragments))))
    if rebuilt != encoded:
        raise ValueError("Fragment reassembly changed the encoded stream")
    checksums = decode(bytes(rebuilt))
    decoded = [line.rsplit(b",", 1)[-1].strip() for line in checksums.splitlines()
               if not line.startswith(b"#")]
    if len(decoded) != seconds * fps:
        raise ValueError(f"Expected {seconds * fps} decoded frames, got {len(decoded)}")
    # Simulate loss by abandoning the damaged group and restarting at a keyframe.
    keyframe = next(index for index, packet in enumerate(packets[fps:], fps)
                    if packet[12] & 1 == 0)
    recovered = decode(encoded[:32] + b"".join(packets[keyframe:]))
    recovered = [line.rsplit(b",", 1)[-1].strip() for line in recovered.splitlines()
                 if not line.startswith(b"#")]
    if recovered != decoded[keyframe:]:
        raise ValueError("Decoded output did not recover at the next keyframe")
    kbps = sum(len(packet) - 12 for packet in packets) * 8 / (1000 * seconds)
    digest = hashlib.sha256(b"".join(decoded)).hexdigest()[:12]
    print(f"{width}x{height}@{fps}: {len(decoded)} frames, {kbps:.0f} kb/s, "
          f"largest frame with overhead {max_wire_bytes} bytes, encode wall time {encode_time:.2f}s, recovered at frame {keyframe}, checksum {digest}")


def check_image_content():
    # Match the two-tone I420 input used by the packaged client check.
    pixels = bytes([48]) * (640 * 180) + bytes([208]) * (640 * 180) + bytes([128]) * (640 * 180)
    encoded = ffmpeg("-f", "rawvideo", "-pix_fmt", "yuv420p", "-s", "640x360", "-r", "15",
                     "-i", "pipe:0", "-frames:v", "1", "-c:v", "libvpx", "-deadline", "realtime",
                     "-cpu-used", "6", "-lag-in-frames", "0", "-b:v", "300k", "-f", "ivf", "pipe:1",
                     data=pixels)
    decoded = ffmpeg("-f", "ivf", "-i", "pipe:0", "-pix_fmt", "yuv420p", "-f", "rawvideo",
                     "pipe:1", data=encoded)
    if len(decoded) != len(pixels) or decoded[640 * 90] > 64 or decoded[640 * 270] < 192:
        raise ValueError("VP8 round trip changed the two-tone image")
    print("VP8 two-tone image passed")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--seconds", type=int, default=3)
    args = parser.parse_args()
    if args.seconds < 2:
        parser.error("--seconds must be at least 2 to test keyframe recovery")
    check_image_content()
    check(640, 360, 15, "300k", args.seconds)
    check(1280, 720, 30, "2000k", args.seconds)
    check(640, 360, 15, "180k", args.seconds, tcp=True)
    check(1280, 720, 10, "480k", args.seconds, tcp=True)


if __name__ == "__main__":
    main()
