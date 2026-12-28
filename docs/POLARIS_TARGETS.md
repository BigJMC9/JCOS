# Polaris staged framebuffer targets

The primary and rescue drivers can now retain a checked software target with a
variable expected GPU address, CPU backing, geometry, stride and 32-bit byte order.
This prepares the driver path for a separately allocated framebuffer. It does
not establish ownership of a new VRAM range or enable a new physical mode.

`PolarisSurfaceRuntime` distinguishes two kinds:

| Kind | Meaning |
|---|---|
| `POLARIS_SURFACE_QUALIFIED` | The original compiled RX570 surface shape and expected address; existing physical preconditions still apply |
| `POLARIS_SURFACE_DESCRIBED` | A staged software target; no physical admission follows from its bounds or values |

The target constructor checks page-aligned CPU backing, a 256-byte-aligned
40-bit expected GPU address, nonwrapping ranges and the existing checked CPU
layout. Supported CPU byte orders are RGBX and BGRX. These software layout caps
are not display timing, pitch-register, format-register or ASIC capability claims.
Only the original hardware profile pointer is recognized. Describing another
layout does not create a supported board or monitor profile.

`polaris_surface_runtime_valid()` still requires the qualified kind and exact
original geometry/address. A described target fails that predicate even when
its scalar values happen to equal the original surface. Generic target checks
use `polaris_surface_target_valid()` explicitly. Changing a described target's
kind cannot qualify different geometry, backing size or expected GPU address.

## Driver and transport boundaries

`polaris_driver_reserve_target()` stages a described target in a fresh Ring3
primary or rescue process. Its borrowed CPU mapping must match the checked
physical base and complete backing size and must begin read-only. Each driver
retains its own value copy before launch and the existing one-shot layout ACK.
Caller mutation after reservation cannot rewrite either retained description.
Malformed/ambiguous ACKs consume that launch's admission and do not retry.

The Ring3 sequence derives high/low address words from its immutable startup
address. The kernel broker independently checks the plan against its retained
target, validates all five recipe words and constrains every subsequent request.
Both address readback and write payloads must match the selected target. The
order, finite polling, posted read, frame observation and no-replay contract are
unchanged. The operation remains a same-buffer rebind; it does not select a new
scanout buffer or program geometry, format, timing, clocks or link training.

The original gate entry retains its fixed physical address restriction. The
staged gate entry is selected by trusted kernel state and is not a Ring3 command.
The physical MMIO effector independently checks the compiled original address,
assignment, lease, register route, PTE and one-attempt ordering. No physical
caller uses the described-target reservation entry. Retained-output adoption,
DP programming and vertical-total programming refuse described targets.

No new register offset, raw MMIO capability, physical allocator, framebuffer
mapping provider, owned-memory release or GPU completion event is introduced.
Boot ABI11 and the existing native private protocol6 are unchanged. The reference
fixed-target executor and ordinary builds retain their previous scope.

## Verification

The existing profile/driver/broker/plane/layout host suites cover target bounds,
invalid kinds, forged profiles, mapping mismatches, value-copy retention and
malformed ACKs. Four staged addresses exercise nonzero low/high words and
additional request corruption refusals. The fixed gate continues to refuse those
addresses. These tests execute CPU models and confer no device authority.

`test polaris-native` adds four actual Ring3 RAM-only cases:

| Visible layout | Stride | Byte order | Simulated expected GPU address |
|---|---|---|---|
| 640x480 | 672 | RGBX | `0x1234567800` |
| 800x600 | 832 | BGRX | `0xF401000000` |
| 1024x768 | 1024 | BGRX | `0x1FFFFF0000` |
| 48x44 | 64 | RGBX | `0xABCDEF0000` |

The test allocates ordinary PMM RAM with unmapped guard pages on both sides,
reserves independent primary/rescue ELF processes, executes the real private
broker against counter-only effectors, renders, faults/stops the primary and
renders through the reserved fresh rescue state. An independent oracle checks
every visible pixel, clipped glyph bit, color order, row padding, spare backing
and both guards. The complete borrowed span is checked read-only before use;
write upgrades allocate no pages. RAM is released only after both verified CPU
mapping teardowns. Page/process/address-space/resource/endpoint counts must return
to baseline. No device assignment, GPU access or physical VRAM is used here.

V55 software and matched hardware acceptance are tracked under
`build/rx570-target-v55`. Software validation passed on 2026-11-30:23 host
suites,13 pinned-source audits and four final-image QEMU runs, including normal
89/89 and deep89/89 over612 iterations. All65 registry entries remain present.
The four actual Ring3 target cases passed in every QEMU configuration. Only
the primary,rescue and register-probe ELFs changed;24/27 rootfs files and18/21
ELFs matchV54. All ELFs/kernel are relocation-free;loader code and boot/private
ABIs are unchanged. Evidence:`build/rx570-target-v55/validation.json`.

Image SHA-256:`84772bc4a97297329942b4d9274779bfbc9e2737ef33354f9e1e05affcf5612e`.
Matched original-board acceptance passed on 2026-11-30. The four actual Ring3
RAM-target cases passed on the Z390, including primary fault, fresh rescue,
every-pixel/padding/guard checks and the full CPU resource baseline. The same
image passed native GUI launch, healthy primary replacement, an active-GUI
primary software hang, fresh rescue, GUI reconnection, rescue exception,
serial-only containment, terminal CPU cleanup and a readable unassisted reboot.
The operator confirmed `NATIVE55`, `RSTART55`, the blue rescue banner and
`RECON55` on the Philips DisplayPort monitor.

Evidence: `build/rx570-target-v55/hardware/validation.json`. Ten serial sessions
contain 67 commands, 68,809 received bytes and 785 sent bytes. The physical
path performed 114 register loads and four existing plane-address stores; the
new target cases performed no GPU operations. Thirteen captured trailing GUI
notice bytes fall outside command response spans. Passive capture contains
1,877 kernel boot bytes; full initial loader output, inter-session coverage
and USB image readback are not claimed. All 1,762 software artifacts and 634
source fingerprints matched after hardware execution, before these evidence
updates. The target was left at a fresh firmware monitor, stage 0, power ready,
with zero CPU pins, one permanent device pin and COM7 released.

The V54 software/hardware records remain immutable at their original image
scope. Physical admission remains the original board, monitor, inherited mode
and retained framebuffer. Independent framebuffer ownership, complete live
exclusions/scratch placement, GPU mapping and completion/reuse contracts remain
prerequisites for a physical allocation.


## Independent primary and rescue backing

The next allocation step uses the owned-backing contract in
[scanout memory](SCANOUT_MEMORY.md#owned-backing-and-independent-ram-buffers).
Four additional actual Ring3 cases reserve distinct PMM allocations for primary
and rescue before the primary runs. The primary never maps the rescue buffer;
its rendering and fault leave the complete rescue allocation unchanged. Fresh
rescue programming/rendering uses its own expected address and backing.

Failed exact CPU unmapping must retain the backing pin. Successful CPU teardown
still cannot release a block with an outstanding modeled device reference.
Metadata and physical pages release only after those separate obligations end;
reusing the same metadata/range produces new identities and refuses old leases.
The test checks both independent images and all guards before freeing storage.
These cases use ordinary RAM and counter-only programming, with no physical
VRAM provider or new GPU operation. The sole qualified physical target is
unchanged. V56 software passed 23 host suites, 13 pinned-source audits and four
QEMU runs (normal 89/89; deep 89/89/612). The independent pairs passed in every
configuration. All 27 payload files/21 userspace ELFs match the installed base;
loader compatibility and relocation checks passed. Matched serial-update and
original-board acceptance passed on 2026-11-30 under `build/rx570-buffers-v56`.

The four independent RAM pairs passed on hardware, alongside the unchanged
physical native GUI/replacement/primary hang/fresh rescue/reconnection/rescue
exception and serial-containment path. The operator confirmed `NATIVE56`,
`RSTART56`, the blue rescue banner, `RECON56` and a readable unassisted reboot.
Physical execution used 120 register loads and four existing plane-address
stores. Primary programming needed two polls; rescue needed one, both within
the unchanged 64-poll limit. These remain same-buffer rebinds. The separate
test backings use counter-only effectors and perform no GPU operations.

The 496,467-byte compatible update was installed over COM7 at 115200 8N1.
Another loader boot independently verified canonical bundle SHA-256
`782b1a643ac3487c796d97911d8cb82c12605ad68e7df5a19b3b513ac1a0b828`
before the host baseline advanced. The old baseline is preserved. No USB flash
was needed; the local QEMU image is not the installed bundle identity.
Evidence: `build/rx570-buffers-v56/hardware/validation.json`.
The final state is a fresh firmware monitor, stage 0, power ready, CPU pins 0,
permanent device pin 1 and COM7 released. Physical VRAM ownership, translations,
buffer switching/completion and independent output initialization remain open.

## Staged address transitions

The staged driver can validate a current address distinct from its immutable
destination. `polaris_driver_program_switch()` accepts only a described target;
the existing qualified entry keeps its same-buffer gate. The additive private
`SWITCH` operation carries the kernel-selected current address. Startup still
fixes the destination, and the broker checks both independently. Existing
`EXECUTE` messages retain their original shape and behavior.

The Ring3 sequence checks the current low/high words, CRTC, update, flip and
frame fields before either store. It then writes destination high/low words,
checks posted destination readback and observes destination state and bounded
frame progress. The kernel gate enforces each request, payload, sequence and
completion independently. Both entries share the driver's one attempt;
malformed, interrupted or ambiguous conversations cannot replay as another
operation. The 64-poll and message budgets are unchanged. Successful readback
does not retire the source buffer's device references.

The four independent owned-RAM pairs now use one shared address model through
current-to-primary-to-rescue transitions. The rescue destination is pinned
before its first modeled store. The old primary backing stays device-pinned
after CPU teardown and after rescue completion, until explicit modeled
retirement. A wrong current address in a fresh actual Ring3 process refuses
before stores while both buffers and read-only aliases remain intact. Rendering,
pixel/padding/guard checks, failed CPU cleanup, stale generations and full
resource restoration remain required.

These are ordinary RAM and counter-only effectors. The physical MMIO provider
and sole original board profile have no new caller, offset or write grant.
No physical GPU address switch, VRAM allocation, DMA completion or independent
mode initialization follows from the staged operation.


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

V57 matched original-board acceptance passed on 2026-12-01. Serial commit/boot
and a separate loader boot verified the target canonical bundle before the host
baseline advanced; the old snapshot is preserved. Six DATA retransmissions
recovered without error replies. The actual Ring3 tests passed all four RAM
transitions, wrong-current refusal, retained source pins and full CPU baselines.
The physical path passed GUI launch, healthy replacement, active-GUI primary
hang/fresh rescue, reconnection, rescue exception/serial containment and automatic
CPU drain. The operator confirmed `NATIVE57`, `RSTART57`, blue rescue output,
`RECON57` and one readable unassisted reboot.

Evidence: `build/rx570-switch-v57/hardware/validation.json`. Ten graphics sessions
contain 66 requests and 70,109 RX/777 TX bytes, all in exact response spans.
Physical execution used 120 loads and four existing plane-address stores:
primary 46 preflight/20 programming reads over two polls; rescue 40/14 over
one poll. These remain same-buffer operations. No physical caller used SWITCH.
All 1,765 software files and 654 source fingerprints matched after execution,
before two public evidence updates; the other 652 inputs and production code
remain unchanged. Final state: fresh firmware monitor, stage 0, power ready,
CPU pins 0/permanent device pin 1; COM7 released. Inter-session gaps and USB
byte readback are excluded. Physical VRAM ownership, GPU address switching and
completion, and independent output initialization remain open.
