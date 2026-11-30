# Polaris firmware memory declarations

`displayrom` reports the selected GPU's firmware memory declarations alongside
its connector inventory. The isolated Ring3 ROM service reads the retained,
read-only boot RAM copy. It does not read GPU registers, map the device ROM,
execute firmware tables, or allocate memory.

The decoder accepts only the 12-byte ATOM `VRAM_UsageByFirmware` table, format
1, revision 5, at master data-table entry 11. Other revisions, malformed sizes,
out-of-image ranges, undefined operation flags and overflowing extents produce
a refusal with cleared fields. Offset and size conversions use 64-bit arithmetic.
The kernel independently validates the five-word report before displaying it.
This uses private ROM protocol 5; deploy the kernel and ROM service together.
The native driver protocol remains 6 and the boot handoff remains 11.

| Field | Meaning |
|---|---|
| Start/flags | Upper two bits are operation flags; the remaining bits are an offset in KiB relative to VRAM |
| Firmware use | Requested firmware block size in KiB |
| Driver use | Requested driver scratch size in KiB; this field does not locate an allocation |
| Derived bytes | Checked conversions of those declarations; no CPU or GPU address translation |

The pinned header describes a table filled at runtime. The boot copy is a
snapshot, not a live ownership registry. A zero firmware request, an absent table
or a flag saying no reservation is needed cannot establish that VRAM is free.
Inventory success does not authorize allocation, release or reuse. The 40-bit
extent check is a report constraint, not a measurement of installed VRAM.

The exported 118,784-byte ROM from the original RX 570 has SHA-256
`8a80ea409536aa53d644857c8642184632a7b301252dfa266abd2dd5bc4e3558`.
Host replay finds table `0x9AF8`, revision 1.5, raw start zero, firmware size
zero and a 32 KiB driver scratch request. Scratch placement remains unresolved.
This is evidence from the exported firmware RAM copy, not a flash-chip readback.

The parser and tests use the Linux v6.12 source pinned in
[POLARIS_MEMORY_REVIEW.json](POLARIS_MEMORY_REVIEW.json). Run:

```sh
python tools/test_polaris_rom.py --cc clang --build-dir build/rom-host
python tools/audit_polaris_memory.py --source-dir PATH_TO_PINNED_SOURCES
```

The host test accepts an optional `--rom PATH` to replay the exported board ROM.
The ROM is a local evidence input and is not shipped in the root filesystem.
Kernel command `test display-probe` includes the actual Ring3 ROM acceptance
tests: valid declarations, malformed tables, cleared refusal fields, receiver
validation and full CPU resource baselines. These tests do not access the GPU.

Owned framebuffer development still needs a separately validated arena that
excludes firmware, scratch, active scanout and other retained allocations. It
must track ownership and generations, scanout references and access lifetimes.
Release requires evidence of GPU quiescence; CPU unmapping alone is insufficient.
The original physical profile remains the sole authorized target.

## Physical qualification

V46 passed on the original RX 570 `1002:67DF` rev `EF`, subsystem `1458:2310`,
with the Philips monitor connected through DisplayPort. The physical ROM report
matches the exported-ROM replay: table `0x9AF8`, revision 1.5, zero firmware block
and a 32 KiB driver scratch request with unresolved placement. The report also
matched in two fresh service instances after controlled reboot.

The actual Ring3 ROM/native/display/worker preflight tests passed without GPU
register access. Native GUI, healthy primary CPU-driver replacement, a primary
hang during an active GUI, separate reserved rescue and fresh GUI reconnection
passed their readable-output checks. A rescue exception during an active GUI
retained both serial shells, completed terminal CPU-owner drain, refused further
restart/reconnect and allowed a readable controlled reboot without intervention.

The record contains 11 active COM7 sessions, 60 commands, 77,067 received bytes
and 674 transmitted bytes; the native/rescue paths performed 114 register loads
and four fixed plane stores. There were no DP or timing operations. Four graphical
checks and one readable unassisted reboot were confirmed by the operator.
A 28-byte GUI notice suffix outside response spans is retained. Initial boot,
inter-session gaps and USB byte readback are excluded. The transient cleanup wait
ended with explicit CPU-drain/status/power proof; it does not prove GPU quiescence.

The 938-file software seal and all 245 source fingerprints matched after physical
execution, before documentation updates. Host checks, pinned-source audits and all
four final-image QEMU runs remain separate software evidence. The image is
`37b965c7e4f0bb9358b2432182f02a927253df94452c08d25cc224ebb829b36e`.
Physical evidence: `build/rx570-memory-v46/hardware/validation.json`.

This qualifies the read-only declaration report and the unchanged inherited-mode
recovery path on this board. It does not locate scratch memory, establish free
VRAM or add an allocator, independent output initialization, new modes, monitors,
boards, HDMI, GPU reset recovery, DMA isolation or safe memory/device reuse.
The earlier DP interruption matrix remains evidence for its original image.
