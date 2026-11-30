# Developer updates over COM1

JCOS can install a new `KERNEL.ELF` and `ROOTFS.TAR` through the UEFI loader's
COM1 receiver. Only a compressed binary patch crosses the cable. The host keeps
the exact installed build as the patch base; partition tables, free space and
disk-image padding are excluded from the build identity and transfer.

This is a **developer bring-up and debugging tool**, intended for repeatedly
testing builds without reflashing the USB. It is not the planned general OS
updater. A future general updater can use different transports and installation
policy while retaining COM updates as a useful recovery/debug path.

The receiver uses the motherboard's legacy 16550-compatible COM1 at I/O `0x3f8`,
**115200 baud, 8N1, no flow control**. The kernel console and Windows capture
tool now use that speed too. It does not depend on firmware exposing Serial I/O
or guess which firmware Serial I/O handle represents COM1. Disk access uses
UEFI file Read/Write, Flush and Close while Boot Services are available.
The receive loop temporarily raises UEFI's task priority to `TPL_NOTIFY` so
firmware terminal polling cannot consume packet bytes. It restores the previous
priority before filesystem operations and allocations.

## Provision and retain the base

Build and initially flash an image containing this loader using the normal
[build instructions](../README.md). Older loaders cannot receive an update.
New images automatically grow to fit two copies of the initial kernel and
archive, with a **128 MiB minimum**. That is local storage capacity, not a serial
transfer size. `--size-mib` can provision extra room for future growth, up to a
32 GiB image:

```sh
python tools/make_usb_image.py build/BOOTX64.EFI build/KERNEL.ELF build/ROOTFS.TAR build/JA-os.img --size-mib 1024
```

The builder and validator map the image file instead of allocating a USB-sized
RAM buffer. Choose a capacity that fits the actual USB. Flashing a small image
onto a larger USB does not extend its partition to the device's full capacity.
COM1 updates grow the slot files inside the existing FAT partition; they do not
resize that partition. A larger provisioned image or a separately expanded FAT
volume supplies more free space.

The firmware boots the USB's fixed `EFI/BOOT/BOOTX64.EFI` bootstrap. That loader
selects the newest **verified generation**, independent of its filename or
timestamp. Slots are ordinary files that can grow and shrink; they are not two
fixed-size partitions. A 28 GB USB supplies more room only if the FAT partition
has actually been provisioned or expanded to use it.

Both firmware and host support combined kernel/archive bundles, including the
16-byte header, up to **4 GiB minus 64 KiB** (4,294,901,760 bytes). This follows
the current format's unsigned 32-bit lengths and safe block rounding. A packed
patch plus its header must also fit in an unsigned 32-bit length. The previous
64 MiB implementation cap has been removed without changing the wire format.

Patching allocates RAM for the actual installed bundle, target bundle, compressed
patch and 128 KiB scratch space. The format maxima together need roughly 12 GiB
of update buffers, plus firmware memory, so a 32 GB target has ample capacity.
Small builds keep their existing small allocations and can still work on the
256 MiB QEMU profile. Allocation failures abort the update. The host's match index
is bounded to one million sampled base blocks for large builds. The FAT volume
must have room for the inactive generation, including any growth.

An older updater binary still enforces its compiled limits; provision the newer
`BOOTX64.EFI` to receive a build above the old cap. Loader replacement itself
continues to require reprovisioning, as described under recovery.

## Build and send

If you already have the old and new full disk images, build the binary patch
directly from them. No extraction directories or additional full-size images
are created:

```sh
python tools/serial_update.py make --base old.img --new build/JA-os.img --output build/update.bin
```

For repeated development, retain a **compressed baseline snapshot** instead of
a second padded disk image. Immediately after the initial build, before
overwriting that image with a new build:

```sh
python tools/serial_update.py snapshot --image build/JA-os.img --output build/com-update/installed.jbase
```

Flash that initial image. On the next iteration, **compile only the payload and
patch**, without creating or rewriting a disk image:

```sh
make -f Makefile.msys2 com-update
```

This produces `build/com-update/update.bin` against the baseline above.
Override `COM_UPDATE_BASE` and `COM_UPDATE_PATCH` to choose other paths.
The target depends on the loader, kernel and root archive, not `JA-os.img`.
Normal compiler outputs remain necessary; no second image or extracted old
build is needed. The initial image can be archived off the development device
after flashing if desired.

Alternatively, `make -f Makefile.msys2 image validate` builds the new image for
inspection/flashing, and the direct image-to-image command above can use it.
To mix a retained snapshot with a new whole-image input:

```sh
python tools/serial_update.py make --base build/com-update/installed.jbase --new build/JA-os.img --output build/com-update/update.bin
```

The snapshot contains only the selected kernel/archive bytes and loader fingerprint, compressed
with zlib; it contains no partition padding or duplicate slot. Image inputs are
memory-mapped, and their payloads are processed in RAM. Offline delta creation
still needs the exact old bytes somewhere: a hash alone cannot replace a base.
Compression savings depend on the contents. Retain the actual baseline rather
than rebuilding its source later, since archive timestamps can change its hash.

The tool validates the image's GPT checksums and FAT chains, selects the highest
generation whose slot files match their hashes, and compares EFI loader
fingerprints. PE timestamps/checksums are ignored; any other loader difference
requires reflashing. This computes a patch **from entire image inputs**, but
installs only `KERNEL.ELF` and `ROOTFS.TAR`. Disk layout, free space and EFI code
are not included in the wire patch. Old build-directory inputs remain supported
(`--base build/installed --new build`); include `BOOTX64.EFI` in both directories
to enable the same loader comparison.

The package builder prints the patch size, base and target SHA-256, and the
115200-baud wire-time floor. Compression and changed data determine the actual
transfer size. An entirely different archive can still require a large patch;
there is no fixed-size or constant-time update guarantee.

For a physical serial connection, install `pyserial` on the sending computer:

```sh
python -m pip install pyserial
python tools/serial_update.py send --port COM7 build/com-update/update.bin
```

`COM7` is the **host adapter's** port; it connects to the target's COM1 using a
working serial/null-modem connection. Close other capture/terminal programs
using that port. Start the sender first, then reboot or power on JCOS. Every
boot offers an approximately three-second receiver window after slot validation.
The sender repeats its handshake for up to 120 seconds (`--wait` changes this).
There is no runtime shell upload command; the running OS must reboot into UEFI.

The sender checks the installed bundle's SHA-256 against the package before
sending patch data. A mismatch requires regenerating the patch from the actual
installed artifacts. On completion the loader boots the new generation. Status
and rollback also run during that boot window:

```sh
python tools/serial_update.py status --port COM7
python tools/serial_update.py rollback --port COM7
```

Status prints the installed bundle hash and then continues boot. Rollback verifies
and selects the previous slot, persists the selection and boots it. After a
rollback, generate future patches against that selected older build.

**Only after a successful update and verification**, advance the retained
baseline to the compiled build just installed:

```sh
python tools/serial_update.py snapshot --build build --output build/com-update/installed.jbase
```

Do this before compiling the next changes. If using the whole-image workflow,
`snapshot --image build/JA-os.img` is equivalent, provided that image actually
contains the build just installed. A patch-only build intentionally leaves any
previous `JA-os.img` stale.

Keep the previous baseline until the result is known. A failed or ambiguous
transfer is not a reason to advance it. Snapshot and patch outputs are replaced
atomically on the host, so a failed write preserves the previous file. Keep an
older image/snapshot separately if you want to build new patches after rolling
back; the target's A/B slots alone do not preserve the host's patch base.

## QEMU

Use a TCP serial backend instead of the normal stdio capture target. For example
with an MSYS2 firmware installation:

```sh
cp /mingw64/share/qemu/edk2-i386-vars.fd build/update-vars.fd
qemu-system-x86_64 -machine q35 -m 256M \
  -drive if=pflash,format=raw,readonly=on,file=/mingw64/share/qemu/edk2-x86_64-code.fd \
  -drive if=pflash,format=raw,file=build/update-vars.fd \
  -drive format=raw,file=build/JA-os.img -monitor none \
  -chardev socket,id=update,host=127.0.0.1,port=4444,server=on,wait=on \
  -serial chardev:update
```

From a second terminal:

```sh
python tools/serial_update.py send --tcp 127.0.0.1:4444 build/com-update/update.bin
```

TCP needs no Python serial dependency. QEMU writes the new slot to the attached
image, so use a copy when preserving a pristine provisioning image matters.

## Patch and transport format

The patch uses a rolling Adler32 index over 64-byte base windows to locate
unchanged or moved ranges. Candidates are compared byte for byte. COPY commands
reuse installed bytes; ADD commands carry new bytes; DIFF commands carry additive
byte differences against the base, which compress address/relocation changes.
Each 64 KiB target chunk chooses the smaller literal or additive representation
and uses an independent [LZ4 block](https://github.com/lz4/lz4/blob/dev/doc/lz4_Block_format.md)
when compression helps. This is a JCOS format, not an xdelta3/VCDIFF or BSDIFF40
file. The [rolling-checksum approach](https://rsync.samba.org/tech_report/node3.html)
keeps encoding practical without adding a large firmware dependency.

All integers below are little endian. Source constants live in
`loader/update_codec.h` and `tools/serial_update.py`.

| Structure | Fields |
| --- | --- |
| Canonical build | `JCOSBLD1`, kernel size u32, archive size u32, kernel bytes, archive bytes |
| Package header (120 bytes) | `JCOSUPD1`, base size u32, target size u32, block count u32, packed size u32, base SHA-256, target SHA-256, packed-payload SHA-256 |
| Patch block | packed size u32, raw size u32, bytes; equal sizes mean uncompressed |
| COPY | opcode 0 u8, base offset u32, length u32 |
| ADD | opcode 1 u8, length u32, literal bytes |
| DIFF | opcode 2 u8, base offset u32, length u32, additive bytes modulo 256 |
| Serial frame | `JUP1`, sequence u32, type u16, payload length u16, payload, CRC32 u32 over header and payload |
| Host baseline only | `JCOSBAS1`, bundle size u32, bundle SHA-256, normalized EFI SHA-256, then one zlib stream; 76-byte header |

Frames carry at most 1024 bytes. Requests are HELLO=0, START=1, DATA=2,
FINISH=3, BOOT=4 and ROLLBACK=5; replies are ACK=128, NAK=129 and ERROR=130.
HELLO uses sequence zero and receives the installed bundle size and SHA-256.
START carries the package header. DATA follows in increasing sequence order.
FINISH reconstructs and commits; explicit BOOT ends the session. Exact repeats
of the last accepted frame receive the same ACK without applying it again.
CRC failures, missing replies and out-of-order frames trigger bounded host
retries. The receiver scans for framing magic after line noise, checks UART
error flags and abandons an incomplete idle session after roughly 30 seconds.
A new session restarts the patch; cross-reboot partial-transfer resume is absent.

At 115200 8N1 the raw byte ceiling is 11520 bytes/second, before framing, ACKs,
host latency and flash writes. A 64 MiB raw transfer would take about 97 minutes;
delta sizes are the relevant quantity for this updater.

## Slot selection and recovery

Slot A uses `KERNEL.ELF`, `ROOTFS.TAR`, `SLOT-A.DAT`; slot B uses `KERN-B.ELF`,
`ROOT-B.TAR`, `SLOT-B.DAT`. Metadata is 96 bytes: magic `JCOSSLO1`, generation
u64, two file sizes u32, two SHA-256 hashes, reserved zero u32 and CRC32 u32
over the first 92 bytes. Provisioned A starts at generation 1.

Boot validates metadata and both artifact hashes, then selects the highest valid
generation. A corrupt or incomplete newer slot falls back to the other verified
slot. For older media with neither metadata file, the loader can hash the legacy
files and enroll slot A before its first update; sufficient spare space is still
required. Malformed existing metadata is not treated as a legacy installation.

Installation verifies the transferred patch SHA-256 and reconstructed bundle
SHA-256 in RAM **before any slot write**. It then flushes an invalid metadata
record in the inactive slot, replaces only that slot's files, flushes/closes them,
reopens and hashes them, and finally writes/flushes/reads back valid metadata with
the next generation. The current slot's artifacts remain untouched. Lost FINISH
ACKs can be retried without committing twice.

Recovery preserves two artifact generations, but FAT metadata and the underlying
device cache remain shared: this does not make FAT transactional or guarantee
survival of arbitrary storage failure/power loss. Flush success has the firmware
and device's usual durability limits. A valid but nonfunctional kernel requires
the explicit host rollback command; there is no kernel-health confirmation or
automatic failed-boot counter. An update's final commit can have reached storage
even if the host loses the success reply; use `status` on the next boot.

The immutable `BOOTX64.EFI` bootstrap itself is not patched over COM1. Changes to
the loader or loader/kernel BootInfo contract require reprovisioning a compatible
loader. SHA-256 and CRC detect wrong bases and corruption; packages are not
signed and do not authenticate a sender. This development updater trusts access
to the machine's COM1 during boot.

## Verification

```sh
make -f Makefile.msys2 test-serial-update
make -f Makefile.msys2 test-serial-tx
make -f Makefile.msys2 validate
```

The update suite compiles the real C decoder and UEFI receiver with host file
and UART doubles. It covers SHA-256/CRC vectors, moved/additive/incompressible
data, chunk boundaries, malformed LZ4/commands, wrong hashes, damaged packets,
sequence errors, duplicate ACK recovery, slot rotation/shrinkage, rollback,
legacy enrollment, corruption fallback and failures/power cuts at each write.
It also checks matching host/firmware format limits, updates from a 63 MiB archive
to a 69 MiB archive, verifies reboot and rollback, and checks automatic image
growth and large-volume layout calculations without allocating a whole USB in RAM.
These software checks do not qualify physical UART/cable or flash durability.

The image-input suite also tests direct image-to-image and snapshot-to-image CLI
patches, differently sized images, ignored padding/GPT identity, normalized PE
timestamps, rejection of real loader changes, newest-slot selection and corrupt
slot fallback, damaged snapshots/GPT, and atomic baseline replacement. It leaves
no extracted builds on disk.

The optional integration runner uses real compiled build directories or disk
images and a matching OVMF pair. The base must be bootable, not a snapshot:

```sh
python tools/test_serial_update_qemu.py --base old.img --new build/JA-os.img \
  --ovmf-code /path/to/OVMF_CODE.fd --ovmf-vars /path/to/OVMF_VARS.fd
```

It provisions a separate test image, injects a damaged DATA packet, a dropped
packet byte and lost DATA and FINISH ACKs, checks boot after installation and
reboot, then rolls back and checks boot again. Both builds must work with the
selected loader's BootInfo contract. The runner validates the persisted artifact hashes after each QEMU
process releases the image and retains transcripts under `build/serial-update-qemu`.

Software acceptance on 2026-11-30 passed image validation, 116 C codec/receiver
scenarios, 22 host image/snapshot scenarios and UART transmit checks. The
patch-only make target left the provisioning image untouched. A whole-image
QEMU run used a 128 MiB base image and 192 MiB target image: its 67,849,808-byte
target bundle required a 20,296-byte package. Installation with injected packet
faults, subsequent reboot and rollback all booted successfully and matched the
persisted slot hashes. These are emulator results, not measured physical COM7
performance. Logs for that run are under `build/com-update/qemu` and
`build/com-update-qemu.log`; disposable image copies need not be retained.

### Physical COM7 acceptance

Physical acceptance passed on 2026-11-30 over the target's COM1 and host COM7 at
115200 8N1. For another qualification run, record the image and canonical build
hashes before beginning, close other COM7 applications, and retain serial
transcripts and timing for each step:

1. Boot the provisioning image and check the serial console at 115200. Arm
   `status`, reboot into the loader, and match its bundle hash to the retained
   baseline. The running kernel's `reboot` command can provide that reset.
2. Compile a compatible build with an observable change, make its `.bin` from
   the retained baseline and new image, then arm `send` before rebooting.
3. Confirm host completion, boot completion, console responsiveness and the
   changed file/behavior. On another reboot, `status` must report the exact
   target bundle hash; successful transport alone is insufficient evidence.
4. Exercise a wrong-base rejection and confirm the selected build is unchanged.
   Use `rollback`, verify the previous hash and normal boot, then reapply the
   patch and verify the target again. Advance the host baseline only afterward.

### Recorded physical results: 2026-11-30

All 11 hardware acceptance stages passed. The test began by matching the
flashed image's canonical SHA-256 to the loader's HELLO reply. A stale
`serialinfo` label was corrected in the kernel, then a patch-only build compiled
that kernel. An 8 MiB file was appended to a test archive in RAM, so the test
changed both kernel and archive and crossed the previous 64 MiB boundary.
No additional disk image was needed to prepare the physical updates.

| Measurement | Physical result |
| --- | --- |
| Installed base | 59,453,008 bytes |
| Growth target | 67,849,808 bytes |
| Growth package | 65,314 bytes, including the 120-byte header; about 0.096% of the target |
| DATA transfer | 65,194 payload bytes in 6.125 seconds |
| Reconstruction, writes, flushes and read-back verification | 14.861 seconds |
| First DATA to verified commit | 20.987 seconds; excludes the firmware reboot/handshake |
| Reapplication with injected faults | 28.281 seconds from first DATA to commit |
| Final normal build | 59,453,008 bytes; temporary growth file absent |

The physical checks covered:

- Firmware rejection of a wrong installed-base SHA-256, and host rejection of
  a stale-base package after the updated build had persisted across reboot.
- Successful installation and reboot, followed by exact target-hash verification
  on another boot, the visible 8 MiB archive entry and execution of a Ring 3 app.
- Rollback to the original build, verified by its old hash, absent test entry
  and original kernel diagnostic label; then successful reapplication.
- Automatic retransmission after an injected bad DATA CRC, a dropped DATA byte,
  and host-discarded DATA and FINISH ACKs. The repeated FINISH received another
  ACK in about 16 ms. One other DATA sequence required two retries during
  this run; the cause of those additional timeouts was not established.
- Firmware rejection of a bad packed-payload SHA-256 and a bad reconstructed
  build SHA-256. Each test used a valid self-COPY delta with only the selected
  hash altered, and the verified selected build remained unchanged afterward.
- Removal of the temporary archive entry, rotation into the other slot to
  exercise shrinking its larger archive, and a final independent boot/hash
  check. Both slots were left with the corrected normal build.
- Responsive userspace/monitor commands, foreground `hello.elf` execution,
  reboot readiness and zero kernel TX drops/timeouts after each tested boot.

Final canonical build SHA-256:
`4e277a9d7060f87ad864f63ee6d78dd37955a20a211ab6d63d7be9e480f7fed7`.
The installed kernel now correctly reports `115200` in `serialinfo`.

Raw receive/transmit logs, packet events and per-stage JSON reports are under
`build/com-update/hardware-20261130T080903Z`; its `acceptance.json` summarizes
the run. `build/com-update/installed.jbase` tracks the final hardware build;
`build/com-update/flashed-base.jbase` preserves the initial provisioning base.
The existing `build/JA-os.img` remains that initial provisioning image;
the patch-only build updated the compiled kernel without rewriting it.
`make -f Makefile.msys2 image validate` can regenerate a full image when needed.

These results qualify the exercised updater path on this serial setup.
Physical power interruption, a correctly hashed but unbootable kernel, arbitrary
flash failure and every unrelated OS subsystem were not tested. Write/power-cut
fault injection remains software evidence, and automatic boot-health rollback
remains future work.

## Current limitations

| Area | Current boundary and consequence |
| --- | --- |
| Connection | Legacy COM1 at `0x3f8` only; no firmware serial-handle discovery, target USB-serial driver or negotiated faster baud. |
| Availability | Loader Boot Services only, approximately three-second listener; a running OS must reboot before receiving. |
| Speed | 115200 8N1 is at most 11520 bytes/s before overhead. Small deltas are fast; a largely changed or incompressible build can still transfer slowly. |
| Patch base | Exact installed bytes and SHA-256 required. There is no source-revision shortcut or automatic full-image fallback. |
| Scope | Kernel/archive payload only. EFI/bootstrap, BootInfo incompatibilities, GPT, partition resizing and arbitrary USB files require separate provisioning. |
| Space | Slots grow dynamically inside the existing FAT volume, which must fit both generations plus EFI/metadata. A physically larger USB alone does not enlarge the flashed partition. |
| Memory and size | Bundles at most 4 GiB minus 64 KiB; u32 patch lengths. RAM holds base, target and compressed patch, roughly 12 GiB at format maxima. 32 GB RAM is ample for those buffers; firmware allocation or free disk space can still fail. |
| Recovery | Hash-invalid slots fall back automatically; a correctly hashed but broken OS needs explicit rollback. Shared FAT metadata/cache is not transactional storage. |
| Interrupted sessions | Packets retry within the session; a reboot loses partial transfer progress. A lost final response can leave an installed update, so check `status`. |
| Timeouts | Host waits 120 seconds for handshake by default and up to 180 seconds per FINISH attempt. Very large builds or unusually slow firmware storage may exceed current timing assumptions. |
| Trust | Hashes/CRCs detect corruption, not unauthorized senders. No signatures, secure update policy or downgrade protection; trusted developer access is assumed. |
| Compatibility check | Image/snapshot inputs compare loader hashes, but the package/HELLO does not carry that fingerprint. Directory inputs without EFI files cannot perform the check. |

## Recommended future work

1. **Extend hardware qualification.** This COM7 setup passes the recorded
   update/reboot/rollback checks. Measure other UARTs/adapters and firmware,
   larger builds and separately controlled power-loss behavior. Investigate
   the additional recovered DATA timeouts seen during fault injection.
2. **Confirm successful boots.** Add a pending-generation/attempt record and an
   explicit kernel health acknowledgement so a valid but unbootable build can
   automatically revert. Keep recovery reachable through the bootstrap.
3. **Improve serial-session feedback.** Add progress/keepalive replies during
   hashing and writes, adaptive FINISH deadlines, transfer-rate reporting,
   UART/CRC/timeout counters and, if needed, resumable sessions. Expose selected
   slot/generation in status for debugging. Benchmark a windowed protocol before adding
   complexity to overcome stop-and-wait latency.
4. **Make compatibility explicit.** Include loader ABI/version requirements in
   the package and handshake, rather than relying only on host file comparison.
   Keep bootstrap replacement a separately recoverable operation.
5. **Reduce patch generation and transfer cost.** Make builds reproducible,
   benchmark real edits and compare xdelta3/bsdiff against the current codec.
   Consider streaming reconstruction and 64-bit formats only when actual build
   sizes or smaller-memory targets justify them; 64 MiB is no longer the cap.
6. **Improve provisioning separately.** Offer an explicit full-device partition
   sizing/growth workflow and free-space preflight, without making COM updates
   rewrite partition tables. Keep artifact generations distinct from user data.
7. **Design the general updater when needed.** Its transport, authentication,
   release policy and storage model should follow the mature OS requirements.
   Retain this small COM transport for developer/debug access rather than
   expanding it into a general-purpose update service now.
