"""Exercise the serial stream and UDP relay without hardware."""

from pathlib import Path
import struct
import sys
import unittest
import zlib

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Windows"))
from vrc_bridge import Relay, Stream, decode


def packet(seq, stamp, flags=0, channels=tuple(range(10))):
    body = struct.pack("<4sBBBBIQ10H", b"VRC1", 1, flags, 10, 0, seq, stamp, *channels)
    return body + struct.pack("<I", zlib.crc32(body))


class DatagramSink:
    def __init__(self):
        self.packets = []

    def sendto(self, frame, address):
        self.packets.append((frame, address))


class BridgeTests(unittest.TestCase):
    def test_stream_errors_and_split(self):
        stream = Stream()
        good = packet(4, 10, 3)
        bad_crc = good[:-1] + bytes((good[-1] ^ 1,))
        bad_channel = packet(5, 20, channels=(2048,) + tuple(range(9)))
        self.assertEqual(list(stream.feed(b"noise" + bad_crc + bad_channel + good[:3])), [])
        frames = list(stream.feed(good[3:] + good))
        self.assertEqual([frame.packet for frame in frames], [good, good])
        self.assertEqual(frames[0].flags, 3)
        self.assertIsNone(decode(b"short"))

    def test_wrap_reconnect_and_no_replay(self):
        sink = DatagramSink()
        destination = ("127.0.0.1", 14600)
        relay = Relay(sink, destination, 120)
        self.assertIsNone(relay.feed(packet(0xFFFFFFFE, 10_000), 210_000))
        frame1 = packet(0xFFFFFFFF, 20_000)
        relay.feed(frame1, 220_000)
        frame2 = packet(0, 30_000, 2)
        relay.feed(frame2, 230_000)
        self.assertEqual(relay.status(230_000), "FAILSAFE")
        relay.feed(frame2, 240_000)
        relay.feed(packet(1, 30_000), 240_000)  # 冻结时间，不刷新有效控制。
        relay.reconnect()
        relay.feed(frame2, 250_000)
        relay.feed(packet(1, 50_000), 250_000)  # 重连首批只建边界。
        frame3 = packet(2, 60_000)
        relay.feed(frame3, 260_000)
        self.assertEqual(sink.packets, [(frame, destination) for frame in (frame1, frame2, frame3)])
        self.assertEqual(relay.status(380_000), "SBUS timeout")

    def test_newest_only_and_age(self):
        sink = DatagramSink()
        destination = ("127.0.0.1", 14600)
        relay = Relay(sink, destination, 120)
        relay.feed(packet(1, 100_000), 110_000)
        relay.feed(packet(2, 110_000), 250_000)  # 队列里过时的有效帧。
        relay.feed(packet(10, 7_000_000), 251_000)  # 时钟跳变。
        newest = packet(12, 251_000, 1)
        relay.feed(packet(11, 250_000) + newest, 261_000)
        self.assertEqual(sink.packets, [(newest, destination)])
        self.assertEqual(relay.status(261_000), "SBUS timeout (frame_lost)")


if __name__ == "__main__":
    unittest.main()
