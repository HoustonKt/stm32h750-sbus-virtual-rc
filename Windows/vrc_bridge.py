"""Relay fresh STM32 CDC packets to PX4 SITL without changing VRC1."""

import argparse
from dataclasses import dataclass
import socket
import struct
import time
import zlib


VID_PID = (0x1209, 0x0002)
MAGIC = b"VRC1"
BODY = struct.Struct("<4sBBBBIQ10H")
PACKET_SIZE = BODY.size + 4
MAX_BUFFERED = PACKET_SIZE * 12
FRAME_LOST = 1
FAILSAFE = 2


@dataclass(frozen=True)
class Frame:
    packet: bytes
    sequence: int
    sample_us: int
    flags: int
    channels: tuple[int, ...]


def decode(packet):
    if len(packet) != PACKET_SIZE or packet[:4] != MAGIC:
        return None
    _, version, flags, count, reserved, sequence, stamp, *channels = BODY.unpack_from(packet)
    if (version, count, reserved) != (1, 10, 0) or flags & ~3:
        return None
    if not 0 < stamp <= (2**63 - 1) // 2 or any(value > 2047 for value in channels):
        return None
    if zlib.crc32(packet[:BODY.size]) != struct.unpack_from("<I", packet, BODY.size)[0]:
        return None
    return Frame(packet, sequence, stamp, flags, tuple(channels))


class Stream:
    """Extract the exact UDP datagram from a split or coalesced CDC read."""

    def __init__(self):
        self.buffer = bytearray()

    def feed(self, data):
        self.buffer.extend(data)
        while True:
            offset = self.buffer.find(MAGIC)
            if offset < 0:
                del self.buffer[:-3]
                return
            if offset:
                del self.buffer[:offset]
            if len(self.buffer) < PACKET_SIZE:
                return
            frame = decode(bytes(self.buffer[:PACKET_SIZE]))
            if frame is None:
                del self.buffer[0]
            else:
                del self.buffer[:PACKET_SIZE]
                yield frame


class Relay:
    """Keep one source watermark across CDC re-enumeration and drop stale buffers."""

    def __init__(self, sock, destination, stale_ms):
        self.sock = sock
        self.destination = destination
        self.max_lag_us = stale_ms * 1000
        self.sequence = None
        self.sample_us = None
        self.min_offset = None
        self.reconnect()

    def reconnect(self):
        self.stream = Stream()
        self.latest = None
        self.latest_us = 0
        self.last_good_us = None
        self.need_baseline = True
        self.network_error = None
        self.rejected = False

    def _accept(self, frame, now_us):
        offset = now_us - frame.sample_us
        if self.sequence is not None:
            delta = (frame.sequence - self.sequence) & 0xFFFFFFFF
            if not 0 < delta < 0x80000000 or frame.sample_us <= self.sample_us:
                return False
            if abs(offset - self.min_offset) > self.max_lag_us:
                return False
        self.sequence = frame.sequence
        self.sample_us = frame.sample_us
        self.min_offset = offset if self.min_offset is None else min(offset, self.min_offset)
        return True

    def feed(self, data, now_us):
        newest = None
        for frame in self.stream.feed(data):
            if self._accept(frame, now_us):
                newest = frame
            else:
                self.rejected = True
        if newest is None:
            return None

        self.rejected = False
        self.latest = newest
        self.latest_us = now_us
        if self.need_baseline:
            # 串口刚打开或积压清空后，丢弃整批数据，只建立新的接收边界。
            self.need_baseline = False
            return None
        try:
            self.sock.sendto(newest.packet, self.destination)
        except OSError as error:
            self.network_error = error
            return None
        self.network_error = None
        if not newest.flags:
            self.last_good_us = now_us
        return newest

    def status(self, now_us):
        if self.network_error is not None:
            return f"UDP error: {self.network_error}"
        if self.rejected and (self.latest is None or now_us - self.latest_us >= self.max_lag_us):
            return "stale or restarted source; check MCU/receiver session"
        if self.latest is None:
            return "waiting for fresh SBUS"
        if now_us - self.latest_us >= self.max_lag_us:
            return "SBUS timeout"
        if self.latest.flags & FAILSAFE:
            return "FAILSAFE"
        if self.latest.flags & FRAME_LOST:
            if self.last_good_us is None or now_us - self.last_good_us >= self.max_lag_us:
                return "SBUS timeout (frame_lost)"
            return "FRAME LOST"
        return "waiting for next frame" if self.last_good_us is None else "OK"


def open_serial(serial, name):
    port = serial.Serial(baudrate=115200, timeout=0.025)
    port.port = name
    port.dtr = False
    port.rts = False
    try:
        port.open()
        port.reset_input_buffer()
        port.dtr = True
    except (OSError, serial.SerialException):
        port.close()
        raise
    return port


def read_serial(port, relay):
    """Wait for one byte, then drain available data once. Drop an oversized queue."""
    first = port.read(1)
    if not first:
        return None
    waiting = port.in_waiting
    if waiting >= MAX_BUFFERED:
        port.reset_input_buffer()
        relay.reconnect()
        return None
    return relay.feed(first + port.read(waiting), time.monotonic_ns() // 1000)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--host", required=True, help="WSL2 IPv4 address")
    parser.add_argument("--port", type=int, default=14600, help="PX4 Virtual RC UDP port")
    parser.add_argument("--com", help="select a COM port belonging to this CDC VID/PID")
    parser.add_argument("--serial-number", help="USB serial number to select one board")
    parser.add_argument("--stale-ms", type=int, default=120, help="local age/absence threshold")
    parser.add_argument("--monitor", action="store_true", help="print ten raw channels four times per second")
    args = parser.parse_args()
    if not 1 <= args.port <= 65535 or not 50 <= args.stale_ms <= 200:
        parser.error("--port must be 1..65535 and --stale-ms must be 50..200")
    if args.com and args.serial_number:
        parser.error("choose either --com or --serial-number")

    try:
        import serial
        from serial.tools import list_ports
    except ImportError:
        parser.exit(2, "Install pySerial with python -m pip install -r Windows/requirements.txt\n")

    try:
        host = socket.gethostbyname(args.host)
    except OSError as error:
        parser.error(str(error))
    destination = (host, args.port)
    selected_serial = args.serial_number
    last_message = ""

    def show(message):
        nonlocal last_message
        if message != last_message:
            print(message, flush=True)
            last_message = message

    try:
        with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as sock:
            sock.bind(("0.0.0.0", 0))
            sock.setblocking(False)
            relay = Relay(sock, destination, args.stale_ms)
            print(f"VRC1 UDP {sock.getsockname()[1]} -> {host}:{args.port}. Ctrl+C stops forwarding.", flush=True)
            while True:
                ports = [entry for entry in list_ports.comports()
                         if (entry.vid, entry.pid) == VID_PID
                         and (args.com is None or entry.device.upper() == args.com.upper())
                         and (selected_serial is None or entry.serial_number == selected_serial)]
                if len(ports) != 1:
                    target = f" on {args.com}" if args.com else ""
                    message = f"Waiting for H750 Virtual RC{target} (press K3 on the disarmed simulator)."
                    if len(ports) > 1:
                        message = "Multiple H750 devices: select --com or --serial-number."
                    show(message)
                    time.sleep(0.5)
                    continue
                name = ports[0].device
                try:
                    with open_serial(serial, name) as port:
                        selected_serial = ports[0].serial_number
                        relay.reconnect()
                        print(f"Connected to {name}", flush=True)
                        printed_us = 0
                        while True:
                            read_serial(port, relay)
                            now = time.monotonic_ns() // 1000
                            status = relay.status(now)
                            show(status)
                            frame = relay.latest
                            if args.monitor and frame and now - printed_us >= 250_000:
                                fields = " ".join(f"CH{i}={v:4}" for i, v in enumerate(frame.channels, 1))
                                if now - relay.latest_us < relay.max_lag_us:
                                    print(f"seq={frame.sequence} flags={frame.flags} {fields}", flush=True)
                                printed_us = now
                except (OSError, serial.SerialException) as error:
                    relay.reconnect()
                    show(f"{name} unavailable: {error}")
                    time.sleep(0.5)
    except KeyboardInterrupt:
        print("\nBridge stopped. The PX4 receiver will time out.", flush=True)


if __name__ == "__main__":
    main()
