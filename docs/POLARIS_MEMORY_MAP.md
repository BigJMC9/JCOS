# Polaris memory size and aperture observation

`polaris-memory` is a kernel-monitor diagnostic for the original qualified
RX 570 board. It reads resource descriptions, not VRAM contents. The normal
driver, rescue driver, presenter, private protocols and allocator are unchanged.

The command requires the selected GOP/PCI identity, complete BAR5 extent, D0,
memory decoding, supported CPU mapping permissions, local serial availability
and the kernel framebuffer lease. Physical execution also uses the independently
qualified COM7 control path. Other GPU identities refuse before assignment or IO.
The default build refuses this command; use the explicit hardware build profile.

## Read and mapping contract

| Field | BAR5 byte offset | Interpretation |
|---|---|---|
| `MC_VM_FB_LOCATION` | `0x2024` | Existing location read; base and inclusive top in 16 MiB units |
| `HDP_NONSURFACE_BASE` | `0x2C04` | Existing location read; GPU aperture base in 256-byte units |
| `CONFIG_MEMSIZE` | `0x5428` | Installed-size report in MiB; zero or upper 16 bits cause refusal |
| `MC_VM_FB_OFFSET` | `0x2068` | Raw diagnostic value; the upstream APU interpretation is not applied to this discrete GPU |

The pinned source and checks are in
[POLARIS_MEMORY_MAP_REVIEW.json](POLARIS_MEMORY_MAP_REVIEW.json).
The size register adds one optional supervisor-only RO/NX/UC page at `0x5000`.
It uses the existing location page at `0x2000`. No mapping or register grant is
issued to userspace. Memory preparation and link/native-write admission are
mutually exclusive. This path performs no PCI configuration writes, register
stores, VRAM access, ROM execution or framebuffer changes.

There are two ordered four-field samples and at most eight load attempts, with
no retry. Admission lasts at most two seconds; it cannot interrupt a stalled bus
transaction. This command shares the existing link/timing/vertical/stream
one-attempt-per-boot budget. It assumes operational firmware-established clocks,
power and memory state, with no simultaneous hotplug, reset or power transition.

Both samples must match and all-ones values refuse. The strict decoder requires
the reported size to equal the decoded memory-controller span and the HDP base
to equal its start. It checks overflow, alignment and the complete firmware BAR0
extent, including that the retained GOP allocation fits the visible aperture.
BAR0 is revalidated around capture. An unusual configuration is reported as raw
values followed by refusal; values are not silently repaired or guessed.

The retained hold prevents unmapping during reads. Cleanup checks exact frames
and permissions, closes admission and removes leaves before releasing assignment
pins. Ambiguous teardown keeps its ledger and pins. Inherited bus-master history
remains quarantined; cleanup does not prove GPU/DMA quiescence or permit assignment
reuse. A failed capture, decoder or cleanup never publishes a decoded map.

## Allocation boundary

The installed-size report, controller span and CPU aperture are different
descriptions. None identifies free storage or establishes ownership. The ROM's
driver scratch request still has unresolved placement, and firmware, active
scanout and other retained allocations require independently established
exclusions. No physical provider or owned arena is created by this diagnostic.
The [offset allocator](SCANOUT_MEMORY.md) remains limited to synthetic test arenas.

## Validation

```sh
python tools/test_polaris_memory_map.py --cc clang --build-dir build/memory-map-host
python tools/test_polaris_mmio.py --cc clang --build-dir build/mmio-host
python tools/audit_polaris_memory_map.py --source-dir PATH_TO_PINNED_SOURCES
```

Host tests execute the production decoder and capture controller, inject read
and cleanup failures and verify no retry or unrelated register route. The actual
MMIO binding tests cover the new page's RO permissions, exact routes, stale
identities, failed preparation, blocked promotion and retained teardown.
`test display-probe` includes the same pure decoder contract in the kernel.
Synthetic size/layout variations are arithmetic tests, not additional hardware
profiles. Matched physical capture passed on the original board.

Software checks passed: 18 host suites, 10 pinned-source audits and all four
final-image QEMU boots (normal 89/89; deep 89/89/612). All 65 registry entries
remain present. All 27 rootfs files and 21 userspace executables are byte-identical
to v47; loader code and boot ABI are unchanged. Physical results follow.

## Physical qualification

V48 passed on the original RX 570 `1002:67DF` rev `EF`, subsystem `1458:2310`,
with the Philips monitor over DisplayPort. Two identical samples returned:

| Observation | Value |
|---|---|
| `CONFIG_MEMSIZE` | `0x2000`, reporting 8 GiB |
| Memory-controller GPU span | `0xF400000000` to `0xF600000000`, end exclusive |
| HDP GPU base | `0xF400000000` |
| CPU-visible aperture | Base `0x50000000`, extent `0x10000000` (256 MiB) |
| Retained GOP extent | Offset zero, `0x300000` bytes (3 MiB) |
| Raw `MC_VM_FB_OFFSET` | Zero; no APU address interpretation |

All eight ordered loads completed, with no register stores in the diagnostic.
MMIO cleanup and shared memory/stream no-retry refusals passed. The display
remained readable; serial control and a readable unassisted reboot passed.

The subsequent native GUI, healthy primary CPU-driver replacement, active-GUI
primary hang, separate reserved rescue and GUI reconnection passed all four
readable/oriented graphical checks. Rescue exception during an active GUI
preserved both serial shells, drained CPU owners and refused further rearm.
A second controlled reboot returned a readable prompt without intervention.
The synthetic allocator test passed before takeover and after the final reboot;
three ROM memory reports agreed, with scratch placement still unresolved.

The record contains 13 active COM7 sessions and 73 commands: 85,100 received bytes,
829 transmitted bytes, 122 register loads and four fixed native/rescue plane
stores. No DP or timing operations occurred. All captured active bytes belong
to response spans. A separate 2,091-byte passive log includes initial kernel
boot output and two xHCI keyboard-endpoint warnings; USB-hub qualification is
outside this graphics result. Full loader boot, inter-session gaps and USB image
byte readback are excluded.

All 965 sealed software files and 262 source fingerprints matched after hardware
execution, before documentation updates. Production code, image, register-review
facts and operation budgets are unchanged. The earlier DP interruption matrix
remains evidence for its original image.

Image: `build/rx570-memory-map-v48/JA-os.img`

SHA-256: `4e941623f9a761afa758f6238cc5d9587ca544ccf02b677387d154f31fe41254`

Evidence: `build/rx570-memory-map-v48/hardware/validation.json`.

This qualifies the read-only observation and unchanged inherited-mode graphics
regression on this board. Reported capacity is not free VRAM, an owned arena or
complete exclusions. Physical allocation, independent output initialization,
new modes/boards/monitors, HDMI, hardware GPU reset recovery, DMA isolation and
safe GPU memory/device reuse remain open. CPU cleanup is not GPU/DMA quiescence.
