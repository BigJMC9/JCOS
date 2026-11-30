#!/usr/bin/env python3
"""Check whole-image COM patches, compact bases and verified active-slot selection."""
from __future__ import annotations

import mmap
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

import com_update_source as source
import make_usb_image as image_tool
import serial_update as wire
import validate_image as disk


def check(value, message):
    if not value:
        raise AssertionError(message)


def fake_efi(timestamp=1):
    # A structural PE fixture, never executed as firmware code.
    data = bytearray(512)
    data[:2] = b"MZ"
    struct.pack_into("<I", data, 0x3C, 0x80)
    data[0x80:0x84] = b"PE\0\0"
    struct.pack_into("<H", data, 0x84, 0x8664)
    struct.pack_into("<I", data, 0x88, timestamp)
    struct.pack_into("<H", data, 0x94, 240)
    struct.pack_into("<H", data, 0x98, 0x20B)
    struct.pack_into("<H", data, 0x98 + 68, 10)
    struct.pack_into("<I", data, 0x98 + 108, 16)
    struct.pack_into("<II", data, 0x98 + 112 + 5 * 8, 0x1000, 12)
    return bytes(data)


def add_slot_b(path, kernel, rootfs):
    with path.open("r+b") as file, mmap.mmap(file.fileno(), 0) as image:
        header = disk.parse_gpt_header(image, 1)
        entries = disk.read_gpt_entries(image, header)
        first, last = struct.unpack_from("<QQ", entries, 32)
        fat = disk.Fat32(image, first, last - first + 1)
        root = fat.directory(fat.root_cluster)
        directory_offset = fat.data_lba * 512
        next_cluster = max(fat.chain(root[b"SLOT-A  DAT"].first_cluster)) + 1
        root_b_cluster = 0
        payloads = ((b"KERN-B  ELF", kernel), (b"ROOT-B  TAR", rootfs),
                    (b"SLOT-B  DAT", wire.slot_record(kernel, rootfs, 2)))
        for entry_index, (name, payload) in enumerate(payloads, 4):
            count = (len(payload) + 511) // 512
            start = next_cluster
            if name == b"ROOT-B  TAR":
                root_b_cluster = start
            next_cluster += count
            for cluster in range(start, next_cluster):
                value = cluster + 1 if cluster + 1 < next_cluster else 0x0FFFFFFF
                for copy in range(fat.fat_count):
                    pos = (fat.fat_lba + copy * fat.fat_sectors) * 512 + cluster * 4
                    struct.pack_into("<I", image, pos, value)
                offset = (cluster - start) * 512
                image_tool.write_cluster(image, cluster, payload[offset:offset + 512], fat.data_lba)
            pos = directory_offset + entry_index * 32
            image[pos:pos + 32] = image_tool.short_entry(name, 0x20, start, len(payload))
        return (fat.data_lba + root_b_cluster - 2) * 512


def main():
    count = 0
    script = Path(__file__).resolve().parent / "serial_update.py"
    with tempfile.TemporaryDirectory(prefix="jcos-com-images-") as temp:
        work = Path(temp)
        binaries = work / "binaries"
        binaries.mkdir()
        kernel = b"\x7fELF\2\1" + b"K" * 506
        rootfs = b"installed archive contents\n" * 2000
        new_root = rootfs[:100] + b"changed bytes" + rootfs[100:] + b"growth"
        efi_path = binaries / "BOOTX64.EFI"
        efi_path.write_bytes(fake_efi(1))
        (binaries / "KERNEL.ELF").write_bytes(kernel)
        (binaries / "ROOTFS.TAR").write_bytes(rootfs)
        old, new = work / "old.img", work / "new.img"
        image_tool.build(efi_path, binaries / "KERNEL.ELF", binaries / "ROOTFS.TAR", old, 192)
        efi_path.write_bytes(fake_efi(2))
        (binaries / "ROOTFS.TAR").write_bytes(new_root)
        image_tool.build(efi_path, binaries / "KERNEL.ELF", binaries / "ROOTFS.TAR", new)
        base, target = source.read_source(old), source.read_source(new)
        check(base.data == wire.bundle(kernel, rootfs) and target.data == wire.bundle(kernel, new_root),
              "image inputs differ from canonical payloads")
        check(base.loader_hash == target.loader_hash, "PE timestamp falsely treated as loader change")
        check(source.read_source(binaries).data == target.data, "directory compatibility failed")
        patch = source.patch_sources(base, target)
        check(len(patch) < 4096, "image padding or GPT UUIDs leaked into the patch")
        count += 4

        snapshot = work / "installed.jbase"
        before = set(work.iterdir())
        result = subprocess.run([sys.executable, str(script), "snapshot", "--image", str(old),
                                 "--output", str(snapshot)], capture_output=True, text=True)
        check(result.returncode == 0, result.stdout + result.stderr)
        check(set(work.iterdir()) - before == {snapshot}, "snapshot left extracted files on disk")
        check(snapshot.stat().st_size < len(base.data) // 8, "snapshot retained padding or failed to compress")
        check(source.read_source(snapshot).data == base.data, "snapshot round trip failed")
        for installed in (old, snapshot):
            output = work / "update.bin"
            result = subprocess.run([sys.executable, str(script), "make", "--base", str(installed),
                                     "--new", str(new), "--output", str(output)], capture_output=True, text=True)
            check(result.returncode == 0 and output.read_bytes() == patch, result.stdout + result.stderr)
            wire.parse_patch(output.read_bytes())
            count += 1
        check(not any(path.name.startswith(".update.bin.") for path in work.iterdir()), "atomic output leaked a temp file")
        count += 4

        # Patch-only builds can advance their baseline without creating an image.
        build_snapshot = work / "compiled.jbase"
        result = subprocess.run([sys.executable, str(script), "snapshot", "--build", str(binaries),
                                 "--output", str(build_snapshot)], capture_output=True, text=True)
        check(result.returncode == 0, result.stdout + result.stderr)
        check(source.read_source(build_snapshot) == source.Source(target.data, target.loader_hash,
                                                                 "compressed COM base snapshot"),
              "compiled build snapshot differs from image payload")
        count += 1

        encoded = snapshot.read_bytes()
        corrupt = work / "bad.jbase"
        variants = (encoded[:-1], encoded + b"junk", encoded[:12] + b"\0" * 32 + encoded[44:],
                    encoded[:8] + struct.pack("<I", 81) + encoded[12:])
        for content in variants:
            corrupt.write_bytes(content)
            try:
                source.read_source(corrupt)
            except ValueError:
                pass
            else:
                raise AssertionError("corrupt/truncated/over-expanding snapshot accepted")
            count += 1

        # A failed atomic replacement must preserve the previous baseline.
        try:
            with source.atomic_output(snapshot) as file:
                file.write(b"partial baseline")
                raise OSError("injected host write failure")
        except OSError:
            pass
        check(snapshot.read_bytes() == encoded, "failed replacement destroyed installed baseline")
        count += 1

        changed = bytearray(fake_efi(3))
        changed[-1] ^= 1
        different = source.Source(target.data, source.loader_hash(bytes(changed)), "changed bootstrap")
        try:
            source.patch_sources(base, different)
        except ValueError as exc:
            check("Reflash" in str(exc), "missing bootstrap mismatch explanation")
        else:
            raise AssertionError("bootstrap change was silently omitted")
        for arguments in (("snapshot", "--image", str(old), "--output", str(old)),
                          ("make", "--base", str(old), "--new", str(new), "--output", str(old))):
            result = subprocess.run([sys.executable, str(script), *arguments], capture_output=True, text=True)
            check(result.returncode == 1 and "must differ" in result.stderr, "input image overwrite was permitted")
            count += 1
        count += 1

        root_b_offset = add_slot_b(old, kernel, new_root)
        selected = source.read_image(old)
        check(selected.data == target.data and "slot B" in selected.description, "newest image slot not selected")
        with old.open("r+b") as file:
            file.seek(root_b_offset)
            byte = file.read(1)
            file.seek(root_b_offset)
            file.write(bytes([byte[0] ^ 1]))
        check(source.read_image(old).data == base.data, "corrupt newest slot did not fall back")
        with old.open("r+b") as file:
            file.seek(512 + 16)
            file.write(b"BAD!")
        try:
            source.read_image(old)
        except ValueError:
            pass
        else:
            raise AssertionError("bad GPT checksum accepted")
        count += 3
    print(f"COM image inputs: PASS ({count} image, snapshot, CLI and corruption scenarios)")


if __name__ == "__main__":
    main()
