#!/usr/bin/env python3
"""Build and send compressed JCOS binary deltas over COM1 (115200 8N1)."""
from __future__ import annotations

import argparse
import binascii
import hashlib
import socket
import struct
import sys
import time
import zlib
from pathlib import Path

BLOCK = 65536
PACKET = 1024
HEADER = struct.Struct("<8sIIII32s32s32s")
FRAME = struct.Struct("<4sIHH")
# Match the firmware's u32 wire lengths, including block/header rounding.
BUILD_LIMIT = 0xFFFFFFFF - (BLOCK - 1)
PATCH_LIMIT = 0xFFFFFFFF - HEADER.size
INDEX_BLOCK_LIMIT = 1024 * 1024
HELLO, START, DATA, FINISH, BOOT, ROLLBACK = range(6)
ACK, NAK, ERROR = 0x80, 0x81, 0x82


def sha(data: bytes) -> bytes:
    return hashlib.sha256(data).digest()


def crc(data: bytes) -> int:
    return binascii.crc32(data) & 0xFFFFFFFF


def validate_build_sizes(kernel_size: int, rootfs_size: int) -> None:
    if kernel_size < 64 or rootfs_size < 1:
        raise ValueError("expected an ELF64 kernel and nonempty root archive")
    if 16 + kernel_size + rootfs_size > BUILD_LIMIT:
        raise ValueError(f"kernel + root archive exceed the update format's {BUILD_LIMIT:,}-byte build limit")


def bundle(kernel: bytes, rootfs: bytes) -> bytes:
    validate_build_sizes(len(kernel), len(rootfs))
    if not kernel.startswith(b"\x7fELF\x02\x01") or len(kernel) < 64 or not rootfs:
        raise ValueError("expected a little-endian ELF64 kernel and nonempty root archive")
    return struct.pack("<8sII", b"JCOSBLD1", len(kernel), len(rootfs)) + kernel + rootfs


def read_build(directory: Path) -> bytes:
    validate_build_sizes((directory / "KERNEL.ELF").stat().st_size, (directory / "ROOTFS.TAR").stat().st_size)
    return bundle((directory / "KERNEL.ELF").read_bytes(), (directory / "ROOTFS.TAR").read_bytes())


def slot_record(kernel: bytes, rootfs: bytes, generation: int = 1) -> bytes:
    record = struct.pack("<8sQII32s32sI", b"JCOSSLO1", generation, len(kernel), len(rootfs),
                         sha(kernel), sha(rootfs), 0)
    return record + struct.pack("<I", crc(record))


def lz4_compress(data: bytes) -> bytes:
    """Greedy LZ4 block encoder; small enough to keep packaging dependency free."""
    result = bytearray()
    table: dict[bytes, int] = {}
    anchor = pos = 0

    def length(value: int) -> None:
        while value >= 255:
            result.append(255)
            value -= 255
        result.append(value)

    # LZ4 requires the last five bytes to be literals and the last match to
    # start at least twelve bytes before the end of the uncompressed block.
    while pos <= len(data) - 12:
        key = data[pos:pos + 4]
        previous = table.get(key, -1)
        table[key] = pos
        if previous < 0 or pos - previous > 65535:
            pos += 1
            continue
        match = 4
        maximum = len(data) - 5 - pos
        while match < maximum and data[previous + match] == data[pos + match]:
            match += 1
        literals = pos - anchor
        result.append((min(literals, 15) << 4) | min(match - 4, 15))
        if literals >= 15:
            length(literals - 15)
        result.extend(data[anchor:pos])
        result.extend(struct.pack("<H", pos - previous))
        if match >= 19:
            length(match - 19)
        pos += match
        anchor = pos
    literals = len(data) - anchor
    result.append(min(literals, 15) << 4)
    if literals >= 15:
        length(literals - 15)
    result.extend(data[anchor:])
    return bytes(result)


def delta_blocks(base: bytes, target: bytes):
    """Rsync-style rolling Adler32 matches plus BSDiff-style additive literals.

    Weak checksums only locate candidates; every COPY is compared byte for byte.
    Bounded candidate lists keep repetitive files from causing quadratic work.
    """
    window = 64
    # Keep the host's match index bounded for multi-GiB builds. Power-of-two
    # strides preserve alignment with the 64 KiB output blocks. The rolling
    # search still compares candidates byte for byte at arbitrary new offsets.
    stride = window
    while max(0, (len(base) - window) // stride + 1) > INDEX_BLOCK_LIMIT:
        stride *= 2
    index: dict[int, list[int]] = {}
    for offset in range(0, len(base) - window + 1, stride):
        weak = zlib.adler32(base[offset:offset + window])
        candidates = index.setdefault(weak, [])
        if len(candidates) < 4:
            candidates.append(offset)
    for start in range(0, len(target), BLOCK):
        end = min(start + BLOCK, len(target))
        commands: list[tuple[int, int, int]] = []
        pos = anchor = start
        weak = zlib.adler32(target[pos:pos + window]) if end - pos >= window else 0
        while pos + window <= end:
            match_offset = -1
            match_size = 0
            for offset in index.get(weak, ()):
                if base[offset:offset + window] != target[pos:pos + window]:
                    continue
                size = window
                maximum = min(end - pos, len(base) - offset)
                while size + 1024 <= maximum and base[offset + size:offset + size + 1024] == \
                        target[pos + size:pos + size + 1024]:
                    size += 1024
                while size < maximum and base[offset + size] == target[pos + size]:
                    size += 1
                if size > match_size:
                    match_offset, match_size = offset, size
            if match_size:
                if pos > anchor:
                    commands.append((1, anchor, pos - anchor))
                commands.append((0, match_offset, match_size))
                pos += match_size
                anchor = pos
                weak = zlib.adler32(target[pos:pos + window]) if end - pos >= window else 0
            else:
                # Adler32's rolling recurrence, including its initial +1.
                a, b = weak & 0xFFFF, weak >> 16
                a = (a - target[pos] + (target[pos + window] if pos + window < end else 0)) % 65521
                b = (b - window * target[pos] + a - 1) % 65521
                weak = (b << 16) | a
                pos += 1
        if anchor < end:
            commands.append((1, anchor, end - anchor))

        def encode(additive: bool) -> bytes:
            raw = bytearray()
            for op, offset, size in commands:
                if op == 0:
                    raw.extend(struct.pack("<BII", 0, offset, size))
                elif additive and offset + size <= len(base):
                    raw.extend(struct.pack("<BII", 2, offset, size))
                    raw.extend((target[i] - base[i]) & 255 for i in range(offset, offset + size))
                else:
                    raw.extend(struct.pack("<BI", 1, size))
                    raw.extend(target[offset:offset + size])
            packed = lz4_compress(bytes(raw))
            if len(packed) >= len(raw):
                packed = bytes(raw)
            return struct.pack("<II", len(packed), len(raw)) + packed

        yield min((encode(False), encode(True)), key=len)


def make_patch(base: bytes, target: bytes) -> bytes:
    if not 16 <= len(base) <= BUILD_LIMIT or not 16 <= len(target) <= BUILD_LIMIT:
        raise ValueError("invalid build length")
    payload = b"".join(delta_blocks(base, target))
    if len(payload) > PATCH_LIMIT:
        raise ValueError("patch exceeds firmware limit")
    header = HEADER.pack(b"JCOSUPD1", len(base), len(target), (len(target) + BLOCK - 1) // BLOCK,
                         len(payload), sha(base), sha(target), sha(payload))
    return header + payload


def parse_patch(patch: bytes):
    if len(patch) < HEADER.size:
        raise ValueError("truncated update header")
    magic, base_size, target_size, blocks, size, base_hash, target_hash, packed_hash = HEADER.unpack_from(patch)
    if magic != b"JCOSUPD1" or not 16 <= base_size <= BUILD_LIMIT or not 16 <= target_size <= BUILD_LIMIT \
            or blocks != (target_size + BLOCK - 1) // BLOCK or not 0 < size <= PATCH_LIMIT \
            or size != len(patch) - HEADER.size or sha(patch[HEADER.size:]) != packed_hash:
        raise ValueError("invalid or corrupt update package")
    return base_size, target_size, blocks, size, base_hash, target_hash


def frame(sequence: int, kind: int, payload: bytes = b"") -> bytes:
    if len(payload) > PACKET:
        raise ValueError("oversize packet")
    data = FRAME.pack(b"JUP1", sequence, kind, len(payload)) + payload
    return data + struct.pack("<I", crc(data))


class Link:
    def __init__(self, args):
        if args.tcp:
            host, port = args.tcp.rsplit(":", 1)
            self.device = socket.create_connection((host, int(port)), timeout=1)
            self.device.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
            self.device.settimeout(0.1)
            self.read = self.device.recv
            self.write = self.device.sendall
        else:
            try:
                import serial
            except ImportError as exc:
                raise ValueError("physical serial ports need pyserial: python -m pip install pyserial") from exc
            self.device = serial.Serial(args.port, 115200, timeout=0.1, write_timeout=5,
                                        rtscts=False, dsrdtr=False, xonxoff=False)
            self.device.dtr = self.device.rts = True
            # Reading 4096 bytes with a serial timeout would add 100 ms to
            # every short ACK. Drain available bytes, blocking only for one.
            self.read = lambda count: self.device.read(max(1, min(count, self.device.in_waiting)))
            self.write = self.device.write
        self.buffer = bytearray()

    def close(self):
        self.device.close()

    def receive(self, timeout: float):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            while True:
                start = self.buffer.find(b"JUP1")
                if start < 0:
                    self.buffer[:] = self.buffer[-3:]
                    break
                del self.buffer[:start]
                if len(self.buffer) < FRAME.size:
                    break
                _, sequence, kind, size = FRAME.unpack_from(self.buffer)
                if size > PACKET:
                    del self.buffer[0]
                    continue
                total = FRAME.size + size + 4
                if len(self.buffer) < total:
                    break
                packet = bytes(self.buffer[:total])
                if crc(packet[:-4]) != struct.unpack_from("<I", packet, total - 4)[0]:
                    del self.buffer[0]
                    continue
                del self.buffer[:total]
                return sequence, kind, packet[FRAME.size:-4]
            try:
                data = self.read(4096)
            except (socket.timeout, TimeoutError):
                continue
            if not data and isinstance(self.device, socket.socket):
                raise OSError("serial TCP connection closed")
            self.buffer.extend(data)
        raise TimeoutError("no valid reply")


def exchange(link, sequence: int, kind: int, payload: bytes = b"", timeout: float = 2,
             retries: int = 10) -> bytes:
    packet = frame(sequence, kind, payload)
    for _ in range(retries):
        link.write(packet)
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            try:
                reply_seq, reply_kind, reply = link.receive(max(0.01, deadline - time.monotonic()))
            except TimeoutError:
                break
            if reply_seq != sequence:
                continue
            if reply_kind == ERROR:
                raise ValueError("target refused update: " + reply.decode("ascii", errors="replace"))
            if reply_kind == ACK:
                return reply
            if reply_kind == NAK:
                break
    raise TimeoutError(f"packet {sequence} was not acknowledged after {retries} attempts")


def transfer(link, patch: bytes | None, action: str, wait: float = 120) -> None:
    info = parse_patch(patch) if patch is not None else None
    print("Waiting for the UEFI updater; reboot or power on JCOS now.", flush=True)
    deadline = time.monotonic() + wait
    while True:
        try:
            identity = exchange(link, 0, HELLO, timeout=0.5, retries=1)
            break
        except TimeoutError:
            if time.monotonic() >= deadline:
                raise TimeoutError("updater not found during boot window")
    if len(identity) != 36:
        raise ValueError("unexpected updater identity")
    base_size = struct.unpack_from("<I", identity)[0]
    print(f"Installed build: {identity[4:].hex()} ({base_size:,} bytes)")
    if action == "status":
        exchange(link, 1, BOOT, timeout=0.2)
        return
    if action == "rollback":
        exchange(link, 1, ROLLBACK, timeout=120)
        exchange(link, 2, BOOT, timeout=0.2)
        print("Previous verified slot selected. Booting it now.")
        return
    if info[0] != base_size or info[4] != identity[4:]:
        exchange(link, 1, BOOT, timeout=0.2)
        raise ValueError("installed base SHA-256 differs; rebuild the patch from the exact installed artifacts")
    exchange(link, 1, START, patch[:HEADER.size])
    sequence = 2
    payload = memoryview(patch)[HEADER.size:]
    began = time.monotonic()
    last_report = began
    for offset in range(0, len(payload), PACKET):
        exchange(link, sequence, DATA, bytes(payload[offset:offset + PACKET]))
        sequence += 1
        if time.monotonic() - last_report >= 1:
            done = min(offset + PACKET, len(payload))
            print(f"\r{done:,}/{len(payload):,} patch bytes ({done / len(payload):.1%})", end="", flush=True)
            last_report = time.monotonic()
    print("\nReconstructing, flushing and verifying the inactive slot...", flush=True)
    exchange(link, sequence, FINISH, timeout=180)
    # Explicit BOOT keeps FINISH retryable if its acknowledgement was lost.
    exchange(link, sequence + 1, BOOT, timeout=0.2)
    elapsed = time.monotonic() - began
    print(f"Update verified and selected; {len(payload):,} patch bytes in {elapsed:.1f}s. Booting now.")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    build = sub.add_parser("make", help="compare whole .img files, compact bases, or build directories")
    build.add_argument("--base", type=Path, required=True, help="installed .img, .jbase snapshot, or build directory")
    build.add_argument("--new", type=Path, required=True, help="new .img or build directory")
    build.add_argument("--output", type=Path, required=True)
    snapshot = sub.add_parser("snapshot", help="retain a compact installed base from an image or compiled build")
    source = snapshot.add_mutually_exclusive_group(required=True)
    source.add_argument("--image", type=Path, help="whole JCOS disk image")
    source.add_argument("--build", type=Path, help="compiled directory with BOOTX64.EFI, KERNEL.ELF and ROOTFS.TAR")
    snapshot.add_argument("--output", type=Path, required=True)
    for command in ("send", "status", "rollback"):
        child = sub.add_parser(command)
        endpoint = child.add_mutually_exclusive_group(required=True)
        endpoint.add_argument("--port", help="host serial port, e.g. COM7 or /dev/ttyUSB0")
        endpoint.add_argument("--tcp", help="QEMU serial socket, e.g. 127.0.0.1:4444")
        child.add_argument("--wait", type=float, default=120, help="seconds to wait for a target reboot")
        if command == "send":
            child.add_argument("patch", type=Path)
    args = parser.parse_args()
    try:
        if args.command == "make":
            from com_update_source import atomic_output, patch_sources, read_source
            if args.output.resolve() in (args.base.resolve(), args.new.resolve()):
                raise ValueError("patch output must differ from its input files")
            base_source, target_source = read_source(args.base), read_source(args.new)
            base, target = base_source.data, target_source.data
            print(f"Base: {base_source.description}; target: {target_source.description}")
            patch = patch_sources(base_source, target_source)
            parse_patch(patch)
            with atomic_output(args.output) as file:
                file.write(patch)
            print(f"Patch: {len(patch):,} bytes for {len(target):,} build bytes ({len(patch) / len(target):.2%})")
            print(f"Base SHA-256:   {sha(base).hex()}\nTarget SHA-256: {sha(target).hex()}")
            print(f"115200 8N1 wire-time floor: {(len(patch) + (len(patch) // PACKET + 1) * 32) / 11520:.1f}s")
        elif args.command == "snapshot":
            from com_update_source import read_image, read_source, save_snapshot
            input_path = args.image if args.image is not None else args.build
            if args.output.resolve() == input_path.resolve():
                raise ValueError("snapshot output must differ from its input")
            if args.build is not None and not args.build.is_dir():
                raise ValueError("--build must be a compiled build directory")
            source = read_image(input_path) if args.image is not None else read_source(input_path)
            save_snapshot(source, args.output)
            print(f"Saved {source.description}: {args.output.stat().st_size:,} snapshot bytes "
                  f"for {len(source.data):,} build bytes")
            print(f"Installed base SHA-256: {sha(source.data).hex()}")
        else:
            patch = args.patch.read_bytes() if args.command == "send" else None
            if patch is not None:
                parse_patch(patch)
            link = Link(args)
            try:
                transfer(link, patch, args.command, args.wait)
            finally:
                link.close()
    except (OSError, ValueError, TimeoutError) as exc:
        print(f"serial update failed: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
