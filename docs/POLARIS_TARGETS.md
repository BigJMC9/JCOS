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
