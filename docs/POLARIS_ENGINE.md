# Polaris inherited engine snapshots

`polaris-engine` records selected command-processor, RLC and SDMA state before
developing a separately allocated framebuffer. Disabled GPU VM contexts alone
do not account for other engines that may access device memory. This diagnostic
does not halt engines, reset the GPU or allocate memory.

Only the original qualified RX570 `1002:67DF` rev `EF`, subsystem `1458:2310`,
with its exact selected GOP surface is admitted by the explicit hardware build.
It requires complete current BARs, D0/decode, kernel firmware writer ownership,
idle CPU writers, supported RO/NX/UC mappings and independent serial availability.
Operational firmware-established GC/SDMA register domains are an assumption of
this bring-up environment. Active display and PCI D0 alone do not prove those
domains accessible. There are no clock or power transitions in this experiment.

The shared diagnostic budget permits one attempt per boot, with no retry or
assignment reuse. The controller reads six CRTC controls, two ordered samples
of four memory descriptors, 25 VM fields and eight engine fields, then six CRTC
controls: at most **86 load attempts and zero stores**. Two seconds limits
software admission; it cannot abort a stalled bus transaction.

Each memory prefix is validated before its VM reads. Contexts 0/1 must have their
enable bits clear and all 16 table-base words must be zero before the first engine
read. The second VM sample must also match before the second engine sample.
Memory/VM samples and CRTC brackets must remain stable; all-ones values refuse
the observation. Changed engine words are retained with a changed-field mask.
They are useful diagnostic data and never become completion or allocation proof.

| Field | BAR5 byte offset | Observation |
|---|---|---|
| `GRBM_STATUS` | `0x8010` | GUI activity bit |
| `GRBM_STATUS2` | `0x8008` | Pinned GFX idle condition requires exactly `8` |
| `CP_ME_CNTL` | `0x86D8` | ME, PFP and CE halt bits |
| `CP_MEC_CNTL` | `0x8234` | Both MEC halt bits |
| `RLC_CNTL` | `0x3B000` | RLC enable bit |
| `SRBM_STATUS2` | `0xE4C` | SDMA0/1 busy bits |
| `SDMA0_F32_CNTL` | `0xD048` | SDMA0 halt bit |
| `SDMA1_F32_CNTL` | `0xD848` | SDMA1 halt bit |

The report has two raw words per field and independent flags per sample:
GFX idle `1`, SDMA idle `2`, graphics CP halted `4`, both MECs halted `8`,
SDMA0 halted `16`, SDMA1 halted `32`, and RLC disabled `64`.
The flags describe the selected registers at two instants. Even if all flags
are present, they do not prove that every GPU engine is stopped, that accepted
work has drained, that no later work can start, or that VRAM is free.

Four additional supervisor-only RO/NX/UC pages occupy diagnostic window slots
11 through 14. They require the existing memory and VM binding, an exact retained
hold and active kernel CR3 with interrupts enabled. No raw offset, mapping or
engine-control capability is exposed to Ring3. Preparation checks aliases, RAM
overlap and current assignment/PCI/BAR identity before and after mapping.
Cleanup removes engine pages in reverse order before VM and memory pages.
Failed or inconsistent removal retains the exact ledger and assignment pins;
inherited bus-master history remains quarantined after successful CPU cleanup.

[The source review](POLARIS_ENGINE_REVIEW.json) pins GFX8/SDMA3 definitions and
the upstream idle/control routines. It compares all eight compiled offsets,
four pages and masks. JA OS does not execute upstream halt, reset or wait loops.
Source review and host/QEMU tests do not qualify live reads on physical hardware.
Matched original-board capture, cleanup/no-retry, independent serial control,
readable output and controlled reboot passed for V54 as recorded below.

`make -f Makefile.msys2 test-polaris-engine` runs the pure decoder and production
controller with CPU routing/lifetime doubles: all 86 read failures, all 86 all-ones
responses, changed memory/VM samples and CRTC brackets, 18 incompatible VM prefixes,
eight changed engine fields and shared no-retry cases. The MMIO suite covers
all four map prefixes, exact routes, stale context/hold/leaf refusals, partial
teardown and poisoned committed removals. `test display-probe` executes the pure
test in the actual kernel. These tests use synthetic register values.

Native primary/rescue sequences, framebuffer ownership, Ring3 payloads and
boot/private ABIs remain unchanged. Physical VRAM allocation, live scratch
placement, complete ownership/exclusions, device completion/reuse and independent
output initialization remain separate work. This observation adds no provider.

V54 software validation (2026-11-30): 23 host suites, 13 pinned-source audits and
four final-image QEMU runs passed; normal 89/89, deep 89/89 over 612 iterations.
All 65 registry entries remain present. All 27 rootfs files and 21 userspace ELFs
match V53;loader code and boot 11/native 6/ROM 5 ABIs are unchanged. Evidence:
`build/rx570-engine-v54/validation.json`.

## Original-board physical acceptance

V54 passed on 2026-11-30 using image SHA-256
`fa0f1e385ee1907807b709dffb2d94b655fe634b5d1e488aa5c569eb4c59cd8c`.
The original RX570/Z390 BIOS F10/Philips DisplayPort configuration completed
86 ordered register loads and zero stores in the engine diagnostic. Memory,
VM and CRTC brackets were stable; both engine samples contained these words:

| Field | First and second sample |
|---|---|
| `GRBM_STATUS` | `0x3028` |
| `GRBM_STATUS2` | `0x8` |
| `CP_ME_CNTL` | `0x15000000` |
| `CP_MEC_CNTL` | `0x50000000` |
| `RLC_CNTL` | `0x0` |
| `SRBM_STATUS2` | `0x0` |
| `SDMA0_F32_CNTL` | `0x1` |
| `SDMA1_F32_CNTL` | `0x1` |

Both selected snapshot flags were `0x7F`; changed mask was zero. The selected
halt/idle conditions were observed at those two instants. JA OS did not stop
an engine or establish a completion boundary. Other memory users, live scratch
placement, ownership and safe device-memory reuse remain unresolved.

Checked CPU MMIO cleanup and assignment quarantine passed. Repeated engine,
VM, memory, reservation and stream commands refused further reads. COM7 remained
responsive and the operator confirmed readable output and an unassisted reboot.
After that reboot, the same V54 image passed native GUI, healthy driver replacement,
primary software hang during an active GUI, fresh rescue, GUI reconnection, and
rescue exception during an active GUI. Serial-only containment, terminal CPU
drain, refusal of further graphics restart/reconnection and a second readable
unassisted reboot passed. The four graphical checks were confirmed by the operator.

The complete run retained 13 sessions/95 commands, 93,100 RX/1,151 TX bytes and
200 register loads/four existing plane-address stores. Ten captured GUI-notice
bytes fall outside command response spans and are preserved explicitly. Passive
capture retained 1,816 bytes of kernel boot output; full initial loader/boot,
inter-session gaps and USB image byte readback are excluded. All 1,732 software
artifacts and 631 source fingerprints matched after execution before the five
public evidence-document updates. No production code, register authority or ABI
changed after software validation.

Hardware evidence: `build/rx570-engine-v54/hardware/validation.json`,
`engine-inspection.json`, `session-summary.json` and the raw session logs.
Final state is the fresh firmware kernel monitor, native stage zero, CPU pins
zero, permanent device pin one and power ready; COM7 collectors are closed.
Physical allocation and UEFI-independent output initialization remain unfinished.
