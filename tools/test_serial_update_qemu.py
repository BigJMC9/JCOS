#!/usr/bin/env python3
"""Transfer a real build delta through QEMU's COM1, reboot, and roll back."""
from __future__ import annotations

import argparse
import os
import shutil
import socket
import subprocess
import sys
import time
from pathlib import Path
from types import SimpleNamespace

import make_usb_image
import com_update_source
import serial_update as up


def check(value, message):
    if not value:
        raise AssertionError(message)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--base", type=Path, required=True, help="bootable .img or compiled build directory")
    parser.add_argument("--new", type=Path, default=Path("build"), help="new .img, .jbase or build directory")
    parser.add_argument("--efi", type=Path, default=Path("build/BOOTX64.EFI"))
    parser.add_argument("--qemu", default="qemu-system-x86_64")
    parser.add_argument("--ovmf-code", type=Path, required=True)
    parser.add_argument("--ovmf-vars", type=Path, required=True)
    parser.add_argument("--build-dir", type=Path, default=Path("build/serial-update-qemu/run"))
    args = parser.parse_args()
    work = args.build_dir.resolve()
    work.mkdir(parents=True, exist_ok=True)
    image = work / "update.img"
    base = com_update_source.read_source(args.base).data
    target = com_update_source.read_source(args.new).data
    patch_path = work / "update.bin"
    print("Creating delta through the host image/build CLI...", flush=True)
    subprocess.run([sys.executable, str(Path(__file__).with_name("serial_update.py")), "make",
                    "--base", str(args.base), "--new", str(args.new), "--output", str(patch_path)], check=True)
    patch = patch_path.read_bytes()
    print(f"QEMU fixture: {len(patch):,} patch bytes for {len(target):,} target bytes", flush=True)
    if args.base.is_dir():
        make_usb_image.build(args.efi, args.base / "KERNEL.ELF", args.base / "ROOTFS.TAR", image)
    else:
        if args.base.resolve() == image:
            raise ValueError("test output must differ from the base image")
        # A snapshot cannot boot; read_image also rejects it before copying.
        com_update_source.read_image(args.base)
        shutil.copyfile(args.base, image)
    finish_sequence = 2 + (len(patch) - up.HEADER.size + up.PACKET - 1) // up.PACKET

    class QemuLink(up.Link):
        def __init__(self, endpoint):
            super().__init__(endpoint)
            self.transcript = bytearray()
            original_read = self.read

            def read(count):
                value = original_read(count)
                self.transcript.extend(value)
                return value
            self.read = read

    class FaultLink(QemuLink):
        def __init__(self, endpoint):
            super().__init__(endpoint)
            self.drop = {2, finish_sequence}
            self.corrupted = False
            self.truncated = False
            original = self.write

            def write(packet):
                if up.FRAME.unpack_from(packet)[2] == up.DATA and not self.corrupted:
                    self.corrupted = True
                    packet = packet[:-1] + bytes([packet[-1] ^ 1])
                elif up.FRAME.unpack_from(packet)[1:3] == (3, up.DATA) and not self.truncated:
                    self.truncated = True
                    packet = packet[:30] + packet[31:]
                original(packet)
            self.write = write

        def receive(self, timeout):
            result = super().receive(timeout)
            if result[0] <= 3:
                print(f"QEMU transport: seq={result[0]} reply={result[1]} bytes={len(result[2])}", flush=True)
            if result[1] == up.ACK and result[0] in self.drop:
                self.drop.remove(result[0])
                raise TimeoutError("injected lost ACK")
            return result

    def boot(name, action, expected_hash, package=None, faults=False):
        variables = work / f"{name}-vars.fd"
        shutil.copyfile(args.ovmf_vars, variables)
        with socket.socket() as reservation:
            reservation.bind(("127.0.0.1", 0))
            port = reservation.getsockname()[1]
        stderr = (work / f"{name}-qemu.log").open("wb")
        command = [args.qemu, "-machine", "q35", "-m", "256M", "-display", "none", "-monitor", "none",
                   "-drive", f"if=pflash,format=raw,readonly=on,file={args.ovmf_code.resolve()}",
                   "-drive", f"if=pflash,format=raw,file={variables}", "-drive", f"format=raw,file={image}",
                   "-chardev", f"socket,id=update,host=127.0.0.1,port={port},server=on,wait=on",
                   "-serial", "chardev:update", "-no-reboot"]
        process = subprocess.Popen(command, stdout=stderr, stderr=stderr,
                                   creationflags=subprocess.CREATE_NO_WINDOW if os.name == "nt" else 0)
        link = None
        try:
            deadline = time.monotonic() + 15
            while time.monotonic() < deadline:
                try:
                    endpoint = SimpleNamespace(tcp=f"127.0.0.1:{port}")
                    link = FaultLink(endpoint) if faults else QemuLink(endpoint)
                    break
                except OSError:
                    if process.poll() is not None:
                        raise RuntimeError(f"QEMU exited; see {stderr.name}")
                    time.sleep(0.05)
            check(link is not None, "QEMU serial socket did not start")
            up.transfer(link, package, action, wait=90)
            transcript = bytearray(link.buffer)
            link.buffer.clear()
            deadline = time.monotonic() + 90
            while time.monotonic() < deadline and b"BOOT COMPLETE: clearing terminal" not in transcript:
                try:
                    transcript.extend(link.read(4096))
                except (TimeoutError, socket.timeout):
                    continue
            (work / f"{name}-serial.log").write_bytes(transcript)
            check(b"BOOT COMPLETE: clearing terminal" in transcript, f"OS did not boot; see {name}-serial.log")
            if faults:
                check(link.corrupted and link.truncated and not link.drop, "injected packet faults were not exercised")
        finally:
            if link:
                (work / f"{name}-wire.log").write_bytes(link.transcript)
                link.close()
            process.terminate()
            try:
                process.wait(timeout=5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
            stderr.close()
        # Inspect the actual persisted FAT files after QEMU releases its drive.
        selected = com_update_source.read_image(image)
        check(up.sha(selected.data) == expected_hash, "wrong verified generation persisted")
        print(f"QEMU {name}: PASS (OS boot and persisted slot hash)", flush=True)

    boot("update", "send", up.sha(target), patch, faults=True)
    boot("reboot", "status", up.sha(target))
    boot("rollback", "rollback", up.sha(base))
    print(f"QEMU serial update: PASS; artifacts: {work}")


if __name__ == "__main__":
    main()
