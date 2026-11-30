"""Read developer COM-update bases from whole JCOS images without extraction."""
from __future__ import annotations

import contextlib
import mmap
import os
import struct
import tempfile
import zlib
from dataclasses import dataclass
from pathlib import Path

import serial_update as wire
import validate_image as disk

BASE_HEADER = struct.Struct("<8sI32s32s")
BASE_MAGIC = b"JCOSBAS1"
SLOTS = ((b"SLOT-A  DAT", b"KERNEL  ELF", b"ROOTFS  TAR"),
         (b"SLOT-B  DAT", b"KERN-B  ELF", b"ROOT-B  TAR"))


@dataclass(frozen=True)
class Source:
    data: bytes
    loader_hash: bytes | None
    description: str


def loader_hash(efi: bytes) -> bytes:
    """Ignore PE build timestamps/checksum, while covering all executable bytes."""
    try:
        disk.validate_pe(efi)
    except (disk.ValidationError, struct.error) as exc:
        raise ValueError(f"invalid EFI loader: {exc}") from exc
    normalized = bytearray(efi)
    pe = struct.unpack_from("<I", efi, 0x3C)[0]
    normalized[pe + 8:pe + 12] = b"\0" * 4
    normalized[pe + 24 + 64:pe + 24 + 68] = b"\0" * 4
    return wire.sha(normalized)


def _file(fat, directory, name, maximum=wire.BUILD_LIMIT) -> bytes:
    entry = directory.get(name)
    if entry is None or entry.attributes & 0x10 or not 0 < entry.size <= maximum:
        raise ValueError(f"missing or invalid image file {name.decode('ascii').strip()}")
    return fat.data(entry.first_cluster, entry.size)


def _partition_source(image, first, last) -> Source:
    fat = disk.Fat32(image, first, last - first + 1)
    root = fat.directory(fat.root_cluster)
    efi_dir = root.get(b"EFI        ")
    if efi_dir is None or not efi_dir.attributes & 0x10:
        raise ValueError("missing image EFI directory")
    efi = fat.directory(efi_dir.first_cluster)
    boot_dir = efi.get(b"BOOT       ")
    if boot_dir is None or not boot_dir.attributes & 0x10:
        raise ValueError("missing image EFI/BOOT directory")
    boot = fat.directory(boot_dir.first_cluster)
    fingerprint = loader_hash(_file(fat, boot, b"BOOTX64 EFI"))
    candidates = []
    present = False
    for slot, (metadata, kernel_name, root_name) in enumerate(SLOTS):
        if metadata not in root:
            continue
        present = True
        try:
            record = _file(fat, root, metadata, 96)
            if len(record) != 96 or record[:8] != b"JCOSSLO1" or record[88:92] != b"\0" * 4 \
                    or wire.crc(record[:92]) != struct.unpack_from("<I", record, 92)[0]:
                continue
            generation, kernel_size, root_size = struct.unpack_from("<QII", record, 8)
            wire.validate_build_sizes(kernel_size, root_size)
            if generation:
                candidates.append((generation, -slot, kernel_name, root_name, record))
        except (ValueError, disk.ValidationError):
            continue
    for generation, negative_slot, kernel_name, root_name, record in sorted(candidates, reverse=True):
        try:
            kernel_size, root_size = struct.unpack_from("<II", record, 16)
            if root[kernel_name].size != kernel_size or root[root_name].size != root_size:
                continue
            kernel = _file(fat, root, kernel_name)
            rootfs = _file(fat, root, root_name)
            if wire.sha(kernel) != record[24:56] or wire.sha(rootfs) != record[56:88]:
                continue
            return Source(wire.bundle(kernel, rootfs), fingerprint,
                          f"image slot {'AB'[-negative_slot]}, generation {generation}")
        except (KeyError, ValueError, disk.ValidationError):
            continue
    if not present:
        # Match the firmware's compatibility path only when BOTH records are absent.
        kernel = _file(fat, root, b"KERNEL  ELF")
        rootfs = _file(fat, root, b"ROOTFS  TAR")
        return Source(wire.bundle(kernel, rootfs), fingerprint, "legacy image build")
    raise ValueError("image has no verified boot slot")


def read_image(path: Path) -> Source:
    try:
        with path.open("rb") as file:
            if os.fstat(file.fileno()).st_size < 34 * 512:
                raise ValueError("input is not a complete GPT image or a COM base snapshot")
            with mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as image:
                primary = disk.parse_gpt_header(image, 1)
                if not 1 <= primary.entry_count <= 4096 or not 128 <= primary.entry_size <= 4096:
                    raise ValueError("unsupported GPT entry table dimensions")
                entries = disk.read_gpt_entries(image, primary)
                backup = disk.parse_gpt_header(image, primary.backup_lba)
                if primary.current_lba != 1 or backup.current_lba != primary.backup_lba \
                        or backup.backup_lba != 1 or primary.disk_guid != backup.disk_guid \
                        or primary.entry_count != backup.entry_count or primary.entry_size != backup.entry_size \
                        or entries != disk.read_gpt_entries(image, backup):
                    raise ValueError("image GPT copies disagree")
                sources, errors = [], []
                for offset in range(0, len(entries), primary.entry_size):
                    entry = entries[offset:offset + primary.entry_size]
                    if entry[:16] != disk.ESP_GUID.bytes_le:
                        continue
                    first, last = struct.unpack_from("<QQ", entry, 32)
                    if first > last or last >= len(image) // 512:
                        raise ValueError("image ESP lies outside the image")
                    try:
                        sources.append(_partition_source(image, first, last))
                    except (ValueError, disk.ValidationError) as exc:
                        errors.append(str(exc))
                if len(sources) != 1:
                    detail = "; ".join(errors) if errors else "no JCOS ESP found"
                    raise ValueError("ambiguous image: multiple JCOS ESPs" if len(sources) > 1 else detail)
                return sources[0]
    except disk.ValidationError as exc:
        raise ValueError(f"invalid JCOS image: {exc}") from exc


def read_snapshot(path: Path) -> Source:
    try:
        with path.open("rb") as file:
            if os.fstat(file.fileno()).st_size <= BASE_HEADER.size:
                raise ValueError("truncated COM base snapshot")
            with mmap.mmap(file.fileno(), 0, access=mmap.ACCESS_READ) as image:
                magic, size, expected, fingerprint = BASE_HEADER.unpack_from(image)
                if magic != BASE_MAGIC or not 81 <= size <= wire.BUILD_LIMIT:
                    raise ValueError("invalid COM base snapshot header")
                decoder = zlib.decompressobj()
                with memoryview(image) as view:
                    data = decoder.decompress(view[BASE_HEADER.size:], size + 1)
                if len(data) != size or not decoder.eof or decoder.unused_data or decoder.unconsumed_tail \
                        or wire.sha(data) != expected or data[:8] != b"JCOSBLD1":
                    raise ValueError("corrupt COM base snapshot")
                kernel_size, root_size = struct.unpack_from("<II", data, 8)
                wire.validate_build_sizes(kernel_size, root_size)
                if 16 + kernel_size + root_size != size or data[16:22] != b"\x7fELF\2\1":
                    raise ValueError("invalid COM base snapshot build")
                return Source(data, fingerprint, "compressed COM base snapshot")
    except zlib.error as exc:
        raise ValueError(f"corrupt COM base snapshot: {exc}") from exc


def read_source(path: Path) -> Source:
    if path.is_dir():
        efi = path / "BOOTX64.EFI"
        fingerprint = loader_hash(efi.read_bytes()) if efi.exists() else None
        return Source(wire.read_build(path), fingerprint, "build directory")
    with path.open("rb") as file:
        magic = file.read(8)
    return read_snapshot(path) if magic == BASE_MAGIC else read_image(path)


def patch_sources(base: Source, target: Source) -> bytes:
    if base.loader_hash is not None and target.loader_hash is not None and base.loader_hash != target.loader_hash:
        raise ValueError("BOOTX64.EFI changed; COM updates cannot replace the loader. Reflash a compatible image.")
    return wire.make_patch(base.data, target.data)


@contextlib.contextmanager
def atomic_output(path: Path):
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = None
    try:
        with tempfile.NamedTemporaryFile(prefix=f".{path.name}.", dir=path.parent, delete=False) as file:
            temporary = Path(file.name)
            yield file
            file.flush()
            os.fsync(file.fileno())
        os.replace(temporary, path)
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)


def save_snapshot(source: Source, path: Path) -> None:
    if source.loader_hash is None:
        raise ValueError("a COM base snapshot requires a known EFI loader fingerprint")
    with atomic_output(path) as file:
        file.write(BASE_HEADER.pack(BASE_MAGIC, len(source.data), wire.sha(source.data), source.loader_hash))
        compressor = zlib.compressobj(level=6)
        with memoryview(source.data) as data:
            for offset in range(0, len(data), 1024 * 1024):
                file.write(compressor.compress(data[offset:offset + 1024 * 1024]))
        file.write(compressor.flush())
