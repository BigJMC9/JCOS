# Checked CPU scanout layouts

The CPU renderer now accepts a checked layout instead of assuming1024x768,
stride1024 and BGRX. Physical GPU admission remains restricted to the original
RX5701002:67DF EF / subsystem1458:2310 / Philips DisplayPort configuration.
This change adds no GPU allocation,mode,register or mapping authority.

## Layout and backing size

`JcosScanoutLayout` in `include/scanout_layout.h` retains width,height,stride in
pixels,pixel format,backing bytes and computed required bytes. Both endpoints
validate the scalar description independently. Only the standard32-bit byte
orders RGBX(format0) and BGRX(format1) are accepted. Bit-mask formats,packed24-bit
pixels and firmware blit-only modes are refused.

Full rows must fit:requiredBytes=uint64(stridePixels)*height*4. Width and height
are positive and at most16384;stride is at least width and at most65536. Backing
is positive,at least requiredBytes and at most256MiB. These are bounded software
storage/work capacities,not GPU or monitor capability claims. Derived extents
are rechecked rather than trusted when a retained object is used.

CPU physical backing,GPU surface address and user virtual mapping remain
separate fields/contracts. The sole physical profile still requires its exact
1024x768/BGRX/3MiB allocation and live MC/HDP/aperture correlation. A generic
layout alone cannot authorize a profile,provide a mapping or locate free VRAM.

## Immutable per-process admission

Private native protocol version6 adds operation15 before CONFIG,retained-output
adoption or DP/vertical sequencing. The four request words are:

| Word | Value |
|---|---|
| 0 | version6 header / operation15 |
| 1 | width in low32bits,height in high32bits |
| 2 | stridePixels in low32bits,pixelFormat in high32bits |
| 3 | complete borrowed backing byte extent |

The reply binds the existing incarnation,operation15 and computed required
bytes. The kernel marks the driver ready only after the exact ACK. A failed or
ambiguous ACK leaves plan,draw,retained adoption and all kernel vendor brokers
blocked;launch does not
retry the same request on that process. Stop/reap precedes any fresh launch.

Each Ring3 process consumes its first layout attempt,including a malformed one.
Duplicate,changed and retry layouts are refused;heartbeat and stop remain
available. Both primary and reserved rescue retain independent copies. Old
protocol requests close the process,so deploy a matched full image. Boot ABI11
and the generic128-byte startup ABI are unchanged.

## Rendering and recovery

The shared Ring3 diagnostic renderer packs colors for the selected byte order,
uses the retained stride and clips glyphs at all visible edges. It writes only
visible pixels;row padding and extra backing are untouched. It checks the layout
and pointer span before writing. CPU writer exclusivity and page permissions
remain enforced independently by existing lease/mapping mechanisms.

The original profile produces the same green primary and blue rescue titles,
including vertical and DP diagnostic lines. The vendor recipe,register ledger,
finite budgets,one-attempt rules,quarantine and fresh-rescue policy are unchanged.
General CPU rendering does not generalize GPU plane programming,timing support,
link training or GUI output admission. Those require separate checked plans.

An independent VRAM allocator still needs an admitted owned arena,firmware and
active-engine exclusions,allocation identities/generations,references and device
quiescence before reuse. The existing observations prove the active imported
firmware buffer only. CPU process cleanup never frees that device backing or
proves another VRAM range is unused.

## Verification

`make -f Makefile.msys2 test-scanout-layout` checks42 full golden renderer cases
across seven layouts,RGBX/BGRX,clipped glyphs,padded rows,extra backing and guard
words. Invalid dimensions/formats/extents/pointers cause no writes. Production
primary/rescue command loops run17 admission/startup/old-version cases each with
host transport doubles. Kernel RPC tests cover both roles and six corrupt/failed
layout ACKs per role,including no same-process retry and blocked vendor readiness.

`test polaris-native` also checks actual Ring3 layout ACKs,late geometry refusal,
unchanged pixels,read-only reservation faults and complete CPU resource baselines.
Four final-image QEMU boots exercise the matched binaries. These are software/RAM
checks. The matched v45 image subsequently passed physical regression on the
original RX570/Philips DP target:both layout ACKs,native GUI,healthy driver
replacement,active-GUI primary hang,fresh rescue,GUI reconnection,rescue failure,
normal DP and all five primary/all five rescue write-ACK interruptions.
The operator confirmed16 visible checks and12 readable unassisted reboots.
Alternate CPU layouts remain host/RAM tested only. See the physical record in
`build/rx570-layout-v45/hardware/validation.json`;independent GPU backing and
output initialization remain open.
