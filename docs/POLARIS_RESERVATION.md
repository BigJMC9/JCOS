# Polaris pre-OS reservation planning

`polaris-reserve` observes pre-OS display reservations on the original qualified
RX 570. It produces a conservative exclusion and candidate-offset plan. The
candidate is unowned: no physical arena, VRAM mapping, allocation, free or reuse
is admitted. The native primary/rescue drivers and their write sequences are
unchanged. V49 observation and graphics/recovery regression passed on the
original board. V50 adds the driver access exclusion below; its matched read-only
capture, cleanup, serial control and readable controlled reboot passed.

## Observation contract

The command requires the sole compiled board/GOP profile, current complete BARs,
D0, memory decoding, supported RO/NX/UC CPU mappings, serial diagnostics and the
kernel framebuffer lease. It shares the link/timing/vertical/stream/memory
one-attempt-per-boot budget. The default build refuses access.

At most 24 ordered load attempts are permitted: six CRTC controls, two samples
of four memory-resource fields plus VGA control and viewport size, then the six
CRTC controls again. Only the original running CRTC0 is accepted before the
additional reads; any changed bracket, sample, all-ones value or invalid extent
refuses the plan. Two seconds limits software admission, not a stalled bus read.
An operational firmware-established GPU with no hotplug/power/reset transition
is still required.

| New field | BAR5 byte offset | Purpose |
|---|---|---|
| `D1VGA_CONTROL` | `0x330` | Bit0 selects the VGA pre-OS sizing branch |
| `VIEWPORT_SIZE` | `0x6D74` | 14-bit width/height for the non-VGA branch |

The VGA control adds one kernel-only RO/NX/UC BAR5 page at offset zero; the
viewport uses the existing pipe page. No raw offset or register mapping is
granted to userspace. Memory/link/write admission remains mutually exclusive.
Cleanup removes checked CPU leaves and holds before the ROM service is called.
Uncertain teardown retains its ledger and assignment pins. Inherited bus-master
history stays quarantined and prevents ordinary assignment reuse.

A fresh isolated Ring3 ROM parser supplies the retained firmware-memory report
after MMIO cleanup. The kernel checks the report again. ROM bytes came from the
loader's reserved firmware RAM copy; this does not read the flash chip, execute
ATOM commands or obtain a live firmware ownership registry.

## Exclusion policy and remaining blockers

Linux's pinned GMC8 implementation estimates pre-OS storage using a 9 MiB VGA
allocation or viewport width times height times four. Its memory manager also
tracks firmware and pre-OS reservations. Definitions and source hashes are in
[the review](POLARIS_RESERVATION_REVIEW.json), with the
[upstream sizing function](https://github.com/torvalds/linux/blob/adc218676eef25575469234709c2d87185ca223a/drivers/gpu/drm/amd/amdgpu/gmc_v8_0.c#L1059).

JA OS conservatively excludes the page-rounded maximum of 9 MiB, the observed
pre-OS size and the retained GOP end. The 9 MiB floor even when VGA is disabled
and the 16 MiB candidate alignment are JA OS policy. The planner confines a
candidate to the validated CPU aperture, excludes the page-rounded firmware
and driver access declarations, sorts/merges all three ranges and selects the
largest remaining gap with a 16 MiB aligned start. No gap is treated as free
VRAM. An empty result grants nothing.

The driver access declaration supplies an exclusion rule, while its actual
placement and ownership remain unverified. Every result retains
`NO_OWNERSHIP` and `NO_DEVICE_COMPLETION` blockers, plus `SCRATCH_UNPLACED` when
the ROM requests scratch space. Clearing these requires separate evidence and
an enforced ownership/mapping/device-lifetime contract. CPU unmapping does not
establish GPU/DMA completion. Independent framebuffer allocation, new modes,
HDMI initialization and UEFI-independent operation remain open.

## ATOM 1.5 driver access exclusion

Note3 beside the 1.5 table describes where CAIL should reserve its framebuffer
access area. With a nonzero firmware offset, it precedes that offset. Otherwise
it is placed at the end of installed VRAM up to 2 GiB, or at the aperture end for
larger VRAM. All quantities are converted from KiB before subtraction; underflow
refuses the plan. The rule comes from the
[pinned ATOM header](https://github.com/torvalds/linux/blob/adc218676eef25575469234709c2d87185ca223a/drivers/gpu/drm/amd/include/atombios.h#L4304).

For the observed 8 GiB VRAM, 256 MiB aperture, zero firmware offset and 32 KiB
request, V50 excludes `[0x0FFF8000, 0x10000000)`. The candidate beginning at
16 MiB therefore ends 32 KiB earlier than V49: its extent is `0x0EFF8000` bytes.
This is a conservative reservation derived from retained declarations; it does
not establish current hardware placement. All three allocation blockers remain.
The CPU scratch allocation used by an ATOM interpreter is a separate mechanism.

Tests cover zero requests, nonzero firmware anchors, the 2 GiB threshold,
outside-aperture reservations, KiB-to-page rounding, merged ranges, empty gaps,
subtraction underflow and 256 independent page-scan comparisons. These run in
the host suite and actual `test display-probe`; synthetic variants add no
physical GPU profiles. The register targets, 24-load budget and native/rescue
write sequences stay at their existing qualified scope.

## Validation

```sh
python tools/test_polaris_reservation.py --cc clang --build-dir build/reservation-host
python tools/test_polaris_memory_map.py --cc clang --build-dir build/memory-map-host
python tools/test_polaris_mmio.py --cc clang --build-dir build/mmio-host
python tools/audit_polaris_reservation.py --source-dir PATH_TO_PINNED_SOURCES
```

The pure planner runs inside `test display-probe` too. Synthetic VGA, viewport,
firmware and aperture variations test arithmetic and refusals without admitting
other physical profiles. The production capture controller is exercised with
mocked loads and failures at every boundary. Actual MMIO binding tests cover
RO pages, fixed routes, stale/changed context, held access and retained teardown.

Physical acceptance requires the matched image, bounded observation and shared
no-retry refusals, independent serial control and a readable controlled reboot.
Changes to register access or graphics operations also require the affected
native GUI/restart/hang/rescue/reconnect regression from a fresh firmware boot.
V50 changes exclusion arithmetic with the same read contract and byte-identical
driver/presenter payloads, so it repeats the read-only acceptance. Prior graphics
results remain tied to their images.

Software artifact: `build/rx570-reserve-v49/JA-os.img`
SHA-256: `6f9df4a1634a39b8922059b0f610cd244ee421509fcac59c337009b9f28e5e30`.
19 host suites, 11 pinned-source audits and all four final-image QEMU runs passed
(normal 89/89; deep 89/89/612). All 65 registry entries remain present. All 27
rootfs files and 21 userspace ELFs are byte-identical to v48; loader code and
boot ABI are unchanged. Evidence: `build/rx570-reserve-v49/validation.json`.

## Physical qualification

V49 passed on the original RX 570 `1002:67DF` rev `EF`, subsystem `1458:2310`,
with the Philips monitor over DisplayPort. All 24 ordered register loads
completed with stable CRTC brackets and equal memory/VGA/viewport samples.

| Observation or policy result | Value |
|---|---|
| VGA emulation | Disabled (`D1VGA_CONTROL=0`) |
| Viewport | 1024x768 (`VIEWPORT_SIZE=0x04000300`), estimated 3 MiB |
| Installed VRAM / CPU aperture | 8 GiB reported / 256 MiB visible |
| Conservative low exclusion | 9 MiB, including the retained 3 MiB GOP extent |
| Declared firmware reservation | Zero bytes; live ownership remains unproven |
| Driver scratch request | 32 KiB; placement unresolved |
| Unowned candidate | Offset 16 MiB, extent 240 MiB |
| Allocation blockers | `0x7`: ownership, device completion and scratch placement |

The diagnostic made zero register stores. Exact MMIO cleanup, shared
reservation/memory/stream no-retry refusals, serial input/output, a readable
prompt and an unassisted readable controlled reboot passed.

From the fresh firmware boot, native GUI (`NATIVE49`), healthy primary CPU-driver
replacement (`RSTART49`), automatic rescue after the replacement driver's
active-GUI hang, and GUI reconnection (`RECON49`) passed all four readable and
correctly oriented display checks. Native and rescue read selectors and fixed
plane-address stores match the accepted v45 baseline. Rescue exception during
an active GUI preserved both serial shells, drained terminal CPU owners,
refused rearm/reconnection and allowed a second unassisted readable reboot.
The synthetic offset allocator passed before takeover and after final reboot;
three explicit ROM reports agreed. The new capture also obtained its separately
validated ROM memory report after MMIO cleanup.

Evidence covers 13 active COM7 sessions and 74 commands: 85,977 received bytes,
846 transmitted bytes, 138 register loads (24 reservation observations plus
114 unchanged native/rescue reads) and four fixed plane stores. No DP or timing
programming occurred. 0 captured active bytes fell outside command response
spans; their raw positions are retained. A separate 1,694-byte passive capture
starts at kernel paging output. Initial loader/full boot, inter-session gaps,
USB-hub qualification and USB image byte readback are excluded.

All 993 sealed software files and 271 source fingerprints matched after
execution, before these documentation updates. Image, production code, register
facts, operation budgets, primary/rescue/presenter payloads and ABIs are unchanged.
Software evidence remains separate: 19 host suites, 11 audits and four QEMU PASS
(normal 89/89; deep 89/89/612), with all 65 registry entries retained.

Image: `build/rx570-reserve-v49/JA-os.img`

SHA-256: `6f9df4a1634a39b8922059b0f610cd244ee421509fcac59c337009b9f28e5e30`

Evidence: `build/rx570-reserve-v49/hardware/validation.json`.

This qualifies the bounded observation and unchanged inherited-mode regression
on this board. The candidate remains unowned, and the allocator has no physical
provider. Complete exclusions, scratch placement, CPU/device mappings and device
completion/reuse contracts remain open before physical allocation. Independent
output initialization, new modes/boards/monitors/HDMI, hardware GPU reset and DMA
isolation remain open. CPU cleanup does not prove GPU/DMA quiescence.

## V50 driver access exclusion qualification

Image: `build/rx570-scratch-v50/JA-os.img`

SHA-256: `041ea536870bdedc93e2ea89db6dacdb44939dd7b00af101d813e3c1d6b0bcf1`

19 host suites, 11 pinned-source audits and all four final-image QEMU runs passed
(normal 89/89; deep 89/89/612). All 65 registry entries remain present; all 27
rootfs files and 21 userspace ELFs match v49. Loader code and private ABIs are
unchanged. Software evidence: `build/rx570-scratch-v50/validation.json`.


The matched V50 image passed on the original RX 570 and Philips DisplayPort
configuration. All 24 ordered loads completed with stable CRTC brackets and
equal memory/VGA/viewport samples. The retained ATOM 1.5 report again declares
zero firmware offset/reservation and a 32 KiB driver-access request.

| Result | Value |
|---|---|
| Reported VRAM / visible aperture | 8 GiB / 256 MiB |
| Conservative low exclusion | `[0, 0x900000)` |
| Declaration-derived driver exclusion | `[0x0FFF8000, 0x10000000)` |
| Unowned candidate | Offset `0x1000000`, extent `0x0EFF8000` |
| Physical allocation blockers | `0x7`, retained |

This verifies that the planner applies the declaration-derived rule to the
observed inputs. It does not prove live placement or ownership. No physical
allocation or VRAM content access is enabled. The actual kernel ran the 256
page-oracle cases and synthetic memory-lifetime tests successfully.

MMIO cleanup, retained assignment quarantine, shared reservation/memory/stream
no-retry refusals, independent COM7 control and power readiness passed. The
operator confirmed a readable capture prompt and an unassisted readable reboot.
The target returned to the firmware kernel monitor at stage 0; COM7 is released.

The record contains three active sessions and 20 commands: 20,971 received
bytes, 235 transmitted bytes, 24 GPU register loads and zero stores. All
captured active bytes belong to recorded command responses. Both passive logs
contain zero bytes; initial boot, inter-session gaps and USB byte readback are
excluded. Kernel boot output from the controlled reboot was captured.

All 1,007 sealed software files and 271 source fingerprints matched after
physical execution, before these evidence updates. Native/rescue/presenter
payloads and graphics operations are unchanged; their physical qualification
remains attached to V49 and earlier images and was not repeated in V50.

Hardware evidence: `build/rx570-scratch-v50/hardware/validation.json`.

Owned VRAM, complete live exclusions, CPU/device mapping lifetimes and device
completion/reuse remain prerequisites for physical allocation. Independent
output initialization, new modes/boards/monitors, HDMI, GPU reset and DMA
isolation remain open. CPU cleanup does not establish GPU/DMA quiescence.
