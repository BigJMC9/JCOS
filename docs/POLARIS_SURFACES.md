# Inherited display memory users

`polaris-surfaces` inventories the six DCE11.2 display pipes before an independent
framebuffer can be placed. The earlier reservation report covered the boot
framebuffer, VGA/viewport and ROM declarations; it did not capture secondary
surface addresses or hardware cursors. This report records those missing inputs.

Only the original Gigabyte RX570 profile is admitted. The diagnostic shares the
existing one-attempt-per-boot budget with link, timing, memory, VM and engine
captures. It uses the four existing RO/NX/UC pipe pages and the two existing
memory pages, with an exact retained hold. It adds no GPU stores or mappings of
VRAM contents. It does not change native/rescue driver admission or private ABIs.

The finite sequence is six CRTC controls, two samples of four memory fields and
21 fields on each of six pipes, then six CRTC controls: at most 272 DWORD loads.
The controller records each attempt on serial, keeping framebuffer scrolling
outside its two-second software admission interval. That interval cannot time
out a stalled physical bus transaction. IRQs and preemption remain enabled.
Cleanup closes admission, drops the hold, verifies CPU unmapping and revokes the
capability. Inherited assignment quarantine and no retry remain in force.

All-ones values, changed samples, changed CRTC brackets, inconsistent per-pipe
CRTC controls and invalid memory windows refuse a decoded report. Successful
reports retain every raw field. The diagnostic can describe linear 32-bit primary
and secondary ranges with zero start/offset coordinates; other enabled layouts
set an unresolved flag. It bounds cursors conservatively by the complete
128×128×4-byte maximum rather than assuming that CUR_SIZE specifies storage pitch.
GPU ranges outside the CPU-visible aperture remain recorded as non-visible.

These are sampled diagnostic ranges. They are not a complete live ownership map,
proof that disabled clients stay idle, free-space authority, device completion or
permission to allocate/reuse memory. Firmware scratch and non-display clients
still require their own ownership contracts. The existing reservation planner
and its blockers are unchanged.

Register facts and the read-safety assessment are in
[POLARIS_SURFACES_REVIEW.json](POLARIS_SURFACES_REVIEW.json), pinned to Linux v6.12.
Run `make -f Makefile.msys2 test-polaris-surfaces` and the pinned-source audit.
The model tests also run inside `test display-probe` in QEMU and on hardware.


V58 software validation passed on 2026-12-01: 24 host suites,14 pinned-source
audits and four final-image QEMU runs (normal 89/89;deep 89/89/612). The new decoder
and unqualified/parser refusals passed in every configuration. All 27 rootfs files
and 21 userspace ELFs match V57; loader compatibility and relocation checks passed.
The compatible 491,274-byte update targets canonical bundle
`2dee02543d66699ecc883be92dd34d0d7edbd61a9211cf952bb3ef168448a0b2`.
Matched raw hardware capture and its reporting limitation are recorded below. Software evidence:
`build/rx570-surfaces-v58/validation.json`.


## Original-board raw capture

V58 was installed over COM7 and independently hash-verified on another loader
boot on 2026-12-01. The previous snapshot is preserved. The three hardware
sessions contain 28 requests, 54,297 RX and 391 TX bytes, with exact response
spans for every received byte. The capture has all 272 ordered raw read records,
two identical pipe/memory samples and stable CRTC brackets, with zero GPU stores.

Only pipe 0 is running. Pipes 0 and 1 retain primary and secondary addresses
`0xF400000000`, each describing the existing 3 MiB surface; pipe 1 is stopped.
All six hardware cursors are disabled. Stopped pipes 2–5 retain graphics-enable
bits but have unsupported/zero geometry, so their unresolved mask is `0x3C`.
These sampled flags cannot establish complete exclusions or free VRAM.

There is a **221-byte gap in pipe 1's decoded text**: six field lines and two
complete range lines are missing or partial. Their values are present in the
complete raw read ledger. Independent reconstruction agrees with every received
field and complete range line; it does not turn absent text into captured output.
The local UART reported zero drops/timeouts; the cause is unknown. Both versions
and the gap finding are preserved. This is raw-inventory acceptance with a
recorded reporting limitation, not a byte-perfect console qualification.

The actual Ring3 RAM regression, checked CPU cleanup, serial commands and shared
no-retry passed. The operator confirmed readable output after capture and a
readable controlled reboot without intervention. The final firmware monitor is
at stage 0, power ready, CPU pins 0/permanent device pin 1; COM7 is released.
No native physical write test was repeated in this pass. Earlier write/recovery
matrices retain their own image scope.

All 1,123 software artifacts, 663 source fingerprints, three private documents
and both previous seals matched after execution, before two public evidence
updates. Updater sessions are recorded separately; inter-session gaps and USB
byte readback are excluded. Evidence:
`build/rx570-surfaces-v58/hardware/validation.json` and
`build/rx570-surfaces-v58/hardware/decoded-report-gap.json`.

Physical VRAM ownership, scratch placement, non-display clients, completion/reuse,
independent initialization and the decoded-text gap remain open.

## Checked retrieval of retained bytes

After successful capture, cleanup and validation, JA OS retains an immutable
copy of all 272 words until reboot. `polaris-surfaces-data` reports its CRC32;
`polaris-surfaces-data 0` through `16` return sixteen words per chunk, with
record and chunk checksums. These commands read kernel RAM only. They neither
repeat GPU reads nor reset the shared capture budget. Failed captures publish
nothing. Checked retrieval detects and can recover transfer damage; it does
not establish the cause of V58's missing text.

With the target already in the kernel monitor and the serial port available:

```powershell
python tools/polaris_surface_export.py --port COM7 --output build/surface-export
```

Install `pyserial` in the host Python environment first. The connection uses
115200 8N1 with no flow control. The tool sends only `polaris-surfaces-data`
queries, verifies each chunk and the complete little-endian byte stream, and
saves `surface-snapshot.bin` (1,088 bytes) plus verification metadata. It retains
each request and response, including failed attempts, and allows at most three
attempts per query. It refuses an existing output directory. No final binary is
saved if verification fails. CRC32 detects corruption; it does not authenticate
the device or establish memory ownership. Reboot discards the retained record.

Run `make -f Makefile.msys2 test-polaris-surface-record` for production record,
independent Python CRC, corruption, bounded retry and fragmented TCP checks.

V59 passed matched original-board retrieval on 2026-12-01. One 272-load capture
completed checked cleanup before retaining the record. Two complete exports
matched each other and all 272 ordered raw read records; repeated GPU captures
remained refused. Serial control, CPU cleanup, reboot clearing the record and
operator-confirmed readable unassisted reboot passed. The V58 text-gap cause
remains unknown. No new GPU stores, VRAM allocation or independent initialization.
Evidence: `build/rx570-record-v59/hardware/validation.json`.
