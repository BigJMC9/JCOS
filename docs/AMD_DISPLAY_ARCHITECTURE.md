# AMD display profiles and runtime state

The current implementation supports one qualified physical configuration:
RX 570 `1002:67DF`, revision `EF`, subsystem `1458:2310`, DCE11.2,
on the tested Z390 with the Philips display connected through DisplayPort.
It uses inherited operational scanout and the existing GOP allocation.
Extracting configuration into objects does not add support for other boards,
monitors, resolutions, HDMI, GPU allocations or independent output initialization.

## Current boundaries

| Object or layer | Responsibility | Authority boundary |
|---|---|---|
| `PolarisHardwareProfile` | Compiled board identity, accepted surface layout/address constraints, MMIO span/pages, selected pipeline and vertical-plan expectations | Only the original immutable descriptor is accepted; a copied descriptor is refused before dereference |
| `PolarisDisplayRuntime` | Kernel-retained framebuffer metadata, validated aperture, expected surface and separately captured MC/HDP/GOP correlation | An expected GPU address is not a discovered allocation; successful live correlation is required before takeover |
| `PolarisSurfaceRuntime` | Checked backing range, GPU address, pipeline and CRTC state for one driver reservation | RAM fixtures are allowed for CPU tests; this object alone grants no device access |
| `PolarisRetainedRescueState` | Independent kernel copy of pre-mutation vertical samples and checked report | Neither driver maps or supplies this retained baseline |
| MMIO binding and finite operation gates | Revalidate PCI/BAR/PM/CPU permissions, assignment identity, leases, operation values/order and attempt budgets | Profile detection never bypasses these checks or creates a register grant |
| Ring3 primary and rescue | Existing bounded vendor sequencing through the private broker | No arbitrary offsets, MMIO mapping or physical-address grants |
| Ring3 supervisor | Recovery and GUI reconnection decisions | Kernel enforcement remains independent of policy and failed driver state |

The implementation lives in [polaris_profile.h](../kernel/polaris_profile.h)
and [polaris_profile.c](../kernel/polaris_profile.c). Native orchestration,
driver reservation, read readiness, surface correlation and MMIO admission share
the same descriptor. Detection matches the full qualified identity, including
revision and subsystem. A PCI device ID or a family label alone cannot authorize
a board. Selected GOP provenance and live resource checks remain mandatory.

The original fixed values remain: CPU framebuffer `0x50000000`, GPU surface
`0xF400000000`, `0x300000` bytes, 1024x768 BGRX, stride1024; BAR5 extent
`0x40000`; pipe0. Vertical writes retain encoded total1132 and control`0x11`,
with zero restoration in the existing order. ASIC register definitions, ABI
virtual addresses, IPC shapes, mechanism capacities and finite attempt counts
remain in their own layers. They are not user-editable profile parameters.
The Ring3 CPU renderer consumes a checked runtime layout;vendor programming
and physical output admission still require the sole fixed profile. Changing
a layout or profile does not authorize a new GPU mode.

Corrupt or unknown descriptors fail closed. Ambiguous MMIO cleanup retains the
registered mappings and pins. Once cleanup closes admission, restoring a pointer
does not reopen it. Existing one-attempt-per-boot restrictions, quarantine and
CPU writer exclusivity remain. CPU teardown does not prove GPU memory is reusable
or that inherited bus-master activity is isolated.

## Extension contracts

Adding another profile requires independently qualified identity, resource,
mode and recovery evidence. The descriptor table is not a permissive family
match, a script interpreter or a substitute for per-operation enforcement.
A future ASIC backend needs its own register semantics, power/reset assumptions,
finite initialization and recovery sequences, and unsupported-operation refusals.
Shared interfaces can carry validated descriptions without assuming that another
AMD generation uses DCE11.2 registers or the same reset domain.

Variable layouts require checked dimensions, pixel format and bytes per pixel,
stride/alignment and overflow-safe byte extents across the producer, GUI,
broker and scanout consumer. CPU physical addresses, GPU virtual addresses,
aperture offsets and CPU mappings must remain distinct types or fields.
A GPU allocation contract must track backing, bounds, ownership, generations,
scanout references and outstanding access. Its release must establish device
quiescence or retain quarantine; unmapping CPU pages alone cannot free it.
There is currently no native VRAM allocation/free path.

[Scanout storage bookkeeping](SCANOUT_MEMORY.md) now provides the bounded offset
allocator, import retention, generation identities, pins and quarantine rules
for a future provider. Host, QEMU and two actual-kernel runs on the original
board passed using synthetic arenas. The unchanged native GUI and recovery
regression also passed; see [the physical record](SCANOUT_MEMORY.md#physical-regression).
No physical provider or native-driver call grants this mechanism an owned VRAM arena.
The existing firmware framebuffer now supplies a permanent imported backing to
Program-managed mappings. CPU leases pin that backing before the first PTE and
remain until verified unmapping, including launch rollback and driver failure.
Read-only backend/rescue aliases are counted; the display lease remains the
writer gate. The permanent device pin cannot be released by CPU cleanup.
See [the backing contract](SCANOUT_MEMORY.md#imported-backing-and-actual-cpu-mappings).

The [memory-resource diagnostic](POLARIS_MEMORY_MAP.md) adds bounded read-only
size and aperture observations for the original board. It validates controller,
CPU-aperture and retained-GOP extents separately. It does not turn observed
capacity into an owned arena or establish complete allocation exclusions. The
matched physical run reports 8 GiB with a 256 MiB CPU-visible aperture and retained
3 MiB GOP extent. Capture/no-retry/reboot and the unchanged native graphics/recovery
regression passed; see [the physical record](POLARIS_MEMORY_MAP.md#physical-qualification).

The [pre-OS exclusion planner](POLARIS_RESERVATION.md) adds bounded VGA/viewport
observations and combines them with checked memory bounds and retained ROM
declarations. Its candidate-offset plan always retains ownership and device
completion blockers. It creates no physical provider or VRAM mapping. Original-board
physical capture and the unchanged graphics/recovery regression passed. The observed
1024x768 viewport yields a 9 MiB conservative low exclusion and an unowned candidate
at offset 16 MiB with extent 240 MiB; all allocation blockers remain. See
[the physical record](POLARIS_RESERVATION.md#physical-qualification).

The checked exclusion policy derives the ATOM1.5 driver access range and excludes
it along with the low-memory and firmware ranges. For the measured declarations
this reserves the aperture's final 32 KiB. The normalized plan retains every
exclusion and mandatory ownership/device-lifetime/scratch blockers. V50 matched
read-only capture, cleanup, shared no-retry, serial control and unassisted readable
reboot passed. The candidate extent is `0x0EFF8000` at offset 16 MiB; this policy
creates no owned arena or allocation and does not prove live placement. Prior
graphics qualification remains attached to V49. See
[the V50 record](POLARIS_RESERVATION.md#v50-driver-access-exclusion-qualification).

Pipeline and mode support require discovery and validation of the active
connector/encoder/CRTC route, supported monitor modes and all timing/clock/link
limits before programming. A mode request needs an independently checked plan,
exclusive ownership and a restoration plan retained before the first mutation.
Automatic DP M samples may vary; observed update mode2 must not be replaced
with an assumed initialization value. EDID or firmware tables provide input,
not permission to program unchecked timings.

Repeated initialization or device reuse requires a new lifecycle contract:
retire old sessions and generation tokens, drain mappings/IRQs/DMA, prove or
reset hardware state, then admit a fresh plan. The existing one-time CPU driver
replacement on unchanged output does not implement device reinitialization.

Independent display initialization is still unimplemented. Its acceptance must
show that programmed scanout no longer depends on firmware-established state.
Using a UEFI bootloader or validated board tables is distinct from relying on
inherited scanout. Cold GPU initialization, changed modes, DP training, HDMI,
GPU hangs and reset/isolation each require their own hardware evidence. Other
AMD generations remain unimplemented.

## Recovery and regression

Firmware framebuffer recovery is valid only while firmware scanout remains
undisrupted and the hardware remains operational. After native retirement,
recovery uses the separately reserved Ring3 rescue and independently retained
state. If restoration fails, serial control and controlled reboot remain the
last-resort path; stale pixels are not a successful rescue.

`test-polaris-native` includes golden profile values, full-identity refusals,
forged descriptor and runtime corruption checks. The same pure profile checks
run inside the actual Ring3 native/rescue kernel suite. MMIO host tests retain
independent literal addresses, values and operation-order assertions, and test
that an invalid profile cannot trigger IO or discard ambiguous cleanup pins.
The vertical audit compiles the profile values and compares them against the
previously reviewed fixed contract. Host/QEMU results cannot substitute for
matched-image physical display, rescue, serial and reboot acceptance.


## Physical profile/runtime regression qualification

The matched profile refactor passed on the original Z390 / RX 570
1002:67DF EF / 1458:2310 / Philips Momentum272M8 DisplayPort target.
All 47 active serial sessions passed. The 96-load read-only capture,
normal GUI launch and healthy CPU driver replacement, active-GUI hang recovery,
visible fresh rescue/reconnection and terminal serial-only cleanup matched the
existing contracts. Fixed vertical override/restoration and all three primary
and all three rescue interruption prefixes also passed. The operator confirmed
readable output and nine unassisted controlled reboots.

Independent trace checks counted 1596 GPU loads,
62 stores and 21 bounded polls, with no replay or
retry. All 27 rootfs files / 21 ELFs remain identical to the accepted parent;
software and physical evidence are sealed separately. Raw serial journals,
command offsets and operator observations are retained; inter-session gaps
and USB byte readback are excluded.

This confirms behavior preservation on the sole original inherited DP profile.
Dynamic memory/layout/mode/pipeline support, independent output initialization,
DP blank/unblank/training, HDMI, GPU reset/isolation and safe device reuse remain
unimplemented. Other AMD generations remain outside the supported scope.


## Profile-specific DP control candidate

The sole profile now retains a `PolarisDpProfile` with the five admitted stream,
FIFO,frontend and update-control originals and exact DIG page. Runtime rescue
state holds96 copied observations independently of both driver processes. A
separate primary/rescue operation gate enforces bounded blank/unblank ordering
and conservative PIT priming. This adds an explicit candidate operation to the
original profile; it expands neither detected variants nor mode/memory grants.

Host and four QEMU regressions pass; physical write/recovery qualification is
pending. See [the candidate contract](AMD_POLARIS_DISPLAY.md#bounded-displayport-blankunblank-candidate).
Independent link initialization, GPU allocation and variable pipelines/modes
remain subsequent work; other AMD generations remain deferred.


## Physical DP candidate refusal and containment


Physical v43 DP bring-up stopped after the first stream-disable store. The
observed word changed from0x10200 to0x100200,including the defined
DP_VID_STREAM_CHANGE_KEEPOUT bit0x100000. The original gate rejected that word;
fresh rescue rejected its first sample and performed zero DP stores. No FIFO,
DIG start,stream-enable or rescue-plane write followed. This is a failed DP
operation qualification,with successful serial-only containment.

The trace contains166 register loads and3 stores (two prior plane-address
stores and one DP disable). The second blank sample was physically read but
rejected before the gate's accepted-read/poll counters advanced. Both attempts
reported incomplete;there was no replay or output publication. Serial shell
control,CPU cleanup,power readiness and one operator-confirmed readable
unassisted controlled reboot passed. Four active sessions/24commands captured
41020RX/272TX bytes;both passive adapter captures were zero bytes. Initial boot
and inter-session gaps were not captured;there was no USB byte readback.

The software seal/image is unchanged. The next candidate must model the named
keepout field and preserve observed stream bits under strict RMW validation;
this record does not establish that the field is read-only or harmless to clear.
Physical DP blank/unblank and every interrupted-write case remain unqualified.
Evidence:`build/rx570-dp-v43/hardware/validation.json`.


## Observed stream-word preservation candidate

V44 corrects the named keepout transition found in the first physical DP run.
It admits only ENABLE,STATUS and CHANGE_KEEPOUT variations around the exact
stream control base;all other unknown bits still refuse. Stream disable and
enable now change only ENABLE in the independently observed known word. Both
the kernel gate and held MMIO boundary enforce that payload;the MMIO witness
is consumed before a store and invalidated when the fresh recovery round arms.
The field is neither declared read-only nor independently set or cleared.

The pinned DCE REG_UPDATE path and register helper preserve unmodified fields.
The updated audit checks ten pinned files and the compiled keepout mask0x100000.
RAM coverage reproduces0x10200->0x100200 and the exact preserved enable word,
unknown-bit and forged/stale-word refusals,all five primary/rescue interruption
prefixes,correct pixels and complete CPU baselines. Host/audit checks and four
matched-image QEMU boots pass,including normal88/88 and deep88/88/611.

Preflight remains the original exact96-value observation. No targets,registers,
mode/link/MN/update controls,framebuffer layouts or operation budgets are added.
The candidate still performs at most five DP stores per round;physical success
and all interrupted-write qualifications remain pending for this new image.
V43's failed operation and successful serial containment/reboot are preserved
separately and are not transferred as a DP operation pass.

Image:`build/rx570-keepout-v44/JA-os.img`
SHA-256:`869da974577222a7273c1a0639a60c4aba689b7d6a0166124ab15c5ad231ca32`
Software evidence:`build/rx570-keepout-v44/validation.json`;hardware journals
remain separate. Independent output initialization/training,GPU allocation,
new modes/monitors/profiles,HDMI,reset/isolation and safe reuse remain open.


## Physical DP blank/unblank and interrupted-write qualification

V44 completed the bounded five-store DP blank/unblank sequence on the original
1002:67DF rev EF / subsystem 1458:2310 board and Philips DP connection. The
primary and a fresh Ring3 rescue both passed readback and frame-progress checks;
the operator confirmed correctly oriented primary and rescue titles and the
inherited-mode verification line. The observed stream word changed from0x10200
to0x100200 during blanking. The enable store preserved that word as0x100201;
subsequent reads returned0x201 and0x10201. This proves the qualified sequence,
without assigning undocumented access semantics to CHANGE_KEEPOUT.

All five primary interruptions after individual write ACKs recovered through the
reserved fresh rescue. All five rescue interruptions after individual write ACKs
left CPU resources drained and the GPU parent quarantined. Kernel-monitor and
Ring3 shell control remained available over COM7,another native attempt was
refused without GPU access,and power readiness passed. All eleven controlled
reboots returned readable JA OS output without boot-menu,reset or power input,
confirmed separately by the operator.

The physical record contains40 active sessions/160 commands and
227632 received/1717 sent bytes,all received bytes assigned
to command spans. The trace contains2395 register loads and124 stores:1802
preflight loads,238 plane-program reads,355 DP reads,34 plane stores and90 DP
stores. There were22 DP rounds (12 complete and10 deliberate interruptions),
31 blank polls,12 DP verification polls,25 waits and17 plane verification polls.
Every complete DP round retained the observed stream word,passed readback and
advanced the frame counter. Deliberate interruption rounds stayed incomplete;
none replayed or published unverified output.

The software seal and image remain unchanged. Host checks,pinned-source audits
and four final-image QEMU runs passed before physical execution. Actual Ring3
RAM fault tests also passed on this board before physical GPU writes. Both
passive boot captures were zero bytes;initial boot/inter-session gaps and USB
byte readback are excluded. Hardware evidence:
`build/rx570-keepout-v44/hardware/validation.json`.

This qualification uses the original operational firmware-established link,
mode and framebuffer backing. GOP remains retired after native write admission;
no in-place GOP recovery is claimed. Independent output initialization,VRAM
allocation,new framebuffers/modes,other boards or monitors,HDMI,hardware GPU
hang/reset recovery,DMA isolation and safe device reuse remain unqualified.


## Checked CPU layout and immutable driver admission

The new checked CPU layout descriptor carries dimensions,stride,RGBX/BGRX
format,backing size and recomputed full-row byte extent. The kernel and each
Ring3 driver validate it independently through one immutable protocol6 layout
admission before vendor operations. Failed acknowledgements block readiness in the kernel vendor brokers;
late changes and retries refuse. The renderer clips text,uses the retained pitch,
and leaves padding/unused backing untouched. Existing physical profile values,
MC/HDP correlation,MMIO targets/store order,budgets and rescue policy are unchanged.

Host checks include42 golden renderer cases,17 production command-loop cases per
role,both kernel consumers with six corrupt/failed layout ACKs each,and218
native controller regressions. Actual Ring3 QEMU tests check layout ACKs,immutable
geometry,correct original-profile pixels,RO failures and full CPU baselines.
All four final-image QEMU boots pass (normal88/88,deep88/88/611).

Candidate:`build/rx570-layout-v45/JA-os.img`
SHA-256:`d6727f351d31899f14b6d5ead1ca400e6201d4e5360c66547a43f17520121473`
Software evidence:`build/rx570-layout-v45/validation.json`. Physical regression is
pending;the earlier accepted DP image/evidence remains unchanged. The only
physical target is still the original RX570/Philips DP profile. Variable CPU
rendering is not variable GPU modesetting. New framebuffer/VRAM allocation,
independent mode/link initialization,other configurations/monitors,HDMI,reset,
DMA isolation and safe device reuse remain open.

See [the layout contract](SCANOUT_LAYOUT.md).


## Checked-layout physical regression

V45 passed the matched-image regression on the original RX570
1002:67DF rev EF / subsystem1458:2310 and Philips DisplayPort connection.
Both Ring3 drivers acknowledged the checked1024x768 BGRX layout,stride1024,
backing/required0x300000 before native admission. Native GUI,healthy primary
CPU-driver replacement,primary hang during an active GUI,fresh rescue and
GUI reconnection produced correctly oriented readable output. Deliberate rescue
failure during the GUI drained CPU owners and retained serial shell control.

DP normal primary/fresh rescue and all five primary write-ACK interruptions
passed;each interrupted primary recovered through a separate rescue process.
All five rescue write-ACK interruptions stayed incomplete,without replay or
unverified output publication. CPU cleanup,device quarantine,COM7 kernel/Ring3
shell control,no-rearm refusal and power readiness passed. The operator
confirmed16 visible checks and12 readable unassisted controlled reboots.

The record contains49 active sessions/205 commands,
264599RX/2182TX bytes and
2508 register loads/128 stores.
Twenty-one captured GUI-notice bytes sit outside response spans and are retained
separately. Initial boot and inter-session gaps were not captured;both passive
logs are zero-byte. No USB byte readback was performed. Host checks,audits and
all four final-image QEMU runs passed before physical execution;the653-file
software seal and all240 source fingerprints matched before documentation updates.
Evidence:`build/rx570-layout-v45/hardware/validation.json`.

Only the original physical profile is qualified. Alternate layouts/formats are
software-tested CPU descriptions. Firmware-established mode,link and GPU backing
remain inherited;GOP stays retired after native admission. New VRAM allocation,
independent output initialization,new modes/boards/monitors,HDMI,hardware GPU-hang
or reset recovery,DMA isolation and safe GPU memory/device reuse remain open.
CPU cleanup does not prove GPU/DMA quiescence.


## Firmware memory declaration inventory

The ROM service now returns a checked memory-declaration report separately from
profile detection and runtime allocation state. It accepts only ATOM 1.5 and the
kernel independently validates units, flags, bounds and derived extents. The exported
board ROM requests 32 KiB of driver scratch but supplies no scratch placement.
This report grants no free-VRAM,arena,allocation or release authority. Owned
backing still requires explicit exclusions and lifetime/quiescence rules.
See [Polaris memory declarations](POLARIS_MEMORY.md).


## Firmware memory physical qualification

The matched memory-inventory image passed the original-board report and native
GUI/replacement/hang/fresh-rescue/reconnect/rescue-exception/serial/reboot
regression. Three ROM reports agree; driver scratch remains an unresolved
32 KiB request. The image and production sources are unchanged.
See [the physical record and limits](POLARIS_MEMORY.md#physical-qualification).

The matched imported-backing image passed the original-board native GUI/primary
replacement/hang/fresh-rescue/reconnect/rescue-exception and serial/reboot checks.
Drained CPU pins tracked the surviving Program mappings; the permanent device
pin remained retained. See [the physical record and limits](SCANOUT_MEMORY.md#imported-backing-physical-qualification).


The retained scanout binding now links the imported backing to the exact
assignment generation and observed CPU/GPU span before writes. Its permanent
child survives CPU cleanup and prevents assignment reuse. Primary and rescue
admission check assigned/quarantined state separately; terminal closure retains
identity and storage. No vendor sequence or physical profile changed. See
[the binding contract and software evidence](SCANOUT_MEMORY.md#retained-scanout-assignment-binding);
matched-image physical graphics/recovery and terminal assignment-child
retention passed on the original board.

See [the retained binding physical record](SCANOUT_MEMORY.md#retained-scanout-binding-physical-qualification).

## Inherited VM configuration inventory

The next original-board diagnostic is [`polaris-vm`](POLARIS_VM.md): a bounded
read-only configuration capture before choosing independent framebuffer storage.
It preserves16 VMID base words and context/aperture controls, with stable CRTC
and memory brackets, exact held RO mappings and the shared one-attempt budget.
No table contents, GPU stores, owned VRAM, completion/free/reuse authority or
independent display initialization is added. Matched original-board capture is recorded below; the previous native GUI/replacement/rescue results remain tied to their
original images. Run `test-polaris-vm` and `test-polaris-mmio` for its host checks.

V53 original-board physical VM inventory passed on 2026-11-30:70 loads, zero stores,
stable memory/CRTC/VM samples, all 16 base words zero, and both sampled context enable
bits clear. Checked CPU cleanup, shared no-retry, readable monitor, COM7 control and
one readable unassisted controlled reboot passed. Three sessions/29 commands
retained 32,090 RX/375 TX bytes; all active receive bytes have exact response spans.
All 1,717 software artifacts/622 source fingerprints matched before evidence-doc
updates. See [the qualified VM inventory](POLARIS_VM.md). No owned VRAM, table
extent/free-space proof, GPU completion/reuse or independent initialization is added.
Previous native GPU write/recovery acceptance remains tied to its original image.

## Inherited engine-state inventory

[`polaris-engine`](POLARIS_ENGINE.md) adds a bounded read-only CP/RLC/SDMA
observation alongside stable memory/VM/CRTC state. Its 86-load shared attempt
budget contains no stores or engine-control grants. Two raw engine samples and
changed-field flags are diagnostic data; they do not prove a complete idle
interval, device completion, VRAM ownership or safe allocation/reuse. The original
physical profile and native/rescue sequences remain unchanged. Matched V54
hardware acceptance passed as recorded in [the engine inventory](POLARIS_ENGINE.md).
Run `test-polaris-engine` and `test-polaris-mmio` for the host checks.

V54 observed both selected engine snapshots at flags `0x7F`, with no changed
fields, then completed checked CPU cleanup and shared no-retry. The same image
passed native GUI, driver replacement, primary software hang, fresh rescue,
GUI reconnection, rescue exception/serial-only containment and two readable
unassisted reboots. This preserves the original profile and imported backing;
no owned memory provider, complete ownership/completion boundary or independent
display initialization is established. Those contracts remain the next gates.

## Staged framebuffer targets

[Staged target descriptions](POLARIS_TARGETS.md) separate variable software
layouts/expected addresses from the original qualified physical target. The
primary and rescue paths retain independent target copies and an immutable
layout ACK; the broker constrains each request to the retained target. The
physical MMIO gate still admits only the original compiled RX570 surface.
Actual Ring3 RAM tests exercise different sizes, padded strides, byte orders
and address words through primary failure and fresh rescue with pixel/guard
oracles and full CPU cleanup. This is preparation for owned framebuffer storage;
it creates no physical allocation, new mode or completion/reuse authority.
V55 software validation passed:23host/13pinned audits/four QEMU;normal89/89,
deep89/89/612. Matched original-board acceptance also passed: the four actual
Ring3 RAM cases, native GUI, primary replacement, active-GUI primary hang/fresh
rescue, GUI reconnection, rescue exception/serial containment and one readable
unassisted reboot. Ten sessions/67 commands used 114 loads and four existing
plane-address stores. See the target contract for the image, exact capture
limits and evidence. Existing physical MMIO gates and admission are unchanged.


## Display surface memory inventory

The bounded [six-pipe surface/cursor inventory](POLARIS_SURFACES.md) records
secondary surfaces and cursor storage alongside primary geometry and stable
memory/CRTC samples. Unsupported enabled layouts remain explicitly unresolved.
This supplies missing inputs for future VRAM exclusions; it does not change the
reservation planner, create a physical allocator or expand native write access.

The [combined memory exclusion plan](POLARIS_MEMORY_PLAN.md) now unions known
pre-OS, firmware, driver-access, primary, secondary and cursor ranges, preserving
their contributing sources. Unresolved ranges suppress its candidate; ownership,
device completion, other-client coverage and separate-capture blockers remain
mandatory. This pure planning object creates no physical arena or GPU access.

The [joint diagnostic inventory](POLARIS_INVENTORY.md) collects the planner's
memory, VM, engine, reservation and surface inputs under shared CRTC brackets.
Its explicit read mode combines existing selectors and read-only leaves. This
reduces the gap between separate captures while preserving every ownership and
completion blocker; matching samples cannot prove an idle interval.

The joint record can be retained after successful decoding and checked MMIO
cleanup, then [exported in checked RAM chunks](POLARIS_INVENTORY.md). Repeating a
chunk query does not consume or reset GPU admission. This addresses diagnostic
transport loss while retaining the original physical profile and allocation
refusals; it adds no engine containment or framebuffer ownership.

The [stopped-plane proposal](POLARIS_STOP.md) uses that checked record to describe
the four unresolved, stopped graphics planes. The original profile owns the
target mask and stopped control value. A separate, unlinked Ring3 CPU model
tests finite stop sequencing and ambiguous partial stores. Power, update,
exclusive ownership, recovery and drain witnesses remain outstanding; there is
no physical stop provider or new MMIO authority.

The [pipe power/update observation](POLARIS_PIPE_STATE.md) adds two bounded
six-pipe samples through the existing read-only leaves. Raw PGFSM/debug codes
and pending-update witnesses are diagnostic inputs for stop development. They
do not clear any stop requirement. Its immutable CRC-checked RAM record can be
exported twice without accessing the GPU again. The original physical profile,
normal driver payloads and the 342-word joint format remain unchanged.
