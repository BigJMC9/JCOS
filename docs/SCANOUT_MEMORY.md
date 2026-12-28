# Scanout storage bookkeeping

`kernel/scanout_memory.c` provides bounded allocation and lifetime bookkeeping
for a future display-memory provider. It operates on offsets and metadata only.
It does not touch, map, clear or release physical storage, and its identifiers
are not CPU addresses, GPU addresses or device capabilities.

No physical provider calls the owned allocator. The current Polaris primary,
rescue and presenter still use the qualified firmware allocation. That existing
backing now has a permanent imported record, and each Program-managed CPU mapping
holds a separate lifetime pin. The offset allocator remains exercised with
synthetic arenas by host tests and the kernel's `test scanout-memory` command.

## Ownership boundary

A trusted provider must independently establish ownership of an arena and its
complete exclusions before selecting `SCANOUT_MEMORY_OWNED`. Passing that enum
does not establish ownership. A PCI aperture, MC/HDP observation, ROM declaration
or successful bounds check cannot establish that the supplied offsets are free.
The original RX 570 remains the only authorized physical target; it has no
qualified owned arena yet. Its 32 KiB driver scratch request still has unresolved
placement. See [the firmware memory inventory](POLARIS_MEMORY.md).

Future physical integration must bind arena identity to the selected device and
assignment generation, retain firmware/scratch/scanout exclusions, independently
validate CPU/GPU translations and mapping permissions, and restrict submission
to admitted allocations. It must integrate actual mapping and device lifetimes
before permitting release. This bookkeeping component does not supply those
proofs or replace assignment revocation, display leases or DMA isolation.

## Rules

| Operation | Enforced behavior |
|---|---|
| Initialize | Requires zeroed retained storage, positive extent and valid ranges; sorts and merges overlapping or adjacent exclusions |
| Import | Records a permanent block; an imported-only arena refuses owned allocation |
| Allocate | Uses bounded first fit, power-of-two alignment and overflow-safe extents; excludes imported, live and quarantined blocks |
| Pin | Issues a separate identity bound to one block, owner and CPU/device kind |
| Free | Requires an owned live block with no CPU or device pins; imported blocks cannot be freed |
| Quarantine a block | Retains its extent, blocks new pins and free, permits CPU alias cleanup and refuses device unpin |
| Quarantine an arena | Permanently closes admission and quarantines every block, including blocks without pins |
| Destroy | Requires an open, valid, empty arena; no retained blocks or pins can disappear |

CPU pins may end only after the corresponding aliases have actually been
removed. Device pins may end only after a trusted provider independently proves
completion. Driver exit, timeout and CPU unmapping are not completion evidence.
There is no userspace API and no reset or unquarantine API. These are trusted
kernel mechanisms; their current test callers do not demonstrate physical
quiescence or safe GPU reuse.

Each arena has at most 32 blocks, 16 input exclusion ranges and 64 pins. Exhaustion
refuses new work without discarding live records. Metadata occupies less than
one page. IDs are global, monotonic and refuse saturation; destroying or
reinitializing an arena does not recycle them. A copied arena is refused through
its storage identity. Output buffers that overlap metadata are refused without
writing, so failed requests cannot erase their own live ledger.

Callers must serialize every operation on an arena, including lookups. The
global ID source is atomic; it does not make each arena internally concurrent.

## Imported backing and actual CPU mappings

`ScanoutMemoryBacking` binds a checked, page-aligned CPU physical span and its
cache policy to one permanent imported block. It does not discover GPU addresses,
grant a PCI assignment, establish an owned arena or prove device completion.
The framebuffer initializes this record from the already validated mapping span;
the firmware allocation and kernel mapping remain retained across output changes.

`ProgramBorrowedMappingSpec.backing` is an optional kernel-only binding. The
normal display service and physical Polaris primary/rescue reservations supply
the framebuffer backing. ROM windows and unrelated RAM surfaces retain their
existing borrowed-mapping contracts. No userspace ABI accepts backing pointers.

Program validates the complete rounded span and matching cache policy, then
acquires a CPU lease for the new process before installing its first PTE.
Launch rollback and termination retain the lease on uncertain cleanup. The lease
ends only after the last expected PTE has been removed; a dead process, failed RPC,
output-generation change or timeout cannot release it. Permission changes retain
the same lease. Read-only rescue/backend aliases count alongside writable aliases;
the existing display lease still enforces the single CPU writer.

Each lease records the backing/arena/block identities, process owner, physical
span and unique pin ticket. Copied leases, owner mismatches, wrong ranges, cache
mismatches, capacity exhaustion and stale tickets are refused. A backing permits
at most 63 simultaneous Program CPU leases because its permanent device pin uses
one of the 64 pin slots. Closing a backing blocks new leases and permits existing
CPU leases to drain while retaining the import and device pin. Current native
recovery preserves the existing import rather than closing/reallocating it.

The permanent device pin has no completion/release operation in this wrapper.
Zero dynamic CPU pins does not make the storage free or prove GPU quiescence.
Kernel framebuffer mappings are permanently retained, not counted as dynamic
Program leases. This step does not integrate owned VRAM with an allocator.

`displaystorage` in the kernel monitor reports the retained arena/block,
extent and CPU/device pin counts without GPU access. In a drained firmware
console the expected counts are `CPU PINS=0 DEVICE PINS=1`. During a native GUI,
the primary, reserved rescue and display service normally hold three CPU pins.
The matched physical test observed two pins after primary GUI teardown, one
with fresh rescue retained, and zero after terminal CPU cleanup. The expected
three simultaneous active-GUI pins were not directly sampled on hardware.

## Validation

```sh
python tools/test_scanout_memory.py --cc clang --build-dir build/scanout-memory-host
```

`test scanout-memory` runs the same contract in the kernel. It covers exclusion
normalization, alignment, 64-bit boundaries, imported-block retention, stale
arena/block/pin IDs, owner/kind mismatches, capacity exhaustion, copied metadata,
aliased outputs, malformed ledgers, per-block and arena quarantine, and 5,000
allocation/free steps checked against an independent byte bitmap.

It also tests imported backing geometry/cache constraints, stale/copied leases,
wrong owners, all 63 CPU slots and quarantine with the device pin retained.
`test program-launch` uses an actual RAM-backed borrowed mapping: publication
must hold its pin, a failed exact-PTE unmap must retain both mapping and pin,
verified teardown releases only the CPU pin, and a first-map collision rolls
the pin back. `test display-service` checks a real Ring3 GOP service's pin before
and after its deliberate fault and mapping cleanup. These are CPU lifetime tests,
not device completion or GPU isolation tests.

The fixture reset discards only synthetic CPU test metadata. It is not a
production reset primitive and never clears a live device ledger.

Host validation and all four final-image QEMU boots passed, including the actual
kernel contract and preserved diagnostics (normal 89/89; deep 89/89/612). The
matched original-board regression also passed, as recorded below. The allocator
contract was exercised with synthetic arenas throughout.

## Physical regression

V47 passed on the original RX 570 and Philips DisplayPort configuration.
`test scanout-memory` passed before native takeover and again after controlled
reboot, including the 5,000-step bitmap check in each run. These executions use
synthetic offsets; no physical provider or owned VRAM arena was admitted.

The existing native GUI, healthy primary CPU-driver replacement, primary hang
during an active GUI, separate reserved rescue and fresh GUI reconnection all
passed. The operator confirmed four readable, correctly oriented graphical
checks. A rescue exception during an active GUI retained both serial shells,
drained CPU owners and refused further restart/reconnect. Controlled reboot
returned a readable prompt without boot-menu, reset or power intervention.

The capture contains 11 active COM7 sessions and 62 commands, with 78,669 received
and 714 transmitted bytes. The native/rescue trace matches the accepted ordered
selectors and two plane stores per role: 114 register loads and four stores in
total, with no DP or timing operations. Twenty-nine captured GUI notice bytes
outside response spans are retained. A separate passive capture contains 1,921
bytes of echoed local input and kernel reboot output; full loader/initial boot,
inter-session gaps and USB byte readback are excluded.

All 970 software files and 252 source fingerprints matched after physical
execution, before documentation updates. All 27 rootfs files and 21 userspace
ELFs remain byte-identical to v46. Host and final-image QEMU checks remain
separate software evidence; the earlier DP interruption matrix remains tied
to its original image.

Image: `build/rx570-memory-life-v47/JA-os.img`  
SHA-256: `0a65ab16c3ae7e934dd4fe16d73508ef2c03e619fcd311625f64a35034976108`  
Evidence: `build/rx570-memory-life-v47/hardware/validation.json`.

This qualifies the synthetic bookkeeping contract and unchanged inherited-mode
graphics/recovery regression on this board. Scratch placement remains unresolved.
Physical VRAM ownership/allocation, independent output initialization, new modes,
boards or monitors, HDMI, GPU reset recovery, DMA isolation and safe GPU memory
or device reuse remain open. CPU cleanup does not prove GPU/DMA quiescence.


## Imported backing qualification

V51 connects the retained firmware framebuffer to Program mapping lifetimes.
Each participating mapping acquires its CPU pin before the first PTE; launch
rollback and termination release it only after verified unmapping. Read-only
primary/rescue aliases are included. The permanent imported block and device
pin survive CPU cleanup. No owned VRAM allocator or new GPU sequence is enabled.

20 host suites, 11 pinned-source audits and all four QEMU runs passed.
Normal: 89/89 tests; deep: 89/89 tests and 612 iterations. All 65 registry entries
remain present. Actual kernel tests verified failed unmap retention, first-map
rollback and the faulted Ring3 GOP service's pin through cleanup. All 27 rootfs
files and 21 userspace ELFs match V50; loader code and boot/private ABIs remain
unchanged. Matched-image physical native GUI/restart/rescue/reconnect and backing
pin-count checks passed. Prior physical results retain their images.

Image: `build/rx570-backing-v51/JA-os.img`

SHA-256: `67d5403a55cd3a80a97d2d971c4384da878241334146e7a89352612d7e310f77`

Software evidence: `build/rx570-backing-v51/validation.json`.

This tracks an already retained import. Complete VRAM ownership/exclusions,
GPU translations, device completion, independent output initialization, variable
modes/monitors, HDMI and safe memory/device reuse remain open.


## Imported backing physical qualification

V51 passed on the original RX 570 `1002:67DF` rev `EF`, subsystem `1458:2310`,
with the Philips monitor over DisplayPort. Actual `test program-launch` verified
pinning before publication, retention on failed exact-PTE unmapping, verified
release, cache mismatch refusal and first-map rollback using RAM. Actual
`test display-service` verified the running and faulted Ring3 GOP service's pin
until cleanup. The synthetic backing/lifetime and display-probe tests also passed.

Native GUI (`NATIVE51`), healthy primary CPU-driver replacement (`RSTART51`),
automatic fresh rescue after a replacement-primary hang during an active GUI,
and GUI reconnection (`RECON51`) passed four readable, correctly oriented display
checks. The imported backing kept its arena/block identity through this sequence.

| Drained state | Dynamic CPU pins | Permanent device pins |
|---|---:|---:|
| Firmware console, including after GOP service cleanup | 0 | 1 |
| Primary backend and reserved rescue after GUI exit | 2 | 1 |
| Fresh rescue after old primary/GUI teardown | 1 | 1 |
| Rescue retained after reconnected GUI exit | 1 | 1 |
| Terminal cleanup after rescue exception during GUI | 0 | 1 |

The rescue exception preserved both serial shells, drained terminal CPU owners,
refused restart/reconnection and retained the import/device pin. A deliberately
requested controlled reboot returned readable firmware output without boot-menu,
reset or power intervention. The target is a fresh firmware kernel monitor at
stage 0, with power ready and our COM7 collectors closed.

The record contains 10 active sessions and 65 commands: 57,454 received bytes,
747 transmitted bytes, 114 native/rescue register loads and four fixed plane
stores. Ordered read selectors and stores match V49; no DP or timing operation
occurred. Fifteen captured GUI-notice bytes outside command spans are retained.
Separate passive logs contain 3,697 bytes beginning at kernel paging output;
loader/full initial boot, inter-session gaps and USB byte readback are excluded.

All 1,347 sealed software files and 609 source fingerprints matched after physical
execution before evidence updates. The image, production code, register authority,
budgets and ABIs are unchanged. Software evidence remains separate: 20 host
suites, 11 audits and four QEMU passes, normal 89/89 and deep 89/89/612.

Evidence: `build/rx570-backing-v51/hardware/validation.json`.

This qualifies CPU mapping retention for the existing firmware import. It does
not establish owned/free VRAM, GPU translation or device completion. Kernel
mapping/import/device pins remain retained. Independent output initialization,
new modes/boards/monitors, HDMI, hardware GPU reset, DMA isolation and safe memory
or device reuse remain open. CPU teardown is not GPU/DMA quiescence.


## Retained scanout assignment binding

V52 retains the exact PCI assignment generation, owner, enumerated device,
backing arena/block and observed CPU/GPU span relationship before the first
GPU write. The existing stable MC/HDP/plane observations supply the correlation;
the generic binding performs bounds and identity checks without hardware IO.
Only the original RX 570 profile can reach this physical admission path.

A permanent assignment child prevents release/reassignment after CPU aliases
drain or the MANAGE capability is revoked. The separate imported device pin
also remains retained. Primary operation requires the assigned state; the
existing one-shot rescue lane additionally requires the same quarantined
assignment. Terminal cleanup closes binding admission without detaching it.
CPU leases remain independent and release after verified unmapping as before.
The binding does not itself authorize CPU writes, GPU operations or recovery.

The host suite uses the production assignment/resource/binding/memory modules
with process/capability/enumeration/IRQ doubles. It checks malformed and overflow
ranges, mismatched capabilities, copied/stale identities, duplicate imports,
capacity refusals, quarantine, capability revocation, CPU drain and permanent
retention. All 230 native controller cases pass, including the 218 previous
cases and 12 new binding admission/lifetime cases.

21 host suites, 11 pinned audits and all four final-image QEMU boots passed:
normal 89/89, deep 89/89/612; all 65 registry entries remain present. QEMU
checks refusal before physical admission and existing actual Ring3 regressions;
it does not emulate the RX 570 binding/translation. All 27 rootfs files and 21
userspace ELFs match V51. Boot/private ABIs and the sole profile are unchanged.
No register selector, store, budget, physical mapping or owned VRAM provider
was added. Matched-image physical graphics/recovery and retained assignment
identity/terminal-child acceptance passed on the original board.

Image: `build/rx570-binding-v52/JA-os.img`

SHA-256: `6538c8d31c9756c7f18c30d37e1f638b61f8ebc134d07495d450e2ed0315c663`

Software evidence: `build/rx570-binding-v52/validation.json`.

This records and retains an inherited translation; it does not initialize or
own GPU memory. Complete live exclusions/scratch placement, owned VRAM,
device completion, independent clocks/output/link initialization, variable
modes/monitors, HDMI, hardware GPU reset/DMA isolation and safe reuse remain
open. Status reads retained metadata only; it does not revalidate live hardware.


## Retained scanout binding physical qualification

V52 passed on the original RX 570 `1002:67DF` rev `EF`, subsystem `1458:2310`,
Z390 Gaming X/F10/i7-9700K, with the Philips monitor over DisplayPort.
Native GUI (`NATIVE52`), healthy primary CPU-driver replacement (`RSTART52`),
automatic fresh rescue after that replacement driver's hang during an active
GUI, and GUI reconnection (`RECON52`) passed four readable, correctly oriented
display checks. Rescue exception during an active GUI preserved both serial
shells, completed terminal CPU drain and refused further restart/reconnection.
The controlled reboot returned a readable prompt without intervention.

The import bound once before GOP retirement and first GPU mutation. Assignment
2, arena 1/block 2 and CPU `0x50000000` / GPU `0xF400000000` / size `0x300000`
remained unchanged through replacement, rescue, reconnection and terminal
closure. Status uses retained metadata; it does not revalidate live hardware.

| Drained state | Dynamic CPU pins | Device pins | Assignment children |
|---|---:|---:|---:|
| Primary backend and reserved rescue after GUI exit | 2 | 1 | 2 |
| Rescue backend after reconnected GUI exit | 1 | 1 | 2 |
| Terminal cleanup after rescue exception | 0 | 1 | 1 |

One child during active native/rescue service belongs to MMIO; the other is the
permanent scanout binding. After MMIO cleanup the scanout child remains,
independently of MANAGE capability revocation and CPU unmapping. The binding
remained valid but closed; it was not detached or reused. Fresh reboot reports
stage 0, no binding/assignment children and CPU/device pins 0/1. Three active-GUI
CPU pins are expected from code but were not directly sampled on hardware.

The capture contains 10 active sessions and 65 commands: 58,474 received and
747 transmitted bytes, 114 register loads and four fixed plane stores.
Ordered selectors/stores match V51, with no DP/timing operations or replay.
3 captured GUI-notice bytes outside response spans are retained. Passive
capture contains 1,825 bytes, including kernel output after a reboot;
loader/full initial boot, inter-session gaps and USB byte readback are excluded.

All 1,694 sealed software files and 613 source fingerprints matched after
physical execution, before documentation updates. Image, code, register
authority/budgets, ABIs and userspace binaries are unchanged. Software evidence
remains separate: 21 host suites, 11 audits, four QEMU passes, normal 89/89 and
deep 89/89/612. The new host suite checks production PCI assignment lifetimes
using synthetic addresses; QEMU does not emulate the positive RX 570 mapping.

Image: `build/rx570-binding-v52/JA-os.img`

SHA-256: `6538c8d31c9756c7f18c30d37e1f638b61f8ebc134d07495d450e2ed0315c663`

Evidence: `build/rx570-binding-v52/hardware/validation.json`.

The target is a fresh firmware monitor at stage 0, power ready, with our COM7
collectors closed. This qualifies retention of an inherited correlation.
Owned/free VRAM, complete live exclusions and scratch placement, programmed GPU
translations/device completion, independent output/link initialization, new
modes/boards/monitors, HDMI, hardware reset/DMA isolation and safe reuse remain
open. CPU teardown is not GPU/DMA quiescence.


## Owned backing and independent RAM buffers

`scanout_memory_backing_init_owned()` describes a complete page-aligned range
already owned by a trusted provider. It does not allocate storage or establish
VRAM ownership. The backing contains one owned block and starts without a
permanent device pin. Program-managed mappings use the existing CPU lease:
pin before the first PTE, retain through failed cleanup, and unpin only after
verified removal of the complete borrowed mapping.

`scanout_memory_backing_release()` removes metadata only when the owned block
is live and has no CPU or device pins. The provider may free its physical
storage after success. A refused release preserves metadata and outstanding
references. Imported backing remains permanent; quarantined owned backing
cannot release even after its CPU leases drain. Explicit device pins require
a provider-specific completion proof before unpinning. A process exit or CPU
unmap does not supply that proof.

The existing imported GPU binding explicitly refuses owned backing. Neither
an owned constructor nor a checked CPU mapping admits another GPU address,
physical mode, device assignment or VRAM range. No physical VRAM provider calls
the new constructor. Current actual callers allocate ordinary PMM RAM in the
kernel test and release those pages only after successful metadata retirement.

The host contract tests cover all 64 CPU pin slots, device-pin release refusal,
wrong owners, immutable failed release, generation reuse at the same physical
range, stale leases and permanent quarantine. The actual `test polaris-native`
adds four independent primary/rescue buffer pairs through real Ring3 processes.
Each pair varies layout/address inputs, renders and checks every pixel, padding
and guard, faults the primary, retains an intentionally failed exact-unmap
witness, retries CPU cleanup, renders on the separate reserved rescue buffer,
and checks stale generations before freeing RAM. Counter-only effectors model
programming and explicit device retirement; they never touch GPU registers or
qualify physical device completion. Full CPU resource counts must return to
baseline. V55's original shared-buffer cases remain present.

V56 software validation passed: 23 host suites, 13 pinned-source audits and
four final-image QEMU runs, including normal 89/89 and deep 89/89 over 612
iterations. Both the shared-target and four independent-buffer pairs passed
in every QEMU configuration. All 27 rootfs files and 21 userspace executables
match the installed baseline; kernel and ELFs have no runtime relocations.
The loader fingerprint matches the installed updater. The initial focused
harness expected the old baud rate; its expectation was corrected to 115200
and that configuration rerun against the unchanged image. The earlier
failed harness capture is retained.

Evidence: `build/rx570-buffers-v56/validation.json`. Matched serial-update and
original-board acceptance passed on 2026-11-30. Installed canonical bundle SHA-256:
`782b1a643ac3487c796d97911d8cb82c12605ad68e7df5a19b3b513ac1a0b828`.
The package is 496,467 bytes for a 59,508,472-byte bundle. Serial uses 115200
8N1; qualification identifies the canonical bundle separately from the local
QEMU image and does not require USB reflashing.

The actual four independent RAM pairs passed on the Z390, including failed
unmapping with retained backing, separate fresh rescue, device-pin release
refusal, stale generations and full CPU resource restoration. The unchanged
physical path passed native GUI, healthy driver replacement, primary hang with
GUI active, fresh rescue, GUI reconnection and rescue exception with serial-only
containment and automatic CPU drain. Four graphical checks and one readable
unassisted reboot were confirmed. The imported surface retained one permanent
device pin; CPU pins drained from 2 to 1 to 0. No owned VRAM was allocated.

Hardware evidence: `build/rx570-buffers-v56/hardware/validation.json`. The sealed
software and all 654 source fingerprints matched after physical execution,
before three public evidence updates. The physical provider remains restricted
to the original retained buffer; separate RAM backings do not establish GPU
address-switching, device completion or UEFI-independent initialization.
