# Graphics recovery contract

Graphics failure should leave the OS running with an independent diagnostic
path. Recovery has three levels. Each hardware profile must qualify its own
access, DMA, interrupt, reset and output-restoration guarantees.

| Level | Preconditions and behavior | Current implementation |
|---|---|---|
| Firmware framebuffer recovery | Firmware-established scanout is still operational and has not been disrupted. Stop/reap the failed display service, remove its mappings, then reclaim the exclusive framebuffer lease for emergency diagnostics. | Existing GOP service recovery and lease tests; physical environments require their own validation. |
| Native GPU rescue | After native takeover, contain the primary driver, quarantine the device and retained DMA, and revoke its access. A separate minimal Ring3 rescue driver uses fresh, constrained recovery authority to reset/reinitialize a basic diagnostic display. | A default-off same-buffer experiment has observed RX 570/DP explicit-fault and monitor-detected-spin rescue cases; full modeset/reset, repetition and hardware-hang recovery remain unqualified. |
| Serial and controlled reboot | If in-place recovery is unsafe or fails, retain COM1 input/output and independent service progress. Keep unsafe resources quarantined. Offer a controlled reboot when its cleanup/storage contract permits it; firmware may initialize GOP on that boot. | Observed rescue-fault serial/quarantine and controlled platform reset; return to JA OS required operator boot selection. Failed-GPU/bus-hang survival remains unqualified. |

Native rescue programs the device itself. It does **not** invoke GOP after
ExitBootServices, and does not require restarting the kernel when in-place
recovery succeeds. A dead or non-isolated device may make recovery impossible;
never advertise unconditional GPU-failure survival without a qualified access
and isolation model.

## Ownership and preserved metadata

Retain the original GOP byte range, geometry, stride, format/masks, page span,
firmware mode index and optional PCI provenance as boot metadata. Keep it
separate from the active scanout descriptor. Metadata is evidence of the boot
configuration, not proof that those addresses still describe a working output.

Keep these independent as the native backend is added:

- CPU framebuffer writer: kernel, handoff, userspace owner, or reclaim.
- Scanout: firmware-valid, native takeover pending, native active, recovery/
  quarantine, rescue active, or unavailable.
- Device authority and recovery incarnation: owning assignment, mappings,
  IRQ delivery, outstanding submissions and retained/quarantined buffers.

The existing DisplayLeaseState represents the first item only. The framebuffer
now tracks boot scanout as unavailable, firmware-valid, retiring or retired.
A separate active-output descriptor tracks firmware, native, rescue or
quarantined output and a monotonic generation. Its publication and revocation
mechanisms exist; a constrained default-off provider supplies same-buffer
writes and reserved rescue, with observed explicit-fault and monitor-detected-spin cases.
Broader hardware qualification and device isolation remain open. A native
transaction must retire firmware fallback **before granting
authority capable of disturbing scanout**, including a writable mapping,
reset/power/translation operation or the first destructive write, even if the
transaction later fails. Process exit, lease reclamation and timeout cannot
make retired firmware scanout valid again.

Before takeover, stop legacy presentation, stop/reap the firmware display service
and verify removal of its borrowed mapping. Block new GOP mappings and kernel
framebuffer writers before authorizing native access. Preserve reservations and
the cleanup ledger. After takeover, serial diagnostics must not touch the old
GOP aperture. A successful rescue installs its own validated output descriptor
and exclusive writer; it does not silently reactivate the saved GOP descriptor.

## Firmware scanout retirement

The kernel-only display_retire_firmware_scanout() entry refuses handoff, user
and reclaim leases. The caller must first stop/reap the firmware display service
and finish borrowed-mapping teardown through its existing cleanup path. The
lease remains the sole CPU owner record; scanout validity grants no mappings.

Once admitted, retirement permanently closes kernel writer admission, prevents
new GOP borrowed mappings and suppresses terminal rendering. It returns true
only after all admitted kernel writes have drained. A false result can mean
retirement is still draining: inspect framebuffer_scanout_status(), retry
without spinning, and grant no destructive authority until retirement completes.
A suspended writer can finish its admitted primitive; hardware scanout must
remain undisturbed until that writer exits. A multi-row legacy presentation
pins the entire operation, so a new direct lease cannot interleave with it.
The admission critical sections preserve local interrupt state; drawing itself
does not disable interrupts. This synchronization applies to the current UP
profile and needs replacement before SMP.

framebuffer_info() continues to describe the immutable boot resource after
retirement or replacement. framebuffer_output_info() returns only a valid
active descriptor; geometry helpers describe the most recent output and grant
no write access. Neither metadata path is a hardware-readiness proof.
All kernel framebuffer primitives, legacy presentation, direct prepare/commit
and terminal re-enable honor validity. Reinitializing from saved BootInfo is
refused after successful initialization. Reservations and device resources
remain retained. Retirement proves neither IRQ containment nor DMA isolation,
and does not claim that native or rescue output exists.

Normal boot and automatic diagnostics do not retire live output. The explicit
`POLARIS_NATIVE_WRITE=1` monitor experiment calls retirement before its RW
grant. There is no standalone retirement syscall or command. Default builds
keep firmware scanout active; the experimental transaction cannot return to it.

## Active native/rescue descriptor lifecycle

The privileged `framebuffer_native_install()` entry publishes a descriptor
only after firmware retirement, drained kernel writers and a KERNEL CPU lease.
Its caller must independently validate actual operational scanout first. The
constructor performs no hardware operation and accepts no userspace request.
Normal boot and automatic tests do not call it on live output. The explicit same-buffer write experiment publishes only after its register/frame validation.

The first RGB/BGR32 storage profile retains exactly the boot allocation,
mapping/cache attributes, pixel format/masks, dimensions and stride. It cannot substitute
arbitrary physical memory, widen the aperture, allocate other VRAM or advertise
a different mode. A new allocation/layout needs a separate validated storage
contract. Keeping the same buffer does not make expired GOP callable or
reactivate firmware fallback.

Each native/rescue publication has a fresh nonzero identity. Revocation
immediately closes new kernel-writer admission and retains the descriptor and
generation as quarantined. Existing admitted primitives pin that descriptor
until completion; replacement refuses outstanding writers. This API does not
remove Ring3 mappings or establish GPU/DMA quiescence. The provider must stop/
reap the old owner and remove its mapping before reclaiming the CPU lease.

`display_direct_prepare_native()` checks the expected active generation and
uses the existing HANDOFF/USER/RECLAIM lease. Commit rechecks that same identity.
Revocation during handoff prevents commit. A stale revoke cannot affect a fresh
rescue generation. The firmware display-service constructor and legacy
DISPLAY_PRESENT capabilities remain firmware-only after native publication.
Kernel terminal re-enable requires a valid active output; old GOP state remains
permanently retired.

Host fixtures exercise these production paths using simulated framebuffer RAM,
including malformed descriptors, early publication, generation mismatch,
revocation during handoff and active writes, stale replacement requests and
firmware-capability refusal. They establish lifecycle behavior only, not a
native modeset or physical rescue. Native/rescue hardware qualification still
requires the sequence below.

## Native failure and rescue sequence

1. The supervisor detects process failure or a bounded liveness/completion
   timeout independently of the failed driver.
2. The kernel denies new submissions/access, revokes the failed incarnation's
   authority, masks/disarms IRQ delivery and removes CPU mappings. Preserve
   resources whose cleanup has not completed.
3. Quarantine in-flight DMA and its buffers. Failed cleanup or unsupported reset
   leaves them retained. Process death, disabled bus mastering and timeout alone
   do not establish that previously issued physical DMA has stopped.
4. Launch a fresh minimal Ring3 rescue instance with narrow recovery authority.
   It may reuse reviewed display-only backend code through a distinct recovery
   entry and immutable configuration; shared code still has common-mode risks.
   Device-specific reset/reinitialization policy stays outside generic kernel
   policy; a qualified trusted mediator may enforce the necessary reset
   operation. No unrestricted DMA/BAR authority is implied.
5. Use independently validated boot/profile data. Do not trust the primary
   driver's private heap, register cache, command queues, buffers or completion
   reports. Reset scope includes relevant sibling/audio functions and shared
   graphics/compute engines.
6. After a backend-specific proof that old operations cannot touch memory, retire
   old authority and issue fresh normal authority for the rescue scanout. Publish
   its actual mode/buffer geometry and route a usable diagnostic console to it.
7. If rescue faults, hangs, cannot prove safety, or fails output verification,
   keep the device/buffers quarantined, report through serial, and offer reboot.
   Bound rescue attempts and never restart indefinitely against unsafe hardware.

A reset-only rescue capability may need to operate while old DMA is quarantined;
ordinary access and buffer reuse remain prohibited until safety is established.
Fresh authority must not retarget stale capabilities to a replacement driver.

## Acceptance evidence

Firmware recovery and native recovery are separate capabilities. A firmware
service fault/restart test does not establish a native rescue pass.

For a firmware profile, verify metadata retention, exclusive writer handoff,
wrong-owner/concurrent-writer refusal, retained ownership after a service fault,
completed mapping teardown and terminal restoration. Establish that the selected
hardware remains in its firmware scanout configuration.

For a native profile, deliberately fault and hang the primary driver after
modesetting and during presentation. Verify unrelated service progress, serial
input/output throughout, old-access refusal, IRQ containment, retained DMA
lifetimes and bounded rescue success or safe quarantine. Fault/hang the rescue
driver too, exercise failed/unsupported reset, and verify stale-authority refusal.
Do not reuse buffers while an old device operation can still reference them.

A successful native recovery must display usable diagnostic text, accept
diagnostic interaction, and continue running without a kernel restart. Test
DisplayPort and HDMI separately. A failed in-place attempt must preserve serial
access and the controlled-reboot route without claiming a restored display.

See [Display inventory](DISPLAY_PROBE.md) and [Testing](TESTING.md) for the current
read-only hardware handoff and supported checks.

The hardware-free regression target
`make -f Makefile.msys2 test-framebuffer-scanout` links the production
framebuffer, lease and terminal code against host memory and process/IRQ/serial
doubles. It checks idle retirement, preemption during a primitive, retirement
between presentation rows, mapping/handoff refusals, retained metadata, blocked
stale rendering and continued serial/terminal processing. Separate QEMU lease
and service diagnostics check retirement refusal with a real handoff/live Ring3
owner, then exercise the existing firmware-service fault/recovery path.
These checks do not establish physical native recovery.

The [same-buffer experiment](AMD_POLARIS_DISPLAY.md#explicit-same-buffer-write-and-reserved-rescue-experiment)
reserves a distinct rescue process and read-only framebuffer pages before
takeover. It grants no direct GPU authority to either Ring3 entry. A kernel
supervised assignment retains ownership through quarantine; one narrow recovery
round under its existing pins never clears exposure history or reassigns the
device. Fresh text, monitor confirmation and serial continuity must be recorded
separately. Its supported fault set preserves operational inherited timings;
a GPU reset, general hardware-hang survival and IRQ/DMA isolation remain outside
that profile.


Controlled power commands have an explicit CPU-only native cleanup entry.
They stop/reap owners, remove aliases/leaves and revoke the mediator capability
before the ordinary clean-state check. They retain the quarantined device and
exposure history and never initiate another GPU read/write/reset for shutdown.
An incomplete teardown still refuses the controlled transition; no unrelated
object-count or storage invariant is waived.

The [observed RX 570 DisplayPort run](AMD_POLARIS_DISPLAY.md#observed-retained-scanout-rescue-run)
completed the fixed primary and fresh rescue writes, separately confirmed both
diagnostic displays, and reclaimed a readable kernel console without restarting
the kernel. It preserves operational inherited timing and demonstrates one
controlled software-owner fault. It does not exercise GPU reset, a failed GPU/
interconnect, rescue failure, changed modes or repeated recovery. Earlier
host-only lifecycle checks remain separate evidence.

The explicit experiment also has bounded private heartbeat challenges and
acknowledged fault/spin diagnostics for either current driver. A primary
liveness failure selects the reserved rescue; standby or rescue liveness
failure selects headless quarantine without another GPU round. Independent
Ring3 console progress is measured at a diagnostic checkpoint. This monitor
polling mechanism is not yet normal Ring3 supervisor policy, does not run
through arbitrary long monitor commands, and cannot interrupt a stuck GPU
bus transaction. Successful failed-path CPU cleanup revokes its mediator cap
before ordinary power readiness; it never revalidates expired GOP.

The [observed watchdog/rescue-failure run](AMD_POLARIS_DISPLAY.md#observed-watchdog-and-rescue-failure-run)
measured independent Ring3 console work during a primary spin,completed
automatic rescue,and retained serial control/quarantine after a deliberate
rescue #UD without another GPU operation. The controlled platform reset
booted Windows;the operator corrected boot priority before the captured JA OS
USB boot and readable firmware console. This demonstrates the reset request
and operator-assisted return,not unattended boot selection or arbitrary failed
GPU recovery. Earlier explicit-fault results remain distinct evidence.

The second fresh-boot v19 case separately exercised primary terminal #UD ->
automatic rescue,then active rescue SPIN -> heartbeat failure/headless
quarantine. Both independent Ring3 console checkpoints completed. Five
exhausted-state requests were denied with no additional GPU access; serial
and power readiness remained usable. Controlled reboot returned to a readable
JA OS firmware console without operator intervention. This complements the
earlier primary-SPIN/rescue-#UD case; it does not replace its assisted-return
record. See the complementary run in [Polaris display](AMD_POLARIS_DISPLAY.md).

The bounded policy runs continue/rescue/headless decisions in the
existing Ring3 supervisor. Versioned scalar snapshots,monotonic session and
sequence,and stable process/thread identity prevent stale/replacement reuse.
Failed standby wins over primary failure; failed rescue closes output.
The kernel independently enforces stage/writer validity,finite recovery,
revocation and quarantine; policy failure selects safe CPU teardown.
Scheduling is still monitor-driven. This does not yet establish autonomous
normal supervision or new hardware recovery scope.

A physical v20 case separately confirmed Ring3 action2 after primary spin ->
fresh visible blue rescue,and action3 after active-rescue #UD -> headless
quarantine with no further GPU MMIO operation. Independent console checkpoints,
serial control,power readiness and five exhausted-state refusals passed.
Controlled reboot returned unassisted to a readable firmware-backed JA OS
console. This qualifies one retained-mode DP process-failure case,with monitor
scheduling still in the kernel;see [Polaris display](AMD_POLARIS_DISPLAY.md).

The worker candidate moves health scheduling and native command ownership out
of the kernel monitor. Ring3 still chooses the recovery action;one privileged
worker applies finite mechanisms through private ordered IPC. A poisoned
control channel never replays a request or force-kills a callback. Worker stack/
endpoints remain until callback return and proven thread death;status/finish/
power performs the drain. Failed-policy cleanup retains exact process/thread
identity through partial release and cannot stop a replacement. Power checks
retain their existing baseline. Physical off-monitor/policy-failure evidence
is pending;see [Polaris display](AMD_POLARIS_DISPLAY.md).


Physical v21 checks cover delayed primary spin to fresh rescue and rescue
exception to headless serial/shell control while the normal Ring3 shell is
active. Separate fresh native boots cover policy exception and acknowledged
policy spin,each draining CPU resources without further GPU operations and
retaining clean power readiness. Reboot output was captured after every case;
the first return also has operator-confirmed readable output and no intervention.
See [the physical record](AMD_POLARIS_DISPLAY.md#observed-recovery-outside-the-monitor)
for counters,capture limits and preserved host-tool corrections. These cases
retain DP allocation/timing;GPU reset,arbitrary hardware failure,changed
modes and hardware DMA isolation remain unqualified.


The v22 candidate also moves the actual rebind sequence into the protected
primary and fresh rescue process. An independent kernel gate mediates the
existing finite semantic operation set through private IPC, with no raw BAR
or register-offset interface. Output publication requires trusted completion
and exact driver acknowledgment; partial/ambiguous execution fails closed
without replay. The v21 physical observations above remain evidence for that
older image; v22 physical execution/recovery is recorded below.


Physical v22 qualification now covers Ring3-sequenced primary and fresh
rescue execution, delayed primary spin/rescue exception outside the monitor,
and separate policy exception/spin cases. All terminal paths retained normal
shell and serial control and clean power readiness. Three controlled reset
returns have serial captures; the first also has operator-confirmed readable
output with no intervention. The first primary and rescue were separate
PID/incarnation pairs28/23 and29/24. See
[the execution record](AMD_POLARIS_DISPLAY.md#observed-ring3-execution-and-rescue).
The scope remains the retained DP allocation/timing and software-owner faults.


The v23 terminal presentation path allows a normal GUI after explicit
`polaris-finish` has removed the old framebuffer/GPU owners. An exact active
native/rescue generation binds the new display service; GOP remains retired.
Presenter/compositor faults retain the lease until aliases are removed and can
then be followed by a new session on the same valid output. This terminal
handoff does not rearm the consumed hardware experiment or retain a reserved
GPU rescue driver. Descriptor revocation closes kernel admission; stopping and
reaping live mapping owners remains required. See
[normal presentation](AMD_POLARIS_DISPLAY.md#normal-presentation-after-native-owner-cleanup)
for the test and hardware qualification boundary.


Physical v23 testing now covers real normal GUI sessions on primary and fresh
rescue output after terminal native-owner finish. Presenter/compositor exceptions
retained exclusive ownership until cleanup and restored the verified native
console and complete resource baseline. Fresh normal GUI sessions then displayed
serial-entered text, confirmed visually; Escape and two unassisted controlled
reboots passed. This reuses operational retained scanout and does not qualify
new modes, GPU reset or automatic GPU-backend restart. See
[the physical presentation record](AMD_POLARIS_DISPLAY.md#observed-normal-gui-on-native-and-rescue-output).


The supervised GUI candidate separates backend liveness from the CPU writer.
`polaris-present` first downgrades the backend alias to RO, then releases the
lease while preserving its independent heartbeat channel and reserved rescue.
Revocation makes the original GUI control thread run cleanup. The recovery
worker waits for actual GUI ledgers, lease and kernel writers to drain, with
an eight-second CPU admission limit; it performs no competing GUI cleanup or
IPC. Failure to prove that boundary prevents rescue register operations and
retains uncertain resources. A fresh rescue uses the existing one-shot budget;
normal GUI restart on that generation is explicit. See
[the supervised profile](AMD_POLARIS_DISPLAY.md#supervised-gui-candidate) for
scope, tests and physical qualification status.


The supervised profile is now physically qualified for primary spin while a
normal GUI is active, old-GUI ownership drain before reserved rescue, explicit
normal GUI relaunch on generation2, and rescue exception with another GUI active.
Serial shell control survives terminal output loss. The pre-prepare power query
refuses retained kernel objects; controlled reboot runs the graphics cleanup
preparer,checks quiescence and returns to readable firmware output without
intervention. Automatic terminal-ledger drain and general driver/client restart
remain open. This recovers operational retained scanout;hardware reset and
arbitrary GPU hangs remain unqualified. See
[the supervised hardware record](AMD_POLARIS_DISPLAY.md#observed-supervised-gui-and-fresh-rescue).


The v25 terminal CPU-cleanup candidate defers its final capability release until
original GUI/lease/writer-pin drain. Partial teardown and failed final revoke
remain retained. The read-only power query can collect a completed worker without
polling or stopping active/pending graphics. Host104 controller/worker/build
checks and four clean QEMU boots pass;normal88/88,deep88/88/611. The subsequent physical automatic
release/readiness result is recorded below. Capture the new
`TERMINAL CPU DRAIN WAIT` status and terminal capability-release journal;raw
concurrent lines may still interleave. See
[the cleanup candidate](AMD_POLARIS_DISPLAY.md#deferred-terminal-cpu-cleanup-candidate).


Physical v25 acceptance now confirms automatic final capability release after
a GUI-active rescue exception and original-GUI drain. Before any explicit
power_prepare or status collection,the read-only power query reported shutdown/
reboot ready and storage safe. The completed worker was collected;retired GOP
access stayed refused and serial control survived. Ten GUI sessions,six full
baselines and one readable/unassisted controlled reboot passed. Eleven active
sessions preserved71664 RX/890 TX plus1694 initial boot bytes;raw concurrent
journals remain saved. All captures passed with no GPU replay. See
[the automatic cleanup record](AMD_POLARIS_DISPLAY.md#observed-automatic-terminal-cleanup)
for the image,fixed114-load/four-store scope and remaining limits.


The v26 implementation adds explicit `gui reconnect` after loss and complete cleanup
of a native GUI. A consumed ticket pins the lost output; the Ring3 supervisor
admits one fresh GUI only after the kernel proves the exact rescue epoch and
exclusive ownership. It creates fresh client/surface/input identities and does
not restore or replay old state. Run it after rescue is ready; a request is
single-use even if it fails. No new GPU operation or driver restart is implied.
Host122 controller/640 policy cases and GUI ticket gates pass; four clean QEMU
boots pass,normal88/88 and deep88/88/611. QEMU covers real Ring3 command parsing,
policy CONNECT/duplicate refusal and firmware/no-ticket refusal. The subsequent
physical reconnection result is recorded below. See
[the reconnection profile](AMD_POLARIS_DISPLAY.md#explicit-gui-reconnection).


Physical v26 acceptance now confirms normal Ring3 `gui reconnect` after native
GUI loss, complete old-GUI drain and fresh rescue. One CONNECT authorization
created output-generation-2 clients with new app/input/presenter/compositor
identities; visible RECON26 input was confirmed. No manual rescue presenter
handoff, old-state replay or additional GPU operation occurred. Duplicate and
terminal requests were refused. Ten GUI sessions, six complete baselines,
automatic cleanup after rescue failure, pre-prepare power readiness and readable
unassisted reboot passed. Twelve active captures preserve 69153 RX/872 TX bytes;
initial boot was not captured. The unchanged image used 114 loads/four stores.
See [the physical reconnect record](AMD_POLARIS_DISPLAY.md#observed-explicit-gui-reconnection)
for exact identities, byte scopes and remaining hardware limits.


The normal Ring3 shell now offers `gui native` for the first qualified takeover
and GUI launch. One serialized worker request retains existing policy admission,
exact hardware checks, a fresh primary heartbeat and RO handoff before normal
GUI construction. Refusal starts no implicit firmware GUI and preserves the
shell. Existing or exhausted backends cannot be reinitialized through this entry;
normal `gui` and one-use rescue `gui reconnect` remain distinct requests. No GPU
budget, register set or authority changes. Positive hardware acceptance of this
new launch path is now recorded below. See [normal-shell native launch](AMD_POLARIS_DISPLAY.md#native-gui-launch-from-the-normal-shell).


Physical v27 acceptance confirms `gui native` from the normal Ring3 shell without
manual monitor takeover or handoff, visible NATIVE27 input, repeat-launch refusal,
and GUI-active primary failure followed by fresh rescue/`gui reconnect` with
visible RECON27 input. Ten GUI sessions, six complete baselines, automatic final
CPU cleanup after rescue failure, pre-prepare power readiness and readable
unassisted reboot passed. All eleven active serial captures passed; the unchanged
image used 114 loads/four stores with no replay. Captures preserve 69324 RX/849 TX
plus 1694 attributed post-page-table boot bytes; two leading NUL bytes are saved
and excluded. See [the normal-shell launch hardware record](AMD_POLARIS_DISPLAY.md#observed-normal-shell-native-launch)
for identities, byte scopes and remaining limits.


The normal shell adds `gui restart-driver` for one explicit primary CPU process
replacement on an intact RO native scanout after complete GUI drain. Ring3 policy
admits and completes the transaction. The old process must be fully reaped before
a fresh RO primary adopts the retained output; programming/drawing requests are
refused in its new entry. CPU identities change while output generation stays
fixed. No GPU operation or budget rearm occurs, and the reserved rescue remains
available for a later primary fault. Failed or ambiguous replacement retains
quarantine/CPU ledgers and serial access. Physical acceptance is recorded below.
See [the retained restart contract](AMD_POLARIS_DISPLAY.md#retained-primary-driver-restart).


Physical v28 acceptance confirms one normal-shell `gui restart-driver`: primary
PID 27/incarnation 23 became PID 32/incarnation 27 on unchanged output 1,
with fresh GUI identities and visibly readable RSTART28 input. The restart added
no register operation; duplicate and terminal restart refused. The replacement
primary's later GUI-active hang used reserved rescue, followed by one fresh
`gui reconnect` with visible RECON28. Eleven GUI sessions/six complete baselines,
rescue failure/automatic CPU cleanup, pre-prepare power readiness, serial control
and readable unassisted reboot passed. Twelve active captures preserve 72171 RX/
910 TX bytes, plus 1694 attributed passive boot bytes; 133 leading passive bytes
are saved and excluded. Fixed 114 loads/four stores/two polls, without replay.
Initial rescue identity was not journaled; original reservation retention follows
implementation/controller evidence. See [the physical retained-primary restart record](AMD_POLARIS_DISPLAY.md#observed-retained-primary-cpu-driver-restart)
for identities, byte scopes and the healthy CPU-replacement limit. Hardware GPU
reset, arbitrary hangs, changed modes/HDMI and isolation remain open.


`displayrom` inspects the selected RX 570's bounded firmware ROM RAM copy through
an isolated Ring3 service. The v11 boot handoff preserves a dedicated LoaderData
allocation for the boot; only complete copies in reserved RAM map RO/NX. Two
private IPC endpoints are the only capabilities. The diagnostic neither executes
ATOM tables nor accesses a device ROM BAR or GPU registers. Parser refusals leave
the current display path untouched; incomplete CPU teardown retains ownership.
Software host/audit and four QEMU boots pass, including actual 64-page RO/NX,
checksum refusal and resource baselines. Physical board-ROM acceptance is recorded below.
See [firmware ROM connector inventory](AMD_POLARIS_DISPLAY.md#firmware-rom-connector-inventory).


Physical v29 acceptance records a complete 118784-byte firmware RAM copy, accepted
59904-byte first legacy image/ObjectInfo1.3 and four stable CRC32 E2CB542E reports
around native takeover and controlled reboot. The directory contains DP objects
3113/3213/3313 and HDMI-A object310C; active port/encoder/link routing remains
unknown. Native GUI input was visibly correct; four GUI sessions/three complete
baselines, presenter/compositor exception cleanup, serial/power readiness and
readable unassisted reboot passed. Only the original primary transaction used
GPU access:60loads/two stores/one poll. ROM inventory added none. Four active
captures saved40256RX/395TX plus1694 attributed passive boot bytes;seven leading
bytes stay saved/excluded. No actual ROM blob export or new rescue/restart case.
See [physical ROM inventory](AMD_POLARIS_DISPLAY.md#observed-firmware-rom-connector-inventory)
for offsets, provenance, byte scopes and limitations. Native modes/link programming
and hardware reset/isolation remain open.


The ROM routing diagnostic now reports bounded source/destination IDs, I2C/HPD
records and unique GPIO table assignments from retained RAM. It adds no device
operation or recovery authority. A malformed route exports only its status;
accepted directory/peer routes remain available. CPU teardown must complete
before service reuse; the original source allocation remains reserved.
See [firmware routing inventory](AMD_POLARIS_DISPLAY.md#firmware-connector-routing-inventory)
for field encoding, refusal statuses and evidence limits.


Physical v30 kept all four refused ROM routes at status 3 with zero partial
fields across four stable reports; directory reporting and the normal native GUI
remained usable. Actual Ring3 RAM tests, four GUI sessions/three full baselines,
presenter/compositor exception cleanup, serial/power readiness and readable
unassisted reboot passed. Record decoding on the board remains unresolved.
See [physical record refusals](AMD_POLARIS_DISPLAY.md#observed-connector-record-refusals)
for capture scopes and the next bounded RAM-byte diagnostic. No new GPU operation
or successful physical routing/HDMI/reset/isolation claim is made.


A bounded `displayrom-bytes OFFSET COUNT` diagnostic now copies at most 256 bytes
from the exact selected reserved firmware RAM blob. It helps diagnose refused
records without device access or changing the Ring3 decoder/recovery path.
See [the bounded RAM diagnostic](AMD_POLARIS_DISPLAY.md#bounded-firmware-ram-byte-diagnostic).


Physical v31's first ROM byte-window read caused a kernel page fault on an
unmapped reserved-RAM direct alias; no bytes were exported. The PMM-backed
synthetic window tests did not cover that mapping condition. Serial captured
the halt; no retry, GPU transaction or reboot followed. A replacement image
must move source reads into the isolated service's checked RO/NX mapping.
See [the physical window failure](AMD_POLARIS_DISPLAY.md#physical-byte-window-kernel-fault).


The replacement byte diagnostic uses private ROM protocol 3 and the isolated
service's checked RO/NX mapping. The kernel receives up to eight bytes per reply
and performs no ROM-source dereference. A 256-byte window needs at most 32 calls;
failed calls/cleanup clear output and retain cleanup ownership when necessary.
Host protected-page checks and four QEMU runs pass, including actual Ring3 reads
and full CPU baselines. Physical reserved-source capture remains pending after
resetting the halted v31 target. Native/rescue code and GPU budgets are unchanged.
See [the isolated byte-reader repair](AMD_POLARIS_DISPLAY.md#isolated-firmware-byte-reader-repair).


Physical v32 exported the complete firmware RAM copy through the isolated service;
CRC/overlap checks and unassisted controlled reboot pass. Actual-copy host replay
identifies a single-byte terminator refusal;successful routing remains pending.
See [the byte-capture record](AMD_POLARIS_DISPLAY.md#complete-isolated-firmware-byte-capture).


The single-byte ATOM terminator repair enables bounded routing inventory in
host replay of captured firmware bytes. It leaves native/rescue code,supervision
and GPU budgets unchanged. Inventory success does not qualify active link
programming,changed modes,HDMI or GPU reset recovery.


Physical v33 routing qualification passes:four reports/all48 golden fields,
actualRing3 single-byteFF/peer preservation/fullCPUbaselines and unassisted
controlledreboot. No new GPU or GPIO/AUX/I2C/HPD transaction ran.
See [the physical routing record](AMD_POLARIS_DISPLAY.md#physical-terminator-and-routing-qualification).


Direct firmware path and encoder correlation adds read-only inventory with
separate failure status. The matched ROM service uses private protocol 4.
Native, rescue, supervisor and GUI binaries and GPU budgets stay unchanged.
This inventory does not establish active-port state or qualify new mode, link
or reset recovery.


Physical v34 topology qualification passes: four reports match all 64 expected
fields. Actual Ring3 parsing, refusal, peer preservation and complete CPU
resource checks pass, followed by an unassisted controlled reboot. No GPU or
GPIO/AUX/I2C/HPD transaction ran in this pass.
See [the physical topology record](AMD_POLARIS_DISPLAY.md#physical-firmware-path-and-encoder-qualification).


The v35 `polaris-link` candidate observes inherited CRTC/DIG state without
changing scanout. It closes MMIO and removes its hold/capability, then retains
the inherited assignment in quarantine before copied-data Ring3 decoding.
Cleanup failure retains the ledger and disallows reopening. No reset, new native
mode, link training or broader recovery claim follows from a matching report.
The one-attempt capture needs a fresh qualified boot and independent serial
control; serial remains the diagnostic path if the physical experiment stalls.
See [the exact limits](AMD_POLARIS_DISPLAY.md#bounded-read-only-dig-observation).


Physical v35 completed52 ordered read-only DIG/CRTC loads with matching paired
samples and CRTCbrackets;freshRing3 and independent host decoding agree on
CRTC0-FE2-BE2. Checked MMIOcleanup/quarantine,duplicateattemptrefusal,continued
serial/readabledisplay and unassisted controlledreboot pass. No GPUstores/polls
or newnativeprogramming ran;native changedmodes/HDMI/reset/isolation stay open.
See [the physical DIG record](AMD_POLARIS_DISPLAY.md#physical-read-only-dig-qualification).


The v36 timing candidate observes inherited CRTC/DP configuration while preserving
scanout. It shares one admitted attempt with the link command, uses existing
checked RO pages, then closes access and quarantines before copied Ring3 decode.
Any incomplete capture or cleanup stops without replay/reopening. No new reset,
link training, mode change or diagnostic-display restoration is qualified by
these observations. Existing v35 and native/rescue evidence retain their scope.
See [the timing profile](AMD_POLARIS_DISPLAY.md#bounded-inherited-timing-and-dp-stream-observation).


Physical v36 completed80reads and checkedcleanup/quarantine, but its strict
Ring3 report refused the changing automatic M measurement (758D->758B);status3
cleared the tail. The original failed session is retained. Serial/readableoutput
and unassistedreboot pass;no GPUretry/stores/polls/nativeprogramming ran.
See [the timing refusal record](AMD_POLARIS_DISPLAY.md#physical-timing-capture-and-automatic-m-refusal).


The v37 correction changes copied-data interpretation/reporting after hardware
access has closed. It does not expand reads,writes,pages,retries or recovery
operations. Both automatic M samples remain visible;manual/reserved/static changes
still refuse. V36's strict refusal and successful cleanup/serial/reboot evidence
are preserved. New semantic acceptance requires a fresh matched-image capture.
See [automatic M reporting](AMD_POLARIS_DISPLAY.md#automatic-m-sample-reporting).


The physical v37 paired-M timing observation passed: 80 ordered loads, stable
controls, both automatic M samples retained and all nine report words checked
independently. Checked cleanup/quarantine, repeat refusals, serial control,
readable output and unassisted controlled reboot passed. There were no GPU
stores, polls or retries. Native changed-mode and reset programming remain open.
See [the physical timing record](AMD_POLARIS_DISPLAY.md#physical-paired-m-timing-observation).


## Vertical-total preparation and restoration plan

V38 adds explicit `polaris-vertical`: the existing 80 timing reads plus two
MIN/MAX/CONTROL samples, 86 maximum, in existing supervisor RO pages with a
shared once-per-boot attempt. A fresh Ring3 probe emits an 18-word copied primary
and restoration proposal only for a strict inactive-override baseline. There
is no new write executor or hardware recovery qualification. Host, pinned-source
audit, actual Ring3/CPU-baseline and four final-image QEMU checks pass; physical
values and plan acceptance remain pending. See [the detailed preparation
contract](AMD_POLARIS_DISPLAY.md#vertical-total-preparation-and-restoration-plan).


The physical v38 read-only vertical preparation passed: 86 ordered loads,
stable zero MIN/MAX/CONTROL samples and all 18 copied plan words independently
checked. Cleanup/quarantine, all shared repeat refusals, serial/readable output
and unassisted controlled reboot passed. No timing writes or restoration were
executed. See [the physical preparation record](AMD_POLARIS_DISPLAY.md#physical-vertical-total-preparation).


## Fixed vertical-total writes and fresh rescue restoration

V39 adds explicit `polaris-vtotal [fault1|fault2|fault3]`: a fresh checked
86-value preflight, three fixed primary vertical stores and a fresh Ring3
rescue that disables the override and restores the retained zero baseline
before plane rebind. It reuses the existing worker, supervisor, exclusive lease,
quarantine and serial cleanup paths. Normal `gui native` stays address-only.
Host boundary/transport/controller checks, actual Ring3 RAM faults/restoration
and four QEMU boots pass (88/88 normal; 88/88/611 deep). Physical writes and
visible restoration are pending. Use separate fresh boots for prefix faults;
leave COM7 available. Readback/frame progress does not prove effective refresh
rate, full modesetting or GPU reset. See [the bounded write and rescue
contract](AMD_POLARIS_DISPLAY.md#fixed-vertical-total-writes-and-fresh-rescue-restoration).


## Physical fixed vertical writes and fresh rescue qualification

Physical v39 passed on the exact RX 570/Philips DP profile: fixed primary
MIN1132/MAX1132/CONTROL17 writes, automatic fresh rescue after a primary hang,
and separate fresh-boot crashes after each of the three writes. All four fresh
rescues restored CONTROL0/MIN0/MAX0 before plane rebind and produced visibly
readable diagnostic output without a kernel restart. Total888reads/37stores/
13polls;no replay. Independent serial/Ring3 progress, cleanup and ownership
refusals on all four boots, and four unassisted controlled reboots passed. Final firmware prompt
is readable and power ready; COM7 is free. The matched 536-file software record
is unchanged. Effective total/rate, resolution switching, HDMI and GPU reset/
DMA isolation remain unqualified. See [the physical write and restoration
record](AMD_POLARIS_DISPLAY.md#physical-fixed-vertical-writes-and-fresh-rescue-qualification).


## Interrupted rescue restoration and serial-only containment

V40 adds `polaris-vtotal rescue-fault1|rescue-fault2|rescue-fault3`: arm one
rescue exception before takeover, then use the existing primary-failure path.
A distinct protocol5/op13 entry shares the one vertical attempt and independently
caps rescue IO at six reads/N stores, refusing every subsequent operation and
successful completion. The existing headless failure/cleanup path keeps original
GOP retired, retains quarantine and serial control; partial cleanup cannot rearm
GPU access. Stale pixels do not mean rescue succeeded.

Host/controller/transport/worker/audit, actual Ring3 exceptions/RO mappings and
four QEMU boots pass (normal88/88,deep88/88/611). Physical partial-rescue failure,
post-failure Ring3 shell/serial progress and controlled reboot need separate
qualification on the new matched image. See [the interrupted-rescue
contract](AMD_POLARIS_DISPLAY.md#interrupted-rescue-restoration-and-serial-only-containment).


## Physical rescue-driver failure and serial containment qualification

Physical v40 passed three fresh-boot rescue UD2 cases after restoration store
ACK 1, 2 and 3. Each rescue performed six reads and exactly its selected store
prefix, then faulted without readback, plane rebind or output publication.
CPU cleanup retained GPU quarantine and original GOP access stayed retired.
Independent Ring3 shell/COM7 control and three unassisted controlled reboots
passed. Total: 498 reads/21 stores/six polls, no replay; 16 sessions/78 commands,
RX116611/TX1007 plus 1694 attributed passive boot bytes. Initial actual Ring3
RAM/display-probe suites passed once. The 498-file software record is unchanged.
The final firmware prompt is readable and power ready; COM7 is available.
This qualifies containment when the rescue process itself fails under the
inherited DP profile. Full modesetting, effective refresh, HDMI and GPU reset/
isolation remain open. See [the physical rescue-failure record](AMD_POLARIS_DISPLAY.md#physical-rescue-driver-failure-and-serial-containment-qualification).


## DP stream and update-control observation

The matched v41 candidate adds `polaris-stream`:96 read-only dword loads at most,
including two samples of five fixed DP2/FIFO/DIG2/CRTC0 update controls within
existing RO pages. Fresh Ring3 copied decoding,raw unknown-bit diagnostics,
malformed-protocol containment and full CPU baselines pass;all four QEMU runs
pass. No new write,blank/unblank or restoration operation is granted. Physical
new-register capture is pending;v40 failure containment remains sealed separately.
See [the stream observation record](AMD_POLARIS_DISPLAY.md#dp-stream-and-update-control-observation).


## Physical DP stream and update-control qualification

Physical v41 passed one 96-load read-only capture and the copied Ring3 14-word
report. Both stream/FIFO/frontend/update samples matched: stream0x10201,
FIFO0, frontend0x01000000, update lock0 and update mode2; diagnostic flags0.
No GPU stores, polls or retries occurred. CPU cleanup, quarantined-parent
retention, repeat refusal, readable firmware output, COM7 control and one
unassisted controlled reboot passed. Five sessions/21 commands retained
RX35742/TX245; initial boot was not captured while the adapter was unplugged.
The 493-file software record is unchanged. No blank/unblank or changed-mode
write is qualified by this pass. See [the physical stream record](AMD_POLARIS_DISPLAY.md#physical-dp-stream-and-update-control-qualification).


## Validated profile and runtime extraction

The native controller, driver reservations and MMIO admission now share the
sole compiled RX 570 profile, with separate checked runtime observations and
kernel-retained rescue state. Physical support and operation budgets remain
unchanged. Host checks, pinned stream/vertical audits and all four QEMU boots
pass (normal 88/88, deep 88/88 with 611 iterations); all 27 rootfs files,
including 21 ELFs, match the accepted
build. Matched-image hardware regression passed on the original physical target; see below.
See [the profile architecture](AMD_DISPLAY_ARCHITECTURE.md) for trust boundaries,
extension contracts and the distinction between configuration extraction and
implemented mode, memory or lifecycle support.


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


## DP blank/unblank recovery candidate

The explicit original-profile `polaris-dp` path keeps independent kernel-retained
control observations and a fresh reserved Ring3 rescue. After a primary failure,
rescue must first disable the stream,observe status0,then reset/start/clear/prime
and enable before plane rebind. Five primary and five rescue interrupted-store
prefixes are covered by actual Ring3 RAM tests. The kernel denies further IO
after the selected diagnostic ACK,even for a forged completion.

A failed rescue publishes no output,retains quarantine and drains CPU owners
for serial control and controlled reboot. GOP remains retired; live firmware
services are not reentered. Software/QEMU checks pass; matched-image physical
DP qualification is pending. This does not establish GPU-hang/reset recovery.
See [the bounded contract](AMD_POLARIS_DISPLAY.md#bounded-displayport-blankunblank-candidate).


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


## Memory-inventory image recovery regression

The memory-inventory image passed the unchanged original-board native GUI,
healthy primary CPU-driver replacement, active-GUI primary hang, separate reserved
rescue, fresh GUI reconnection and terminal rescue-exception regression. Both
serial shells remained usable after rescue failure; CPU owners drained and a
controlled reboot returned readable output without intervention. This remains
recovery on inherited operational mode/link/backing. CPU cleanup does not prove
GPU/DMA quiescence or safe reuse. See [the physical record](POLARIS_MEMORY.md#physical-qualification).
