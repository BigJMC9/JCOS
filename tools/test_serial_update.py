#!/usr/bin/env python3
"""Exercise real C delta decoding, UEFI slot writes and serial retry semantics."""
from __future__ import annotations

import argparse
import hashlib
import os
import random
import re
import shutil
import struct
import subprocess
import tempfile
from pathlib import Path

import serial_update as up
import make_usb_image as image_tool
import validate_image as image_check


def check(value, message):
    if not value:
        raise AssertionError(message)


def packets(data):
    result = []
    while data:
        check(len(data) >= 16, "short reply")
        magic, seq, kind, size = up.FRAME.unpack_from(data)
        total = 16 + size
        check(magic == b"JUP1" and len(data) >= total, "bad reply framing")
        check(up.crc(data[:total - 4]) == struct.unpack_from("<I", data, total - 4)[0], "bad reply CRC")
        result.append((seq, kind, data[12:total - 4]))
        data = data[total:]
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--cc", default="clang")
    parser.add_argument("--build-dir", type=Path, default=Path("build/host-tests"))
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent
    build = args.build_dir.resolve()
    build.mkdir(parents=True, exist_ok=True)
    suffix = ".exe" if os.name == "nt" else ""
    codec = build / ("update-codec" + suffix)
    firmware = build / ("serial-update-firmware" + suffix)
    flags = [args.cc, "-std=c11", "-Wall", "-Wextra", "-Werror", "-O2"]
    subprocess.run(flags + [str(root / "tools/tests/update_codec_test.c"),
                           str(root / "loader/update_codec.c"), "-o", str(codec)], check=True)
    subprocess.run(flags + ["-DJCOS_UPDATE_TEST", str(root / "tools/tests/serial_update_firmware_test.c"),
                           str(root / "loader/serial_update.c"), str(root / "loader/update_codec.c"),
                           "-o", str(firmware)], check=True)
    rng = random.Random(7)
    count = 0
    limits = subprocess.run([str(codec), "limits"], capture_output=True, text=True, check=True)
    check(tuple(map(int, limits.stdout.split())) ==
          (up.BUILD_LIMIT, up.PATCH_LIMIT, (up.BUILD_LIMIT + up.BLOCK - 1) // up.BLOCK),
          "host/firmware limits differ or maximum block count overflows")
    up.validate_build_sizes(64, up.BUILD_LIMIT - 80)
    for kernel_size, rootfs_size in ((64, up.BUILD_LIMIT - 79), (up.BUILD_LIMIT, 1), (63, 1), (64, 0)):
        try:
            up.validate_build_sizes(kernel_size, rootfs_size)
        except ValueError:
            pass
        else:
            raise AssertionError("invalid build length accepted")
    count += 1
    with tempfile.TemporaryDirectory(prefix="jcos-update-") as temp:
        work = Path(temp)
        base_path, patch_path, output = (work / name for name in ("base.bin", "patch.jup", "output.bin"))

        def apply(base, target):
            nonlocal count
            patch = up.make_patch(base, target)
            up.parse_patch(patch)
            base_path.write_bytes(base)
            patch_path.write_bytes(patch)
            subprocess.run([str(codec), str(base_path), str(patch_path), str(output)], check=True)
            check(output.read_bytes() == target, "C reconstruction differs from target")
            count += 1
            return patch

        for size in (0, 1, 3, 55, 56, 63, 64, 65, 1000000):
            data = rng.randbytes(size)
            base_path.write_bytes(data)
            result = subprocess.run([str(codec), str(base_path), "hash"], capture_output=True, text=True, check=True)
            check(result.stdout.strip() == f"{up.crc(data):08x} {hashlib.sha256(data).hexdigest()}", "hash mismatch")
            count += 1
        for size in (16, 63, 64, 65, 65535, 65536, 65537, 140000):
            base = rng.randbytes(size)
            for target in (base, b"\0" * size, rng.randbytes(size), b"inserted" + base[5:] + b"tail"):
                apply(base, target)
        data = bytearray(rng.randbytes(180000))
        base = bytes(data)
        for i in range(0, len(data), 8):
            data[i] = (data[i] + 1) & 255
        patch = apply(base, bytes(data))
        check(len(patch) < len(data) // 8, "additive delta did not compress relocated words")

        # Malformed lengths, opcodes, COPY bounds and LZ4 back references must
        # be rejected by the actual decoder, independently of package SHA-256.
        raw_cases = [b"", struct.pack("<II", 1, 0) + b"x",
                     struct.pack("<II", 1, up.BLOCK * 3) + b"x",
                     struct.pack("<II", 3, 20) + b"\0\0\0",
                     struct.pack("<II", 1, 1) + b"\xff",
                     struct.pack("<II", 9, 9) + struct.pack("<BII", 0, 0xFFFFFFFF, 16),
                     struct.pack("<II", 9, 9) + struct.pack("<BII", 0, 0, 0)]
        for raw in raw_cases:
            patch_path.write_bytes(up.HEADER.pack(b"JCOSUPD1", 16, 16, 1, len(raw), b"\0" * 32,
                                                  b"\0" * 32, b"\0" * 32) + raw)
            result = subprocess.run([str(codec), str(base_path), str(patch_path), str(output)])
            check(result.returncode == 1, "malformed patch accepted")
            count += 1

        old_kernel = b"\x7fELF\2\1" + rng.randbytes(506)
        old_root = rng.randbytes(170000)
        new_kernel = old_kernel + b"new code"
        new_root = old_root[:1000] + b"changed rootfs" + old_root[1000:-500]
        old = up.bundle(old_kernel, old_root)
        new = up.bundle(new_kernel, new_root)
        patch = apply(old, new)
        incoming, outgoing = work / "incoming.bin", work / "outgoing.bin"
        disk = work / "disk"

        def provision():
            if disk.exists():
                shutil.rmtree(disk)
            disk.mkdir()
            (disk / "KERNEL.ELF").write_bytes(old_kernel)
            (disk / "ROOTFS.TAR").write_bytes(old_root)
            (disk / "SLOT-A.DAT").write_bytes(up.slot_record(old_kernel, old_root))

        def run(stream=b"", failure="none", expected=0):
            nonlocal count
            incoming.write_bytes(stream)
            result = subprocess.run([str(firmware), str(disk), str(incoming), str(outgoing), failure],
                                    capture_output=True, text=True)
            check(result.returncode == expected, result.stdout + result.stderr)
            count += 1
            return result.stdout, packets(outgoing.read_bytes())

        def stream(package=patch, noisy=False):
            hello = up.frame(0, up.HELLO)
            result = bytearray(b"garbage" + hello[:-1] + bytes([hello[-1] ^ 1]) if noisy else b"")
            result.extend(hello)
            result.extend(hello)  # lost HELLO ACK
            start = up.frame(1, up.START, package[:up.HEADER.size])
            result.extend(start)
            result.extend(start)  # lost START ACK
            sequence = 2
            for offset in range(up.HEADER.size, len(package), up.PACKET):
                packet = up.frame(sequence, up.DATA, package[offset:offset + up.PACKET])
                if noisy and sequence == 2:
                    result.extend(packet[:-1] + bytes([packet[-1] ^ 1]))
                    result.extend(up.frame(sequence + 5, up.DATA, b"out of order"))
                result.extend(packet)
                result.extend(packet)  # lost DATA ACK
                sequence += 1
            result.extend(up.frame(sequence, up.FINISH))
            result.extend(up.frame(sequence, up.FINISH))  # lost commit ACK: never reinstall
            result.extend(up.frame(sequence + 1, up.BOOT))
            return bytes(result)

        provision()
        text, replies = run(stream(noisy=True))
        check("kernel=\\KERN-B.ELF" in text, "new slot was not selected")
        check(sum(kind == up.NAK for _, kind, _ in replies) == 2, "CRC/order NAK missing")
        check(not any(kind == up.ERROR for _, kind, _ in replies), "good update failed")
        check((disk / "KERN-B.ELF").read_bytes() == new_kernel, "persisted kernel differs")
        check((disk / "ROOT-B.TAR").read_bytes() == new_root, "persisted rootfs differs")
        check(struct.unpack_from("<Q", (disk / "SLOT-B.DAT").read_bytes(), 8)[0] == 2,
              "duplicate FINISH installed the update twice")
        writes = int(re.search(r"writes=(\d+)", text)[1])
        text, _ = run()
        check("kernel=\\KERN-B.ELF" in text, "new slot did not survive reboot")

        # Rollback promotes the verified previous generation without modifying
        # either artifact, and duplicate control packets remain idempotent.
        text, replies = run(up.frame(0, up.HELLO) + up.frame(1, up.ROLLBACK) +
                            up.frame(1, up.ROLLBACK) + up.frame(2, up.BOOT))
        check("kernel=\\KERNEL.ELF" in text and not any(k == up.ERROR for _, k, _ in replies), "rollback failed")
        text, _ = run()
        check("kernel=\\KERNEL.ELF" in text, "rollback did not persist")

        # Second update really writes A, including shrinking previously larger
        # files, then selects a coherent kernel/archive pair.
        second = up.make_patch(old, new)
        text, _ = run(stream(second))
        check("kernel=\\KERN-B.ELF" in text, "update after rollback failed")
        third_kernel = old_kernel[:256]
        third_root = old_root[:100000]
        third = up.make_patch(new, up.bundle(third_kernel, third_root))
        text, _ = run(stream(third))
        check("kernel=\\KERNEL.ELF" in text, "second slot rotation failed")
        check((disk / "KERNEL.ELF").read_bytes() == third_kernel and
              (disk / "ROOTFS.TAR").read_bytes() == third_root, "shrinking left stale file tails")

        for mode, limit in (("fail", writes), ("crash", writes), ("flush", 4)):
            for point in range(1, limit + 1):
                provision()
                run(stream(), f"{mode}:{point}", 77 if mode == "crash" else 0)
                text, _ = run()
                if "kernel=\\KERN-B.ELF" in text:
                    check((disk / "KERN-B.ELF").read_bytes() == new_kernel and
                          (disk / "ROOT-B.TAR").read_bytes() == new_root, "partial slot became bootable")
                else:
                    check("kernel=\\KERNEL.ELF" in text, "old slot lost after interrupted write")
                check((disk / "KERNEL.ELF").read_bytes() == old_kernel and
                      (disk / "ROOTFS.TAR").read_bytes() == old_root, "active slot was modified")

        provision()
        run(stream())
        damaged = bytearray((disk / "ROOT-B.TAR").read_bytes())
        damaged[500] ^= 1
        (disk / "ROOT-B.TAR").write_bytes(damaged)
        text, _ = run()
        check("kernel=\\KERNEL.ELF" in text, "corrupt newest slot did not fall back")

        for field in (24, 56, 88):  # wrong base, reconstructed hash, packed hash
            provision()
            damaged = bytearray(patch)
            damaged[field] ^= 1
            text, replies = run(stream(bytes(damaged)))
            check("kernel=\\KERNEL.ELF" in text and any(k == up.ERROR for _, k, _ in replies),
                  "hash mismatch was not refused")
            check(not (disk / "SLOT-B.DAT").exists(), "hash mismatch wrote inactive slot")

        provision()
        partial = up.frame(0, up.HELLO) + up.frame(1, up.START, patch[:up.HEADER.size]) + \
                  up.frame(2, up.DATA, patch[up.HEADER.size:up.HEADER.size + 10]) + up.frame(3, up.FINISH)
        text, replies = run(partial)
        check("kernel=\\KERNEL.ELF" in text and replies[-1][1] == up.ERROR, "truncated update accepted")
        provision()
        (disk / "SLOT-A.DAT").unlink()
        text, _ = run(stream())
        check("kernel=\\KERN-B.ELF" in text and (disk / "SLOT-A.DAT").exists(), "legacy migration failed")

        # The host resends exactly the same sequence/content after a lost ACK,
        # ignores stale replies and reports remote refusals.
        class RetryLink:
            def __init__(self):
                self.sent = []
                self.calls = 0

            def write(self, value):
                self.sent.append(value)

            def receive(self, timeout):
                self.calls += 1
                if self.calls == 1:
                    raise TimeoutError()
                if self.calls == 2:
                    return 5, up.ACK, b"stale"
                return 6, up.ACK, b"ok"

        retry = RetryLink()
        check(up.exchange(retry, 6, up.DATA, b"payload", timeout=0.01) == b"ok", "host retry failed")
        check(len(retry.sent) == 2 and retry.sent[0] == retry.sent[1], "host retry changed packet")
        count += 1

        # Cross the former 64 MiB limit through the actual decoder AND complete
        # firmware commit, then verify reboot/rollback and image provisioning.
        # Repetitive archive bytes keep the serial fixture small.
        old_root = b"\0" * (63 * 1024 * 1024)
        old = up.bundle(old_kernel, old_root)
        large_root = old_root + b"growth" * (1024 * 1024)
        large = up.bundle(new_kernel, large_root)
        check(len(old) < 64 * 1024 * 1024 < len(large), "large fixture did not cross old cap")
        large_patch = apply(old, large)
        check(len(large_patch) < 64 * 1024, "large build transferred too much unchanged data")
        provision()
        text, replies = run(stream(large_patch))
        check("kernel=\\KERN-B.ELF" in text and not any(k == up.ERROR for _, k, _ in replies),
              "firmware refused build above former size cap")
        check((disk / "ROOT-B.TAR").read_bytes() == large_root, "large persisted archive differs")
        text, _ = run()
        check("kernel=\\KERN-B.ELF" in text, "large update did not survive reboot")
        # A base above 64 MiB exercises the bounded, sparser host match index.
        apply(large, up.bundle(new_kernel, large_root + b"moredata"))
        text, _ = run(up.frame(0, up.HELLO) + up.frame(1, up.ROLLBACK) + up.frame(2, up.BOOT))
        check("kernel=\\KERNEL.ELF" in text, "rollback from large update failed")

        efi_path = work / "BOOTX64.EFI"
        efi_path.write_bytes(b"MZ" + b"\0" * 62)
        (disk / "KERNEL.ELF").write_bytes(new_kernel)
        (disk / "ROOTFS.TAR").write_bytes(large_root)
        image_path = work / "large.img"
        image_tool.build(efi_path, disk / "KERNEL.ELF", disk / "ROOTFS.TAR", image_path)
        check(image_path.stat().st_size == 192 * 1024 * 1024, "image did not grow to fit both slots")
        raw = image_path.read_bytes()
        primary = image_check.parse_gpt_header(raw, 1)
        backup = image_check.parse_gpt_header(raw, len(raw) // 512 - 1)
        entries = image_check.read_gpt_entries(raw, primary)
        check(entries == image_check.read_gpt_entries(raw, backup), "grown image GPT copies differ")
        first, last = struct.unpack_from("<QQ", entries, 32)
        fat = image_check.Fat32(raw, first, last - first + 1)
        files = fat.directory(fat.root_cluster)
        archive = files[b"ROOTFS  TAR"]
        check(fat.data(archive.first_cluster, archive.size) == large_root, "grown image archive differs")
        metadata = files[b"SLOT-A  DAT"]
        check(fat.data(metadata.first_cluster, metadata.size) == up.slot_record(new_kernel, large_root),
              "grown image slot metadata differs")
        count += 1
        try:
            image_tool.choose_image_size(64, len(new_kernel), len(large_root), 128)
        except ValueError:
            pass
        else:
            raise AssertionError("undersized explicit volume accepted")
        check(image_tool.choose_image_size(64, 512, 1024, 28 * 1024) == 28 * 1024,
              "large USB volume capacity refused")
        for root_size in (1024 * 1024 * 1024, up.BUILD_LIMIT - 16 - 512):
            capacity = image_tool.choose_image_size(64, 512, root_size)
            check(capacity * 1024 * 1024 > 2 * root_size, "large format-limit build cannot fit both slots")
        count += 1
    print(f"Serial delta update: PASS ({count} codec, hash, transport and firmware scenarios)")


if __name__ == "__main__":
    main()
