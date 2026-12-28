# JCOS diagnostics and hardware validation

JCOS keeps its kernel diagnostic harness in the emergency/development monitor. The normal shell runs in Ring 3. Enter `monitor` from that shell, or use its kernel-owned Escape route, before running the commands below. `usershell` returns to normal userspace interaction.

These instructions describe available checks and their interpretation. They do not record a fresh QEMU or bare-metal test run. Build/image commands are maintained in the [README](../README.md).

`make -f Makefile.msys2 test-serial-update` exercises compressed binary delta
decoding and the UEFI COM1 receiver, including damaged packets, duplicate commits,
slot rollback and interrupted writes. It also checks direct disk-image inputs,
compact baseline snapshots, compatible loader comparison and corrupt-input
rejection. See [developer COM1 updates](SERIAL_UPDATE.md) for the protocol,
provisioning requirements, QEMU runner and physical COM7 acceptance procedure.
The same guide records the 2026-11-30 physical COM7 run: growth beyond 64 MiB,
reboot/hash persistence, rollback, packet retransmission, hash rejection and
slot shrinkage passed; physical power-loss durability was not tested.

## Commands

`displaystorage` reports the checked imported framebuffer's dynamic Program CPU
pins and permanent device pin without GPU access. It is a lifetime observation,
not proof of free VRAM or device completion.

| Command | Behavior |
| --- | --- |
| `test list` | List the diagnostics in this build |
| `test list GROUP` | Filter the list by group |
| `test NAME` | Run one diagnostic and print its structured summary |
| `test NAME cleanup` | Retry a registered retained-cleanup action, when the diagnostic provides one |
| `test all` | Run registry-backed diagnostics, then legacy monitor diagnostics, once each |
| `test all deep` | Run the same suite with configured repetitions for stress-sensitive cases |
| `test all-deep` | Alias for `test all deep` |

Groups are `memory`, `task`, `ipc`, `lifetime`, `userspace`, `scheduling` and `acceptance`. Group selection filters the list; it is not a command to run an entire group.

Test names and repetition settings come from [test_registry.c](../kernel/tests/test_registry.c) and the shell-local registry in [shell.c](../kernel/shell/shell.c). Use the build's `test list` and `TESTS DISCOVERED` result instead of carrying forward a count from an older image. `TEST ITERATIONS` counts top-level harness runs; a test can perform additional internal cycles.

Registry metadata selects whether a diagnostic needs normal live preemption or a deterministic quiesced policy. The harness restores the previous policy afterwards and reports a failure if it cannot. Deep mode uses higher repetition counts for ordering, lifetime, scheduler and recovery paths; it is not a different execution architecture.

## Useful targeted checks

| Area | Diagnostics |
| --- | --- |
| Core lifetime and IPC | `lifetime-ipc-acceptance`, `lifetime-stress`, `wait-order`, `peer-death`, `timeout` |
| Protection and loader | `permission-audit`, `user-protection`, `user-stack-guard`, `elf-malformed`, `elf-reclaim`, `stack-reclaim`, `vmm-reclaim` |
| Runtime and scheduling | `user-runtime`, `user-runtime-block`, `execution-profile`, `scheduler-idle`, `scheduler-idle-exit`, `runtime-preemption` |
| Launch and services | `program-launch`, `program-startup`, `service-incarnation`, `service-robustness`, `service-policy` |
| Console and archive policy | `userspace-shell`, `console-app`, `console-input`, `files-userspace`, `launch-userspace` |
| Graphics | `polaris-native`, `polaris-read-profile`, `device-register-reader`, `display-probe`, `display-lease`, `display-service`, `display-surface` |
| PCI access | `pci-config`, `pci-assignment`, `pci-bar-resource`, `pci-bar-access` |
| IRQ and DMA lifetime | `pci-irq-resource`, `pci-irq-router`, `pci-dma-buffer`, `pci-dma-submission` |
| Device recovery | `pci-device-recovery`, `pci-driver-hostile` |
| USB models/descriptors | `usb-host` |

Prefix any name with `test`, for example `test pci-driver-hostile`. Use `program-launch`, not `program-launcher`.

## Results and cleanup

A normal diagnostic must emit an unindented final `...: PASS` or `...: FAILED`. Returning without one produces `NO FINAL PASS/FAIL RESULT EMITTED`. Passing intermediate steps do not override a failing step.

The harness captures every emitted `...: FAILED` line while a test runs, collapses duplicate failure text from that iteration and prints failed steps with their test name and run number. Capture storage is bounded; the summary reports omitted failure lines if it fills. Expected user-fault diagnostics can be part of a successful containment test: read the final test result and resource checks, not just the fault banner.

For an aggregate run:

1. A failing registry test with a cleanup callback receives an automatic cleanup attempt.
2. If cleanup cannot confirm a safe baseline, or retained/reboot-required state has no cleanup path, the suite aborts and reports the remaining diagnostics as skipped.
3. A failing legacy monitor test aborts the aggregate suite because it has no formal automatic-cleanup contract.
4. A failed diagnostic remains failed even if cleanup succeeds; cleanup only decides whether subsequent tests may safely run.

An individual `test NAME` run does not automatically perform the aggregate suite's cleanup attempt. Follow its retained-state instructions; use `test NAME cleanup` only when a registered action exists. Reboot when the harness requires it. Do not continue from a baseline whose ownership or device state is uncertain.

Compare resource counts to the fixture's captured baseline, including persistent services. Do not hardcode a historical free-frame count. Matching frame totals alone do not establish correct capability, endpoint, process, mapping, IRQ or DMA lifetime.

## Coverage boundaries

### Emulator and automated checks

The QEMU run targets boot an image for interactive testing; they are not an unattended test runner. COM1 remains connected to the launching terminal and a timestamped host log is saved automatically. For physical-machine capture, use [Console capture](CONSOLE_CAPTURE.md). Preserve boot state, per-step outcomes and the final summary.

The default QEMU setup does not add a native xHCI USB keyboard. `test usb-host` checks capability-field decoding, context offsets, speed/EP0 models, completion classification and descriptor parsing. It does not enumerate a physical keyboard or test its disconnect behavior.

Firmware fallback and native rescue have separate acceptance contracts; see [Graphics recovery](GRAPHICS_RECOVERY.md).

Use `displayprobe` for read-only display PCI/GOP inventory and `displayfirmware` for all six copied firmware queries, source indices and raw descriptor prefixes; see [Display inventory](DISPLAY_PROBE.md). The `display-probe` test exercises decoder refusals and preserved configuration/lease state, including fallback on QEMU.

Graphics checks require a valid GOP resource and an allowed mapping. `display-surface` includes bounded surfaces, composition/focus and failure/recovery scenarios. A passing automated input case does not replace manual verification of the physical keyboard route or the interactive `gui` session.

### PCI and DMA checks

The Ring 3 virtual-driver and hostile-driver scenarios use an enumerated PCI function as assignment identity. The mediator performs CPU-side buffer operations and software IRQ signalling; those scenarios do not program the function's BARs/interrupt route or enable physical bus mastering.

`pci-device-recovery` also checks read-only PCIe/FLR discovery and may exercise an already-inert PCI function. If none is available, it can report `NO INERT PCI FUNCTION / DESTRUCTIVE RECOVERY REFUSED` and finish with PASS for the exercised safe path. Read the individual steps: that outcome is not a hardware-reset result, and it is different from a whole test skipped after a suite abort.

The FLR backend's presence, or a virtual DMA-quarantine pass, does not establish physical DMA containment, IOMMU support, IRQ routing or reset behavior for a specific device. Record separate device/platform qualification before making those claims.

### Stress interpretation

A deep-suite pass is evidence for the exercised single-CPU profile and configured interleavings. Repetition does not prove exhaustive race coverage, general SMP correctness, arbitrary device behavior or immunity to hardware failure. Record actual timing/throughput measurements separately from correctness results.

## Hardware verification sequence

For a hardware checkpoint, retain COM1 output whenever practical and record:

1. The exact commit, local changes, build command and SHA-256 hashes of the image and relevant binaries.
2. Motherboard/firmware, CPU, RAM, display adapter/GOP mode, input controller/port and storage devices. Identify emulator runs separately.
3. Keyboard typing and navigation through the intended native input path. For xHCI, follow [USB Host v1](USB_HOST_V1.md).
4. `disks` and `partitions` from the monitor, with the actual discovered devices and GPT layout.
5. `test userspace-shell` and manual shell history, editing, page scroll and line scroll.
6. `test display-lease`, `test display-service`, `test display-surface`, then a manual `gui` session from the userspace shell. Verify focused input and Escape/terminal restoration.
7. `test all`, preserving its entire summary and failed-step list.
8. A reboot to a clean baseline, then `test all deep` with its complete log.
9. Any conditional/refused hardware paths, cleanup retries, retained resources and deviations from the expected configuration.

The automatic suite includes deliberate userspace faults and hostile-driver probes. Their expected containment and exact cleanup results are part of the test; they are not instructions to run the separate kernel `fault` command.

## Terminal behavior

Live output advances in screenfuls to avoid shifting most of the framebuffer on every newline. The 512-line logical scrollback is retained independently of the live viewport.

- **Page Up / Page Down:** move by a page.
- **Ctrl+Page Up / Ctrl+Page Down:** move by one line.
- Ordinary editing/navigation returns to the live viewport.

These controls exist in the kernel monitor and the normal Ring 3 shell. Deep mode suppresses detailed framebuffer drawing during a test while preserving COM1 output and logical scrollback, then refreshes progress/final results. Long logs can exceed scrollback capacity; use serial capture for a complete record.

## Result record

Keep one record per actual run with:

| Field | Record |
| --- | --- |
| Source | Commit, branch/tag if relevant, and local modifications |
| Artifacts | Build command/toolchain and image/EFI/kernel/archive hashes |
| Platform | QEMU version/configuration or exact hardware/firmware |
| Commands | Targeted checks, aggregate mode and manual scenarios |
| Outcomes | Discovered/run/passed/failed tests, iterations, skipped/refused paths and failed stages |
| Lifetime evidence | Baselines, cleanup/retry results, quarantine and any required reboot |
| Limits | What was not exercised or measured |

Keep public release references independent of protocol versions; see [Versioning](VERSIONING.md).

## Firmware scanout access checks

Run `make -f Makefile.msys2 test-framebuffer-scanout` for hardware-free
regressions against the actual framebuffer, display lease and terminal code.
The three fresh-process scenarios cover idle retirement, simulated preemption
inside rendering and retirement during a multi-row presentation. They verify
that retired boot metadata cannot re-enable framebuffer writes, new GOP
mappings or terminal rendering, and that serial/terminal processing continues.

The `display-lease` and `display-service` diagnostics also verify
retirement refusal while a handoff or real Ring3 direct lease exists. They do
not retire the active test display. `displayprobe` reports boot-scanout
validity independently of the writer lease and saved memory bounds. See the
[graphics recovery contract](GRAPHICS_RECOVERY.md) for native-grant ordering and
the limits of these software checks.

The display-service test also runs the userspace Polaris reader/decoder against
fixed synthetic register data, rejects an unsupported model version and repeats
the check in the replacement service after its injected fault.
`make -f Makefile.msys2 test-amd-polaris-display` runs the broader host
negative-input matrix. Neither path reads physical GPU registers; see the
[AMD Polaris backend reference](AMD_POLARIS_DISPLAY.md).

`make -f Makefile.msys2 test-supervisor-wait` exercises the production
supervisor terminal wait with a simulated completion between state observations,
plus already-completed, scheduling-failure and timeout paths. The wait observes
state and schedules under the existing single-CPU interrupt discipline.

`test device-register-reader` exercises the new capability-checked
semantic read syscall from a dedicated Ring3 process. It verifies the Polaris
adapter's thirty-call capture, malformed requests, owner/rights restrictions,
revocation, stale IDs/handles, owner faults and restored resource counts.
All register values come from a kernel-owned RAM bank; the physical profile
constructor remains unavailable. No GPU mapping or register read is performed.

`make -f Makefile.msys2 test-managed-service-wait` runs the same
deterministic terminal-completion boundary regression against the generic
managed-service wait. The existing `test-supervisor-wait` target continues
to cover the supervisor wait.

`make -f Makefile.msys2 test-polaris-mmio` exercises the production
BAR5 planner/mapping lifecycle with hosted hardware/VM doubles and the real
VMM with hosted page-table RAM. It checks complete raw descriptor/audit matching,
D0/decode, all mapping failure positions, rollback/release retries, retained
assignment pins, stale identity and leaf refusals, RAM/alias conflicts and
strict UC PTE encoding/refusal. No mapped MMIO leaf is accessed.

The existing `display-probe` test also checks the strict four-page planner.
The `pci-assignment` test checks sticky inherited bus-master history in the
real assignment implementation, without enabling DMA or resetting hardware.
The physical reader profile remains unavailable. No bare-metal run is needed
to validate these software-only additions; live GPU reads require separate
hardware qualification and independent serial control.

`make -f Makefile.msys2 test-polaris-read-profile` checks finite capture
ordering/budgets/expiry, immutable physical qualification blockers, and the
production PCI observation/report path using hosted hardware facts. In JA OS,
`test polaris-read-profile` runs the deterministic models.

The expanded `device-register-reader` test also exercises the finite
copied-RAM profile through actual Ring3 syscalls. It checks thirty-read
completion, no rearm, wrong-order/all-ones closure and factory bounds. A spinning
partial-capture process leaves an independent Ring3 console service able to
perform new work, then undergoes deadline refusal and bounded forced cleanup.
A fresh process faults after a partial capture. No physical GPU is accessed.

`display-readiness` prints local RX 570 qualification observations and
unresolved blockers using read-only PCI config. It cannot activate hardware.
Keep its output with a future serial capture; COM1 availability reported by
the OS is distinct from verified input/output on another physical computer.
No fresh monitor transcription is required for these software-only tests.


The offline `audit-polaris-registers` target compares the compiled semantic
selectors, offsets and named decoder masks with the exact upstream files and
SHA-256 values in `docs/POLARIS_REGISTER_REVIEW.json`. Supply the separate
source cache through `POLARIS_SOURCE_DIR`. The target downloads nothing and
does not touch a device. Its source/offset/selector/mask/duplicate refusal
checks and decoder host matrix qualify source agreement only.

The binding host suite also covers kernel operation holds: cleanup closes
admission and retains mappings/assignment pins until all holds drain.
Copied/duplicate token storage, stale identities, capacity overflow and
post-close acquisition are refused. Release is tested after owner death and
quarantine. No MMIO leaf is read.

`display-readiness` version 2 explicitly retains a selected-pipe/display-power
blocker: observed PCI D0 does not prove the chosen pipe's power/clock state.
This report change does not alter the version-1 register-read syscall.


The default-off `POLARIS_LIVE_CAPTURE=1` build enables a separate monitor
experiment, `polaris-capture`. It is excluded from automatic tests and boot.
QEMU must refuse its unsupported target before any load. The host MMIO suite
also covers the production forty-six-read controller, 103 failure/refusal cases,
optional global-page cleanup/poisoning, GMC/HDP/GOP correlation arithmetic and
replay of the measured linear-aligned snapshot. No host test accesses MMIO.

For a physical run, establish independent serial command/output control first;
record the exact image and selected profile, raw bytes and last-read journal.
Capture serial counters and a fresh command after the operation. Confirm new
readable monitor output separately. The once-per-boot controller retains the
bus-master-tainted parent quarantine even after CPU mappings and the Ring3
decoder drain. Do not treat its two-second software admission as a hardware
transaction timeout or its observation as native output/reset/recovery.

The Ring3 reader test additionally checks immutable observation-profile
construction, test-profile relabel refusal, oversized selectors without reads,
thirty RAM reads and four-word metadata queries bound to the reader identity.


The framebuffer host suite additionally checks privileged native/rescue output
publication against simulated framebuffer storage: irrevocable GOP retirement,
retained-range/cache/format/geometry constraints, monotonic descriptor identities,
stale generation refusal, revocation during handoff and admitted drawing,
replacement only after draining and lease reclamation, and refusal of legacy
firmware presentation on native output. The simulated provider supplies no real
hardware proof; automatic tests never publish a fictitious native descriptor
over the running QEMU/physical framebuffer.


`make -f Makefile.msys2 test-display-surface-wait` reproduces completion
between the focused-client diagnostic's queue and thread observations. The
wait now observes and schedules under the same UP interrupt discipline as the
supervisor/service waits. Its deterministic cases cover that preemption
boundary, already-dead and scheduled completion, blocked IPC, timeout, scheduler
failure and malformed queue/thread state. It does not lengthen deadlines or
rerun a failed hardware operation.


`make -f Makefile.msys2 test-polaris-plane` exercises the real Ring3
same-surface rebind planner against the independent kernel preview validator:
all six pipes, five-step ordering, 640 individual tag/payload bit corruptions,
stale identities/replay, invalid layouts and 24-bit frame progress/wrap.
The copied-RAM `test device-register-reader` additionally exchanges two
ordered witness samples and the five recipe steps with the real Ring3 process;
missing/repeated witnesses, malformed selectors and invalidated observations
refuse. These tests grant no GPU writes or native output.

Experimental physical capture profile3 adds six update/flip/frame witness reads
to the existing forty-load batch. The eighteen semantic witness offsets stay
within the existing four pipe pages; host guards check every route and refusal.
The source audit now compares108 offsets and44 field/enum/location facts with
nineteen pinned files, including nine deliberate source/probe corruption checks.
Physical qualification of this expanded batch requires a new image boot,
independent serial logging and separate post-capture monitor confirmation.


The plane host suite accepts only stable flip control0 or0x20, tests62 unknown
flip-bit combinations and rejects mode changes in either direction. The real
Ring3 reader diagnostic includes the observed0x20 witness pair and a separate
preservation marker. Pending-mode is copied data; no hardware bit is cleared.

`tools/replay_polaris_plane.py --raw-log path/to/serial.raw.log` runs the
actual discovery/decoder/planner, kernel VRAM correlation and independent
preview using a complete recorded profile3 journal. It refuses partial/changed
samples and invalid flip state. The optional preserved policy sources and
`--expect-refusal` reproduce the original exact-zero preflight. Replay is
a host test and does not demonstrate a physical recipe exchange, new reads,
native output or recovery. Keep the physical refusal and subsequent replay
as separate results.

`test polaris-native` maps private test RAM into distinct actual primary/
rescue Ring3 processes. It checks a supervisor-owned assignment model without
hardware access, refusal of ordinary kernel claim, RO-store fault containment,
spin timeout, independent retained rescue state, stale PID/connection refusal,
allocation-free RW promotion, original launch identity after failure/reap, and
full resource cleanup. Primary and rescue title checks compare every foreground
and background bit against the canonical MSB-first font, including asymmetric
glyphs; a merely present white pixel cannot pass mirrored text.
It never retires or programs the live QEMU/physical display.

`test-polaris-program` exercises the production executor with semantic IO
doubles: complete validation before IO,640 tag/value corruptions, transaction
failures, one HIGH/LOW pair, posted read, post-write frame baseline, bounded
pending drain,24-bit completion wrap and no replay. `test-polaris-native`
exercises actual orchestration with stateful doubles: retirement before writable
authority, exclusive old-owner teardown, one reserved rescue under retained
quarantine, watchdog outcomes and retained failed cleanup. Failed/stopped-service
doubles hide the live PID and clear reaped process storage, matching the real
API; the original lease owner must come from the driver's retained identity. The MMIO/VMM suite
also checks real PTE WRITE-only changes and fixed-store guards.

`POLARIS_NATIVE_WRITE=1` is an independent default-off experiment. QEMU
must refuse the unsupported target before mapping or GPU IO. A physical run
requires a new exact image boot and independent serial control. Test the
RAM-only diagnostics before takeover, then separately confirm primary text,
rescue text and the reclaimed native/rescue console. Keep logs/hashes and
record any controlled refusal. The inherited GOP is permanently retired before
RW authority; old firmware-only diagnostics cannot establish a fallback after
that point.

The native RAM diagnostic now challenges both actual Ring3 roles and exercises
four acknowledged branches: primary/rescue fault and spin. Each measures an
independent Ring3 console portal-write increment and checks the original peer
identity, liveness failure, forced/graceful cleanup and full baseline. The
controller host suite has57 cases, including heartbeat timing, failed standby/
rescue, acknowledged injection, lost ACK/progress and exhausted test budgets.
A separate host harness links the production RPC/progress helpers to test
12 corrupt/failed heartbeat cases and28 malformed/failed diagnostic ACK cases,
plus stale peer/console identities and absent actual work. None accesses a GPU.

Physical watchdog acceptance requires a fresh boot of the exact write image,
correct primary output, `polaris-test primary spin` and independent-progress/
automatic-rescue markers, then a separate visual check of fresh rescue text.
A deliberate active-rescue fault/spin should leave serial control and quarantine
without another GPU transaction. Record clean-state power readiness separately
from actually performing a controlled reboot. Never use these cases to infer
GPU reset, device-hang survival or unrestricted repeated GPU attempts.

The recorded physical watchdog run exercises primary SPIN -> monitor heartbeat
failure -> fresh rescue,then active rescue #UD -> headless quarantine/serial
and clean-state reboot readiness. Ring3 console portal counters advance
1385->1386 and1386->1387 at separate checkpoints. Four GPU stores/114 reads
are recorded,with no extra GPU operation after rescue failure. A controlled
reset booted Windows;operator boot-priority correction preceded the captured
JA OS USB return. Preserve that assistance in the result instead of reporting
an unattended JA OS reboot. The new boot has firmware-valid output and zero
native/watchdog/test counters;no second GPU experiment was started there.

The second fresh-boot v19 case separately exercised primary terminal #UD ->
automatic rescue,then active rescue SPIN -> heartbeat failure/headless
quarantine. Both independent Ring3 console checkpoints completed. Five
exhausted-state requests were denied with no additional GPU access; serial
and power readiness remained usable. Controlled reboot returned to a readable
JA OS firmware console without operator intervention. This complements the
earlier primary-SPIN/rescue-#UD case; it does not replace its assisted-return
record. See the complementary run in [Polaris display](AMD_POLARIS_DISPLAY.md).

`test graphics-policy` covers actual supervisor IPC,ordered sessions,stale
and malformed requests,primary exit/heartbeat recovery,failed-standby priority,
rescue/headless closure and unrelated ping with unchanged resource counts.
`make -f Makefile.msys2 test-graphics-policy` adds production policy/client
host checks; `test-polaris-native` includes75 controller cases. The policy
candidate passed four clean QEMU boots:focused,two-GPU,normal86/86 and deep86/86
with603 iterations. These software checks perform no physical GPU programming
and do not replace the separately observed physical RX570 policy-path case.

The v20 physical case passed three targeted1/1 preflight suites,then primary
spin/Ring3 action2/fresh visible rescue and rescue #UD/Ring3 action3/headless
fallback. Independent console work advanced1385->1386->1387 in two checkpoints.
Five exhausted-state requests were refused with no additional GPU MMIO access.
Unassisted controlled reboot returned to readable firmware output and status0/0/0.
Totals114 GPU loads/four stores,no retries,46866 v20 RX/491 host TX;182 earlier
shutdown bytes are saved separately. This is one monitor-scoped policy run,
without broader modes/HDMI/reset/isolation or autonomous supervision proof.

`test graphics-worker` runs actual periodic IPC work with real Ring3 policy/
driver RAM faults. It checks monitor-independent primary spin/rescue fault,
policy fault/spin,unrelated console work,serialized supervisor clients,exact
failed-policy stop,direct power readiness before replacement,stale cleanup and
full object/page/cap baselines. `test-serial-worker` runs worker retention,
admission and adapter host checks; `test-polaris-native` now has80 cases.
Delayed diagnostic commands require an active Ring3 shell after a fixed
three-second minimum and do not issue a competing worker console RPC.
Four clean QEMU boots PASS:focused,multi,normal87/87/87iterations and deep87/87/607iterations;exact failed-policy stop,power readiness before replacement and replacement immunity PASS.
These are software checks;physical off-monitor/policy-failure acceptance
requires the concrete image and independently captured serial/visual evidence.


Physical v21 qualification passed four preflight suites and three distinct
native cases:primary spin/fresh rescue plus rescue exception;policy exception;
policy spin. Injections occurred with the normal Ring3 shell active,distinct
worker/control identities and completed help commands before/after. Terminal
cases retained serial/power readiness;each ended with captured reboot output.
The first return also has visual/no-intervention confirmation. Physical active
policy replacement remains untested;replacement immunity passed the actual
RAM-only worker suite.

The record contains234 GPU loads/eight store attempts without replay,
98279 received bytes/972 host-transmitted bytes. Original boot and capture
gaps are excluded. A failed host-banner expectation followed successful rescue;
the preserved transcript,CPU-only continuation and separate corrected helper
record this tooling issue. The offline verifier uses the unchanged two-frame
production minimum. See [the physical worker record](AMD_POLARIS_DISPLAY.md#observed-recovery-outside-the-monitor).


The rebind execution candidate adds host target test-polaris-broker. It runs
the real Ring3 sequence against the independent kernel gate, checks2048
request tag/payload corruptions before IO and640 malformed plans, and covers
pending updates, counter wrap, poll exhaustion and bounded no-replay state.
A separate production transport test covers success plus22 malformed,
partial-write, deadline, identity, forged-completion and readiness cases.

The actual test polaris-native now runs the real primary/rescue ELF and
private broker against RAM effectors before draw tests. It checks incomplete
post-write failure, consumed-attempt refusal and retained RO mapping, then
restores the complete resource baseline. The older synchronous executor
remains a host reference and is excluded from the kernel binary.
Four clean QEMU boots PASS: focused, multi, normal87/87 and deep87/87 across607 iterations; actual Ring3 broker completion, partial-failure RO retention/no replay and full baseline checks PASS. Physical v22 execution/recovery is recorded below.


The physical v22 pass completed four preflight suites and three native
cases: primary spin/fresh rescue then rescue exception; policy exception;
policy spin. Actual user sequences completed through the independent kernel
gate before output publication. Normal Ring3 help completed before/after
injected failures, with serial/power readiness and three captured reboot
returns. The first return also has visual/no-intervention confirmation.
No production or image change followed the tested software candidate.

The raw verifier records234 GPU loads/eight stores, no retry, and no GPU IO
after terminal failure. Active RX98944/host TX972, plus1605 partial initial
post-reset boot bytes, give100549 image-scoped received bytes. An additional
131-byte unattributed pre-reset prefix remains saved and excluded. All raw
received bytes total100680; capture gaps are not claimed. See
[the physical Ring3 execution record](AMD_POLARIS_DISPLAY.md#observed-ring3-execution-and-rescue).


The normal-native presentation candidate adds
`python tools/test_native_presentation.py --build-dir build/host-tests`, nine
production-code host launch/lease/cleanup cases using simulated MMIO and IPC.
`test native-presentation` refuses native admission on firmware boots, explicitly
without claiming a positive native run. After real native/rescue validation
and either terminal `polaris-finish` or supervised `polaris-present`,it exercises three GUI launches, application
input, separate composition, presenter/compositor exceptions and complete
resource reclamation on the retained generation. It adds no hardware operation.
Four clean QEMU boots PASS: focused, multi, normal88/88 and deep88/88 across611 iterations; actual firmware GUI/serial input/console restoration and native-admission refusals PASS. The subsequent physical result is recorded below; see
[the candidate profile](AMD_POLARIS_DISPLAY.md#normal-presentation-after-native-owner-cleanup).


Physical v23 acceptance passed two positive native-presentation suites, on
primary generation1 and fresh rescue generation2, after four preflight suites
and a second firmware admission check. Six actual GUI/input/composition and
full-resource-baseline cycles passed, including two presenter and two compositor
exceptions. Two additional normal GUI sessions visibly displayed serial-entered
NATIVE23 and RESCUE23. Escape, shell help, exhausted-attempt refusals, serial and
power readiness passed. Both captured controlled reboots have operator-confirmed
readable/unassisted returns. No GPU register operation followed terminal finish.
See [the physical GUI record](AMD_POLARIS_DISPLAY.md#observed-normal-gui-on-native-and-rescue-output)
for the exact image,174 register loads/six stores and raw-byte/correction scopes.
This tests retained native/rescue presentation, not new modes or hardware reset.


The supervised GUI candidate extends `test-polaris-native` from80 to96 host
controller cases. Sixteen new cases exercise RO backend parking, live GUI
heartbeats, pending rescue, retained GUI/lease/kernel-writer gates, timeout,
policy/rescue/context loss and no extra GPU operation. `test-serial-worker`
checks dispatch and power refusal preserving the active worker. The actual
`test polaris-native` RAM path now verifies an RW-to-RO downgrade before an
actual Ring3 store faults; this is CPU protection evidence, not GPU recovery.
Normal GUI tests also verify the drained query during/after a live session.
Four clean final-image QEMU boots PASS:focused,multi,normal88/88 and deep88/88 across611 iterations. Actual Ring3 RW-to-RO write-protection fault and normal GUI/drained-ledger checks PASS. Subsequent physical supervised GUI evidence is recorded below. The subsequent physical active-GUI result is recorded below; see [the candidate](AMD_POLARIS_DISPLAY.md#supervised-gui-candidate).


An initial v24 focused run exposed the standalone surface-app test wait rejecting
a legal READY task with a completed IPC wait reservation. The original helper
fails a deterministic reproduction. It now uses a coherent UP queue/thread
snapshot,matching the focused-client wait,while preserving the two-second
budget and complete exit/watch/terminal-state requirements. The original failed
image,log and test source are retained separately from final-image qualification.


Physical v24 qualification passed both positive native-presentation suites while
the backend stayed RO and supervised: six actual GUI/input/composition cycles,
six complete baselines,two presenter and two compositor exceptions. Two visual
GUI sessions displayed NATIVE24/RESCUE24. Two further GUI sessions were active
during delayed primary spin and rescue exception. Policy-selected fresh rescue
followed proven old-GUI teardown;final headless output loss retained serial
shell control and refused five exhausted GPU requests. One prepared controlled
reset returned readable and unassisted. The earlier power readiness query
correctly refused retained kernel objects;automatic terminal-ledger drain remains
open. No production/image change or GPU replay was made for host assertion
corrections. See [the exact hardware evidence](AMD_POLARIS_DISPLAY.md#observed-supervised-gui-and-fresh-rescue)
for114 loads/four stores,serial byte scopes and concurrent-journal verification.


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


ROM routing coverage adds 27 malformed/boundary cases and 513 protected routing
prefixes alongside the 513 base-prefix/26-vector tests. Actual Ring3 tests in
`test display-probe` compare twelve golden route words and verify that one bad
route is cleared while its directory and peer survive. The four final-image
QEMU boots pass focused/multi-GPU, normal 88/88 and deep 88/88/611. An initial
stack-guard failure is retained with its image; final runs use the corrected
process-private report storage. Hardware route acceptance remains pending.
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


`test display-probe` now exercises bounded reserved-ROM RAM windows, final-byte
access, short-copy zero tail and zero/oversize/cross-end/overflow/source-change
refusals with cleared output. Four final-image QEMU boots pass focused/multi,
normal88/88 and deep88/88/611; focused command checks cover invalid decimal
arguments and unqualified-source refusal. Physical raw-window capture is pending.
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


Single-byte record regressions cover a peer starting immediately after FF,
exact ObjectInfo end, missing ordinary headers, the64-record budget and a
protected page immediately after the token. The actual Ring3 fixture prints
`ACTUAL SINGLE-BYTE ROM TERMINATOR / NEXT SECTION PRESERVED: PASS` and retains
full CPU baseline checks. All four final-image QEMU boots pass;actual-copy host
replay checks all48 packed route words. Fresh physicalv33 reports are pending.


Physical v33 routing qualification passes:four reports/all48 golden fields,
actualRing3 single-byteFF/peer preservation/fullCPUbaselines and unassisted
controlledreboot. No new GPU or GPIO/AUX/I2C/HPD transaction ran.
See [the physical routing record](AMD_POLARIS_DISPLAY.md#physical-terminator-and-routing-qualification).


The direct firmware topology decoder passes 33 malformed-input and boundary
cases, 513 protected prefixes, 568 byte mutations, and final-byte terminator and
truncated-header checks. The actual Ring3 fixtures report:

- `ACTUAL RING3 DIRECT PATH / ENCODER / LINK AND CAPABILITY CORRELATION: PASS`
- `ACTUAL TOPOLOGY REFUSAL / CLEARED TAIL / CONNECTOR AND PEER PRESERVED: PASS`

Host replay of the captured ROM preserves all 48 route words and matches all
16 new topology words. All four final-image QEMU runs pass. Fresh physical v34
reports remain pending.

The initial normal run passed 87/88 tests; its native RAM reservation failure
and image are retained. After correcting the readiness observation race, all
four checks were rerun on the final image.


Physical v34 topology qualification passes: four reports match all 64 expected
fields. Actual Ring3 parsing, refusal, peer preservation and complete CPU
resource checks pass, followed by an unassisted controlled reboot. No GPU or
GPIO/AUX/I2C/HPD transaction ran in this pass.
See [the physical topology record](AMD_POLARIS_DISPLAY.md#physical-firmware-path-and-encoder-qualification).


The copied DIG decoder is checked with `python tools/test_polaris_link.py` and
`python tools/audit_polaris_link.py --source-dir build/rx570-link-v35/references`
(with the pinned source files present).
Actual Ring3 fixtures in `test display-probe` emit:

- `ACTUAL RING3 COPIED LINK / UNIQUE CRTC-FE-BE / GOLDEN REPORT: PASS`
- `ACTUAL RING3 LINK CHANGED/ALL-ONES / CLEARED REPORT: PASS`
- `ACTUAL LINK DUPLICATE INDEX / PROCESS CLOSED / NO REPLAY: PASS`
- `ACTUAL LINK PROBE / FULL CPU RESOURCE BASELINE / NO GPU IO: PASS`

The focused/two-display/normal88/deep611 final-image runs pass. These CPU tests
use copied fixtures and confer no physical MMIO qualification. `polaris-link`
refuses the unqualified QEMU GPU before assignment or reads. Positive 52-load
capture, exact mapping teardown, quarantine and continued serial/display access
require the matched v35 image on the selected board. The current command has
one admitted attempt per boot and no retry. See
[the profile and limits](AMD_POLARIS_DISPLAY.md#bounded-read-only-dig-observation).


Physical v35 completed52 ordered read-only DIG/CRTC loads with matching paired
samples and CRTCbrackets;freshRing3 and independent host decoding agree on
CRTC0-FE2-BE2. Checked MMIOcleanup/quarantine,duplicateattemptrefusal,continued
serial/readabledisplay and unassisted controlledreboot pass. No GPUstores/polls
or newnativeprogramming ran;native changedmodes/HDMI/reset/isolation stay open.
See [the physical DIG record](AMD_POLARIS_DISPLAY.md#physical-read-only-dig-qualification).


The inherited timing decoder is checked with `python tools/test_polaris_timing.py`
and `python tools/audit_polaris_timing.py --source-dir build/rx570-timing-v36/references`
(with the pinned sources present). Actual Ring3 timing golden/raster independence,
changed/all-ones/geometry refusal, early query/cross-role/duplicate/wide-value
process closure and full CPU baselines extend `test display-probe`. The kernel
registry and suite totals remain unchanged: normal88 and deep611 iterations.
All four final-image QEMU runs pass. Positive physical timing reads/cleanup still
require the matched v36 image; CPU raster fixtures are not physical mode changes.
See [the timing profile](AMD_POLARIS_DISPLAY.md#bounded-inherited-timing-and-dp-stream-observation).


Physical v36 completed80reads and checkedcleanup/quarantine, but its strict
Ring3 report refused the changing automatic M measurement (758D->758B);status3
cleared the tail. The original failed session is retained. Serial/readableoutput
and unassistedreboot pass;no GPUretry/stores/polls/nativeprogramming ran.
See [the timing refusal record](AMD_POLARIS_DISPLAY.md#physical-timing-capture-and-automatic-m-refusal).


The timing version2 tests replay all80 actualv36 register words against nine
independent expected report words. The copied actualfixture contains register
values only. Host and actualRing3 tests refuse manualM/reservedM/N/GEN changes
and a fresh version1 BEGIN;CPU resources return to baseline. The extended audit
checks eight source hashes/14offsets/20facts. All four v37 final-image QEMU runs
pass (normal88/deep611). Positive physical version2 capture remains pending;
the v36 failed semantic session stays failed and sealed.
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


## DP blank/unblank candidate checks

Run `make -f Makefile.msys2 test-polaris-dp`, `test-polaris-native`,
`test-polaris-mmio` and `test-serial-worker`. The DP host suite checks independent
user sequencing/kernel gates,known interrupted prefixes,status/FIFO/prime
ordering,frame wrap,poll exhaustion,request corruption and production broker
identity/deadline/ACK/no-replay boundaries. The native suite runs218 controller
cases; MMIO tests cover the exact added RW leaf and cleanup before releasing pins.

`python tools/audit_polaris_dp.py --source-dir SOURCE_DIR --build-dir OUTPUT_DIR`
checks all eight pinned source hashes,compiled profile/masks/budgets and scoped
write dependencies. The `test polaris-native` kernel test additionally executes
actual Ring3 primary/rescue DP rounds in RAM,including all five UD2 write-ACK
prefixes for each role,RO framebuffer retention,correct pixels and CPU baselines.
It performs no GPU access and does not qualify a physical display.

The candidate image passed focused,multiple-display,normal88/88 and deep88/88
with611iterations QEMU boots. Unsupported GPUs refuse all eleven DP commands
before ownership/MMIO. Physical normal/primary-prefix/rescue-prefix tests,
monitor observations,serial continuity and controlled reboots are pending for
the exact candidate hash; use the separately recorded hardware plan.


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

Candidate:`build/rx570-memory-v46/JA-os.img`
SHA-256:`37b965c7e4f0bb9358b2432182f02a927253df94452c08d25cc224ebb829b36e`

The host ROM suite adds a 4 GiB-relative-offset golden report,ten malformed cases,
defined flags,40-bit boundary checks,320 receiver bit mutations
(309 refused/11 still-valid declarations) and513 protected prefixes. Actual exported
ROM replay reports table 0x9AF8/1.5,zero firmware block and 32 KiB driver scratch;
placement is unresolved. The pinned memory audit checks both source hashes and
the exact layout/units/flag definitions. Existing graphics host regressions and
pinned-source audits passed.

`test display-probe` includes actual Ring3 valid/malformed ROM memory reports,
cleared tails,receiver validation and full CPU baselines. All four final-image QEMU runs passed (normal 88/88; deep 88/88/611).
Results are recorded in `build/rx570-memory-v46/validation.json`. Only `polarisrom.elf` changed
among 21userspace ELFs;the remaining 20,including primary/rescue,are byte-identical
to the accepted parent. No vendor ROM is included in the image.

Matched physical report/RAM tests and the native GUI/replacement/hang/rescue/
reconnect/rescue-exception/serial/reboot regression passed on the original profile. Prior DP interruption acceptance remains evidence for
its original image;this pass adds no DP or memory-allocation qualification.
See [Polaris memory declarations](POLARIS_MEMORY.md).


## Firmware memory physical qualification

The matched memory-inventory image passed the original-board report and native
GUI/replacement/hang/fresh-rescue/reconnect/rescue-exception/serial/reboot
regression. Three ROM reports agree; driver scratch remains an unresolved
32 KiB request. The image and production sources are unchanged.
See [the physical record and limits](POLARIS_MEMORY.md#physical-qualification).


## Scanout memory allocation and lifetime mechanism

The new `test scanout-memory` diagnostic exercises a kernel-only offset allocator
with synthetic arenas. It tests normalized exclusions, alignment and 64-bit
boundaries; imported blocks, stale IDs, copied or malformed ledgers; owner/kind
pin checks, capacity exhaustion, aliased outputs and permanent quarantine. An
independent byte bitmap checks 5,000 allocation/free steps. The mechanism does
not map, touch or release physical storage. There is no physical arena provider.

The test registry now has room for all 65 entries. Final QEMU checks require every
registered name, including the previous final entry, and 89 total diagnostics.
The old image that exposed the capacity limit is retained separately; it is not
the final qualification image. See [the mechanism contract](SCANOUT_MEMORY.md).

Candidate: `build/rx570-memory-life-v47/JA-os.img`
SHA-256: `0a65ab16c3ae7e934dd4fe16d73508ef2c03e619fcd311625f64a35034976108`
Software evidence: `build/rx570-memory-life-v47/validation.json`.
Host regressions and pinned-source audits passed. All four final-image QEMU
runs passed: normal 89/89 and deep 89/89/612, with all 65 registry names retained.
The actual kernel test passed in each boot; no GPU storage was accessed. All 27 rootfs files and 21 userspace
ELFs, including the primary and rescue drivers, remain byte-identical to v46.
Matched physical execution passed on the original board; see
[the capture and scope](SCANOUT_MEMORY.md#physical-regression). No new physical
VRAM allocation, address/mapping grant, GPU programming sequence or reuse is
qualified by the synthetic allocator tests.


## Memory size and aperture capture

`test display-probe` now includes the pure memory-size/controller-span/aperture
decoder contract. The diagnostic registry and total test counts are unchanged.
`tools/test_polaris_memory_map.py` checks that decoder and the production bounded
capture controller with mocked device access. Existing MMIO tests cover the new
RO page and lifetime refusals; `tools/audit_polaris_memory_map.py` checks the
pinned source definitions and units.

The physical `polaris-memory` command is restricted to the original board and
shares the link/timing one-attempt budget. Capture is limited to eight register
loads and grants no VRAM access or allocation. Use a fresh boot after its retained
assignment quarantine before testing native takeover. Matched-image hardware
capture and the unchanged original-board graphics/recovery regression passed.
See [the physical result and read contract](POLARIS_MEMORY_MAP.md#physical-qualification).

Candidate: `build/rx570-memory-map-v48/JA-os.img`
SHA-256: `4e941623f9a761afa758f6238cc5d9587ca544ccf02b677387d154f31fe41254`
Software evidence: `build/rx570-memory-map-v48/validation.json`.

## Pre-OS exclusion and candidate planning

`test display-probe` includes VGA/viewport/ROM exclusion bounds and mandatory
physical-allocation blockers. Test counts and registry entries are unchanged.
The new `tools/test_polaris_reservation.py` tests the production pure planner;
the memory-capture harness adds 100 fresh-process controller cases, and MMIO
tests cover the new RO VGA page, exact routes and ambiguous teardown.
`tools/audit_polaris_reservation.py` verifies pinned source definitions and
separates upstream sizing facts from conservative JA OS policy.

The original-board `polaris-reserve` diagnostic permits at most 24 ordered
register load attempts and no stores. It shares the one-attempt budget with
memory/link capture and requires a fresh boot before native takeover after
quarantine. See [the observation and physical acceptance contract](POLARIS_RESERVATION.md).
Matched-image observation and the unchanged original-board graphics/recovery
regression passed. No physical allocation, UEFI-independent mode or new GPU
profile is admitted. See [the physical record](POLARIS_RESERVATION.md#physical-qualification).

Candidate: `build/rx570-reserve-v49/JA-os.img`
SHA-256: `6f9df4a1634a39b8922059b0f610cd244ee421509fcac59c337009b9f28e5e30`.
Software evidence: `build/rx570-reserve-v49/validation.json`; 19 host suites,
11 pinned-source audits and four QEMU PASS (89/89; 89/89/612). All 27 rootfs
files and 21 userspace ELFs remain byte-identical to v48. The physical
record contains 24 diagnostic loads, mandatory allocation blockers, shared no-retry,
four graphical checks and two unassisted readable reboots.

## Driver access reservation policy

The V50 planner includes the ATOM1.5 framebuffer access area in its exclusion
set. `test display-probe` adds `ATOM1.5 DRIVER ACCESS / THREE EXCLUSIONS / 256
PAGE-ORACLE CASES: PASS`; diagnostic counts and registry entries are unchanged.
The host fixture uses an independent page scan to check the largest aligned gap.
It also checks subtraction underflow, 2 GiB boundary selection, KiB/page rounding,
zero requests and adjacent/overlapping declarations. The pinned reservation
audit checks the source's three placement branches and retained physical blockers.

For the measured board's declarations the final 32 KiB of the 256 MiB aperture
is excluded. The candidate at 16 MiB has extent `0x0EFF8000`, and blockers remain
`0x7`. Physical allocation stays disabled. Matched V50 capture, cleanup, shared
no-retry, serial control and an unassisted readable reboot passed. The actual
kernel passed the new 256 page-oracle cases and synthetic lifetime test. The
driver/presenter payloads and physical write sequences retain their prior
qualification; this pass adds
no new graphics operation to qualify.

Candidate: `build/rx570-scratch-v50/JA-os.img`
SHA-256: `041ea536870bdedc93e2ea89db6dacdb44939dd7b00af101d813e3c1d6b0bcf1`.
Software evidence: `build/rx570-scratch-v50/validation.json`; 19 host suites,
11 pinned audits and four QEMU PASS (89/89; 89/89/612). Physical evidence:
`build/rx570-scratch-v50/hardware/validation.json`; three active sessions,
20 commands, 24 loads and zero stores. Both passive logs are empty; initial
boot and inter-session gaps are excluded. All 1,007 software files and 271 source
fingerprints matched after execution before evidence updates. Prior native
graphics/recovery runs remain on V49; they were not repeated in this pass. See
[the capture and limits](POLARIS_RESERVATION.md#v50-driver-access-exclusion-qualification).

## Imported framebuffer backing lifetimes

`test scanout-memory` covers backing geometry/cache constraints, stale/copied
CPU leases, wrong owners, capacity and retained device pins. `test program-launch`
uses an actual borrowed RAM mapping to check pin acquisition before publication,
retention on an exact-PTE unmap failure, release after verified unmapping, cache
mismatch refusal and pin rollback when the first mapping collides with the ELF.
`test display-service` checks that a running and then faulted Ring3 GOP service
retains its pin until cleanup removes the mapping. Existing registry entries and
top-level test counts are unchanged.

The normal firmware display service and native primary/rescue/presenter mapping
paths supply the checked framebuffer backing. This adds lifetime enforcement to
the retained import; it does not allocate new VRAM, change GPU register sequences
or establish safe GPU/device reuse. See [the contract](SCANOUT_MEMORY.md#imported-backing-and-actual-cpu-mappings).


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

The physical record covers 10 sessions/65 commands, four readable graphical
checks and one readable unassisted reboot. Drained CPU pin counts were 0/2/1/0,
with the device pin retained at 1. Active-GUI pin counts were not directly sampled.
See [the physical record](SCANOUT_MEMORY.md#imported-backing-physical-qualification).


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

Run the new host contract with `make -f Makefile.msys2 test-scanout-binding`.
The test uses synthetic addresses and deliberately retained metadata in a host
process; it creates no physical allocations or kernel test cleanup escape hatch.

V52 matched-image native/replacement/active-GUI hang/fresh-rescue/reconnect/
rescue-exception/serial and unassisted readable reboot passed. The exact binding
survived terminal CPU teardown with one permanent assignment child. See
[the physical record and limits](SCANOUT_MEMORY.md#retained-scanout-binding-physical-qualification).

## Inherited VM configuration inventory

The next original-board diagnostic is [`polaris-vm`](POLARIS_VM.md): a bounded
read-only configuration capture before choosing independent framebuffer storage.
It preserves16 VMID base words and context/aperture controls, with stable CRTC
and memory brackets, exact held RO mappings and the shared one-attempt budget.
No table contents, GPU stores, owned VRAM, completion/free/reuse authority or
independent display initialization is added. Matched original-board capture is recorded below; the previous native GUI/replacement/rescue results remain tied to their
original images. Run `test-polaris-vm` and `test-polaris-mmio` for its host checks.

V53 software validation (2026-11-30):22 host suites,12 pinned-source audits and
four final-image QEMU runs passed;normal89/89,deep89/89 over612 iterations.
All27 rootfs files and21 userspace ELFs match V52;boot ABI11 and native/ROM
private protocols remain unchanged. Software evidence is retained in
`build/rx570-vm-v53/validation.json`. Matched original-board physical capture is recorded below;software checks alone
do not qualify live VM register reads.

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
hardware acceptance passed as recorded below. Run `test-polaris-engine` and
`test-polaris-mmio` for the host checks.

V54 software validation (2026-11-30): 23 host suites, 13 pinned-source audits and
four final-image QEMU runs passed; normal 89/89, deep 89/89 over 612 iterations.
All 65 registry entries remain present. All 27 rootfs files and 21 userspace ELFs
match V53;loader code and boot 11/native 6/ROM 5 ABIs are unchanged. Evidence:
`build/rx570-engine-v54/validation.json`.

V54 original-board physical acceptance passed on 2026-11-30. Engine capture
completed 86 loads/zero stores; both engine snapshots were identical with
flags `0x7F`, stable memory/VM/CRTC brackets and checked CPU cleanup. Shared
no-retry, assignment quarantine, readable monitor and COM7 control passed.
After reboot the same image passed native GUI, healthy driver replacement,
active-GUI primary hang/fresh rescue, GUI reconnection and active-GUI rescue
exception with serial-only containment and automatic terminal CPU drain.
The operator confirmed four graphical checks and two readable unassisted reboots.

Evidence: `build/rx570-engine-v54/hardware/validation.json` and
`session-summary.json`;13 sessions/95 commands,93,100 RX/1,151 TX bytes,
200 register loads/four existing plane-address stores. Ten captured GUI-notice
bytes are outside response spans;passive kernel boot capture is1,816 bytes.
Full initial loader/boot,inter-session gaps and USB image readback are excluded.
All1,732 software artifacts/631 source fingerprints matched after physical
execution before five public evidence updates;626 other source inputs unchanged.
Boot11/native6/ROM5 and production code/register authority are unchanged.
The final monitor is fresh stage0,power ready,CPU pins0/device pin1;COM7free.
This qualifies selected observations and software-driver recovery on the original
inherited setup. Engine stop/completion,owned VRAM,hardware GPU reset/hang
recovery and UEFI-independent output initialization remain unqualified.

## Variable framebuffer target regression

[Staged targets](POLARIS_TARGETS.md) extend the existing profile/driver/broker/
plane/layout host suites and `test polaris-native`. Four real Ring3 primary/
rescue RAM cases vary geometry, pitch, byte order, backing extent and expected
40-bit address. Counter-only effectors exercise the real bounded conversation;
an independent pixel oracle checks clipped text, colors, padding, spare backing
and guards. Primary fault/teardown must preserve the reserved rescue mapping;
both CPU teardowns must precede RAM release and restore all resource baselines.

The staged gate remains separate from the original fixed-address entry, and
the physical MMIO gate is unchanged. Target/mapping mismatches fail before
service launch; transport mismatches consume the attempt before effectors.
The existing test registry and packet ABI stay unchanged. V55 software passed
23host/13pinned audits/four QEMU runs,normal89/89 and deep89/89/612,with the
new actual Ring3 RAM-target markers required in every run. All65 registry
entries remain present;24/27 rootfs files and18/21ELFs matchV54. Only the
primary,rescue and register-probe ELFs changed;all ELFs/kernel are relocation-free.
Loader code,boot11/native6/ROM5 and physical MMIO admission are unchanged.
Image SHA-256:84772bc4a97297329942b4d9274779bfbc9e2737ef33354f9e1e05affcf5612e.
Evidence:build/rx570-target-v55/validation.json. The first kernel link exposed
compiler-emitted libc copies for aggregate assignments;explicit freestanding
copies fixed the link before the validated final image and four QEMU runs.
Matched original-board acceptance passed on 2026-11-30. The four actual Ring3
RAM targets passed on the Z390, including fault/rescue, pixel/padding/guards
and full CPU resource restoration. Native GUI, healthy primary replacement,
active-GUI primary hang/fresh rescue, GUI reconnection, rescue exception/serial
containment, terminal CPU drain and a readable unassisted reboot passed.
The operator confirmed NATIVE55, RSTART55, the blue rescue banner and RECON55.
Evidence: `build/rx570-target-v55/hardware/validation.json`.

Ten active sessions/67 commands captured 68,809 RX/785 TX bytes, with exact
command spans; 13 additional captured GUI-notice bytes are identified separately.
Passive boot capture contains 1,877 RX/zero TX bytes. Full initial loader output,
inter-session gaps and USB image readback are excluded. Physical execution used
114 register loads/four existing plane-address stores; the RAM-target cases used
no GPU operations. All 1,762 software artifacts/634 source fingerprints matched
after physical execution before four public evidence updates; the other 630
source inputs remain unchanged. Code, register authority and boot11/native6/ROM5
are unchanged. The final state is a fresh firmware monitor, stage0, power ready,
CPU pins0/permanent device pin1; COM7 is free. These RAM tests do not qualify
owned VRAM, new physical modes, hardware GPU reset/hang recovery, DMA isolation
or device completion/reuse. Prior DP/vertical fault matrices were not repeated
in this pass and retain their original image scope.


## Independent owned backing regression

The owned-backing cases run in `test scanout-memory` and its existing host suite.
The actual `test polaris-native` retains the four V55 shared-buffer cases and
adds four independently allocated primary/rescue pairs. Required checks include
full read-only mapping bounds, separate physical storage and expected addresses,
complete pixel/padding/guard oracles, primary exception, failed exact CPU unmap
with retained pin, fresh rescue, device-pin release refusal and stale-generation
refusal when metadata/range is reused. Every CPU allocation and resource count
must return to baseline. Counter-only device retirement is a test input, not
physical GPU completion evidence.

V56 software passed 23 host suites, 13 pinned-source audits and all four QEMU
configurations, normal 89/89 and deep 89/89/612. Both old shared-target and new
independent owned-buffer markers are required in every run; all 65 registry
entries remain present. The initial focused harness retained a 38400 assertion;
correcting it to 115200 and rerunning focused produced PASS without changing
the image. All 27 payload files/21 userspace ELFs match the installed baseline.
Evidence: `build/rx570-buffers-v56/validation.json`. Matched original-board
serial-update/graphics/recovery acceptance passed on 2026-11-30. Serial uses
115200 8N1 with no flow control. The updater installs compatible kernel/rootfs
payloads during reboot; retain the exact installed baseline, verify the selected
canonical bundle hash after installation, and only then advance that baseline.
Local QEMU provisioning images and canonical installed bundle hashes are distinct.
The current imported GPU binding must reject owned backing before any assignment
child or output publication; physical VRAM allocation remains unavailable.

Hardware evidence: `build/rx570-buffers-v56/hardware/validation.json`. The
496,467-byte delta committed and booted; a separate loader boot verified the
persisted canonical bundle hash before advancing `installed.jbase`. The old
snapshot remains preserved. Sixteen DATA retransmissions recovered without
an error reply; their cause is not established. An initial host-wrapper logging
error occurred before any HELLO or update data reached the target; its original
logs and an annotation distinguishing logged from transmitted bytes are retained.

All four independent Ring3 RAM pairs passed on the Z390. The unchanged physical
native GUI, healthy replacement, active-GUI primary hang/fresh rescue, GUI
reconnection and active-GUI rescue exception passed. Serial control survived,
terminal CPU cleanup completed automatically and further restart/reconnection
was refused. The operator confirmed four graphical checks and one readable
unassisted reboot. Final state: fresh firmware monitor, stage 0, power ready,
CPU pins 0/permanent device pin 1; COM7 released.

Ten graphics sessions contain 67 requests, 70,051 RX/785 TX bytes and exact
response spans covering all captured bytes. One request was a harmless redundant
`monitor` command after the updater had already entered the kernel monitor;
its unknown-command response is retained. Physical execution used 120 loads
and four existing plane-address stores: primary 46 preflight/20 programming
reads over two polls; rescue 40/14 over one poll. Polling stayed within the
unchanged 64-poll budget. No DP or timing operations were repeated. Updater
sessions are recorded separately; inter-session gaps and USB byte readback
are excluded. All 1,759 sealed software files and 654 source fingerprints
matched before three public evidence updates; the other 651 inputs, production
code, GPU authority, boot11/native6/ROM5 and payloads remain unchanged. Prior
DP/vertical fault matrices retain their original image scope. RAM backing and
software fault tests do not qualify physical VRAM ownership, buffer switching,
device completion, hardware GPU reset/hang recovery or independent output setup.

## Staged current-to-destination switching

`test-polaris-broker` now exercises distinct current and destination addresses
through the production Ring3 sequence, gate and transport. Four address pairs
cover high and low words, pending updates, frame wrapping and the unchanged
64-poll limit. Sixty-four injected I/O failures and 8,192 request corruptions
verify that ambiguous operations consume admission and cannot replay. Qualified
physical targets and zero, equal, unaligned or out-of-range source addresses
refuse the staged broker entry before IPC or I/O. The original rebind remains
covered by its existing success and refusal cases.

`test polaris-native` runs actual Ring3 primary/rescue processes against one
shared address model for each of four independently backed RAM pairs. It
requires current-to-primary-to-rescue transitions, a wrong-source refusal
before stores, full image and guard checks and CPU resource restoration. The
destination device pin precedes programming; source pins survive successful
rescue and release only after explicit modeled retirement. Retained primary
adoption rejects the additive switch operation. No GPU accesses this RAM, and
no physical MMIO gate, profile or device-completion authority is expanded.


V57 software validation passed: 23 host suites, 13 pinned-source audits and four
final-image QEMU configurations (normal 89/89; deep 89/89 over 612 iterations).
All 65 registry entries remain present. Every configuration observed the actual
Ring3 distinct-address RAM transitions and wrong-current refusal. The initial
concurrent deep boot lost its monitor command after a shell transaction failure,
before graphics tests; its raw capture is retained. An isolated deep run passed
on the unchanged image. The cause of that initial shell failure is unresolved.
Only primary/rescue ELFs changed: 25/27 rootfs files and 19/21 user ELFs match
the installed base; all kernel/user ELFs are relocation-free. Loader compatibility,
boot11/native6/ROM5 and the physical MMIO/profile/binding remain unchanged.
Evidence: `build/rx570-switch-v57/validation.json`. Compatible serial installation
and matched original-board graphics/recovery acceptance are pending. The
453,200-byte update targets canonical bundle SHA-256
`e71055fbbaae8ad931ab68bb19c6cb5e3a31cb7fa2869727d77447205fffbae5`.
The local QEMU image is a separate artifact; no USB reflash is needed.

V57 physical acceptance passed on 2026-12-01 for the original RX570/Z390/Philips
DisplayPort configuration. The distinct-address Ring3 RAM cases and wrong-source
refusal passed alongside the existing fixed-buffer GUI/replacement/active-GUI
hang/rescue/reconnect/rescue-exception path. Serial control survived, terminal
CPU owners drained automatically and an unassisted reboot restored a readable
prompt. Four graphical checks were confirmed by the operator. No physical
address switch was attempted; SWITCH still has only RAM-model callers.

The 453,200-byte update committed and booted through COM7 at 115200 8N1. A second
loader boot verified the persisted target hash before advancing the host base;
the V56 baseline remains preserved. Six DATA retransmissions recovered, with no
error replies; their cause remains unresolved. Updater sessions are separate
from the ten graphics sessions/66 requests: 70,109 RX/777 TX bytes, all accounted
by exact response spans, 120 register loads and four existing plane stores.
Primary needed two polls and rescue one, within the unchanged 64-poll limit.
All 1,765 sealed software files/654 source fingerprints matched before two public
evidence updates; 652 other source inputs, production code, payloads, review
facts and ABIs are unchanged. The earlier concurrent QEMU shell failure remains
recorded separately; the isolated unchanged-image deep suite passed. Prior
DP/vertical fault matrices retain their original image scope. Final monitor is
stage 0, power ready, CPU pins 0/device pin 1; COM7 released. Inter-session gaps,
USB byte readback, physical VRAM allocation/address switching/completion,
hardware reset/DMA isolation and UEFI-independent initialization remain outside
this result. Evidence: `build/rx570-switch-v57/hardware/validation.json`.


## Display memory-user inventory

`test-polaris-surfaces` checks all six primary/secondary/cursor routes, stable
samples, bounded ranges and unresolved active layouts. The production capture
controller runs 723 fresh-process CPU cases covering all 272 failed-load and
all-ones positions, 130 changed sample words, CRTC brackets, cleanup failures
and shared no retry. `test-polaris-mmio` checks all 126 semantic selector routes,
17 admission/identity/PTE refusals and held cleanup with no new mapping or store.
The pinned audit compares all selectors with DCE11.2 definitions and checks the
conservative cursor bound. The decoder cases also run in `test display-probe`.
See [the capture contract](POLARIS_SURFACES.md).

Neither host doubles nor QEMU qualify positive GPU access. Physical acceptance
needs the exact image, independent serial capture, checked cleanup, readable
monitor confirmation and controlled reboot. Prior native write/recovery results
retain their original image scope.


## V58 surface inventory hardware evidence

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

V59 adds `test-polaris-surface-record` and the kernel display-probe retained
snapshot test. Production C/Python CRC agreement,corruption/alias/replay refusal,
RAM-only chunk queries,loss/truncation/bitflip/identity/duplicate recovery,
bounded retries,metadata drift,no replacement and fragmented TCP passed. All
25 host suites,14 source audits and four QEMU configurations passed (normal89/89;
deep89/89/612). Original physical capture/export/cleanup/reboot acceptance pending.
Software evidence:`build/rx570-record-v59/validation.json`.

V59 physical acceptance passed: compatible serial install and independent persisted
status; production record test and actual Ring3 RAM regression; one 272-load/zero-store
capture; two identical CRC-checked 1,088-byte RAM exports matching the complete raw
ledger; no replay; CPU cleanup/serial control and record absence after a readable
unassisted reboot. The initial concurrent deep QEMU run timed out; an isolated unchanged-image rerun
passed. Cause and general repeatability remain unresolved. No native physical
write matrix was repeated. V58 evidence and
its unexplained decoded-text gap remain preserved. Evidence:
`build/rx570-record-v59/hardware/validation.json`.

V60 adds `test-polaris-memory-plan` and the display-probe exclusion-union check.
All 21 sources, merged provenance, page rounding, outside-aperture ranges,
unresolved surfaces, changed engine samples, alias refusal and 32 independent
page oracles pass. Archival V50/V54/V59/ROM replay gives blockers 0x3F, unresolved
pipes 0x3C and no candidate; these separate boots do not establish live ownership.
All 26 host suites, 14 audits and four QEMU configurations passed (normal 89/89;
deep 89/89 with 612 iterations). No new GPU access or physical provider is added.
Software evidence: `build/rx570-plan-v60/validation.json`.

V60 original-board RAM acceptance passed after serial installation and independent
persisted status verification: the combined exclusion test, existing ROM, Program,
display and native/rescue RAM regressions, CPU cleanup, serial diagnostics and a
readable unassisted reboot. No new GPU MMIO reads or stores were performed, and
the physical write matrix was not repeated. Archival replay across separate boots
still grants no live ownership. Evidence: `build/rx570-plan-v60/hardware/validation.json`.

V61 adds `test-polaris-inventory` and the joint inventory check in
`test display-probe`: 342 selectors, 1,027 collector failure boundaries, 720
fresh-process production-controller cases and 128 combined-mode surface/VGA
routes. All 27 host suites, 15 pinned audits and four QEMU runs passed (normal
89/89; deep 89/89 with 612 iterations). The new command refuses unqualified QEMU
GPUs and malformed arguments before IO. Existing payloads and ABIs are unchanged.
Matched physical capture is pending. Two initial final-image focused/multi commands
timed out in existing native fault tests; unchanged-image isolated repetitions
passed. Cause and repeatability remain unresolved; failures are preserved in
`initial-final-image-timeouts`. No timeout/race fix is claimed. Initial harness link failures and rejected
test callback relocations are preserved in the software evidence; V59 timeout
evidence retains its original scope. Evidence: `build/rx570-inventory-v61/validation.json`.

V61 original-board acceptance passed: one joint342-load/zero-store capture and
checked cleanup; 335 complete raw words plus seven explicitly reconstructed equal-pair words saved to a CRC-checked 1,368-byte binary; exact production
decoder replay against the captured ROM; shared no-retry; RAM regressions; serial
control and readable unassisted reboot. All ownership/completion/client/scratch
blockers remain. Evidence: `build/rx570-inventory-v61/hardware/validation.json`.

V62 adds immutable joint RAM record/export checks to `test-polaris-inventory`
and `test display-probe`:22chunks including the six-word tail,342 single-word
corruptions,12 damaged-transfer cases,fragmented TCP and bounded RAM-only retries.
All720 controller cases now check publish-after-cleanup and empty-on-failure;
the default build links no GPU/assignment symbols and refuses all data queries.
All27 host suites,15pinned audits and four QEMU configurations passed(normal89/89;
deep89/89/612). Native gates/payloads/ABIs are unchanged. Matched physical RAM
retrieval is pending. V61 raw loss/reconstruction and initial QEMU timeouts retain
their original scope;no transport or timeout fix is claimed. Evidence:
`build/rx570-inventory-data-v62/validation.json`.

V62 physical acceptance passed:one342-load/zero-store capture,checked cleanup,
two identical1368-byte RAM exports(all342words,no reconstruction),one deliberately
host-masked tail response recovered with a RAM-only retry,exact production replay,
shared no-retry,RAM regressions and readable unassisted reboot. Record empty after
reboot;COM7released. Original native/DP/vertical physical write matrices were not
repeated. V61 transport-loss and native fault-test timeout findings retain their
original scope. Evidence:`build/rx570-inventory-data-v62/hardware/validation.json`.


V63 adds `test-polaris-stop`: a kernel proposal from the complete joint record
and an unlinked Ring3 CPU sequencing model for four stopped graphics planes.
Tests cover 372 simulated-read failure/changed/all-ones boundaries, 377 admission
failures, errors before/after each of four zero stores, all update-bit positions,
active configuration changes, output aliases and consumed-state replay refusal.
The existing V62 binary/ROM replay produces mask `0x3c` and retains blockers
`0x3f`; update witnesses in that replay are synthetic. `test display-probe`
includes the new kernel proposal test. There is no physical stop provider or
new GPU access. See [the contract](POLARIS_STOP.md) and
`build/rx570-stop-plan-v63/validation.json` for final validation results.


V63 validation passed: 28 host suites, 16 pinned-source audits and four final-image
QEMU configurations (normal: 89/89; deep: 89/89 with 612 iterations). All 27 payload
files, including 21 userspace executables, and the existing physical paths match V62, apart
from the added profile description and kernel proposal/model test. The stop
model compiles for the freestanding target with no runtime helpers and remains
absent from all normal executables. The initial new-fixture link failure and
model-schema test failure are preserved in the software execution notes.

Original-board CPU acceptance passed on 2026-12-02 after serial installation and
independent persisted-hash verification: the kernel proposal fixtures, existing
Program/display/native-rescue RAM regressions, CPU cleanup, serial control and a
readable unassisted reboot. Two kernel sessions used 21 requests,
34951 RX/299 TX bytes, zero GPU control-register loads
or stores. Ordinary console framebuffer writes continue. Canonical installed
bundle: `820b0a17457e4c5f47a00d525ad03ca87721ee5c5b478a51e498580978189de5`.
This tests CPU behavior on the target; physical stop execution and its missing
power/update/exclusive/recovery/drain witnesses remain unqualified. Existing
native/DP/vertical write matrices retain their earlier image scope. V61/V62
loss/retransmission and native fault-test timeout findings remain unresolved.
Evidence: `build/rx570-stop-plan-v63/validation.json` and
`build/rx570-stop-plan-v63/hardware/validation.json`.

V64 adds `test-polaris-pipe-state`: 84 ordered diagnostic reads, every read and
admission failure boundary, per-pipe power/update change flags, immutable RAM
record corruption and alias refusals. The host controller runs 206 fresh-process
cases including all failed/all-ones loads and preparation/cleanup failures.
Independent CRC, damaged transfers, bounded RAM retries and fragmented TCP are
covered by the exporter tests. `test-polaris-mmio` checks 42 independently
calculated routes and 24 mode/context/leaf refusals with no new PTE or store.
The pinned audit compares the compiled schedule with DCE11.2 definitions.
`test display-probe` includes the pure tests. See
[the observation contract](POLARIS_PIPE_STATE.md). Physical acceptance is pending;
this pass does not qualify power encodings, GPU stopping or owned VRAM.
