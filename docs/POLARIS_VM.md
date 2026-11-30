# Inherited Polaris GPU VM inventory

`polaris-vm` observes configuration that may identify inherited page-table storage
before a separate framebuffer can be allocated. It does not walk page tables,
read VRAM contents, estimate free memory or enable physical allocation.

The explicit hardware build admits only the original RX570 board profile
(1002:67DF rev EF, subsystem 1458:2310), its exact selected GOP surface,
complete current BARs, D0/memory decode, kernel RO/NX/UC mappings, independent
serial availability and the idle firmware framebuffer lease. Firmware-established
GMC/DCE operation and unchanged clocks, link, power and reset state are assumed.
Other targets and ordinary builds refuse before assignment or GPU access.

The controller shares the existing one-attempt-per-boot diagnostic budget.
It reads six CRTC controls, two ordered samples of four memory descriptors and
25 VM configuration fields, then six CRTC controls: at most 70 load attempts,
zero stores and no retry. The two-second software admission bound cannot abort
a stalled bus transaction. A valid first memory prefix is required before the
first VM field; the second memory prefix must match before the second VM sample.
All samples and CRTC brackets must remain stable; all-ones values are refused.

The new optional BAR5 page at offset 0x1000 is supervisor-only RO/NX/UC.
System aperture fields use the existing location page at 0x2000. The size page
at 0x5000 and four existing pipe pages remain read-only. Mapping requires an
exact live binding with no retained operation, alias or RAM overlap. VM and
reservation/link/native-write preparation are mutually exclusive. Access
requires an exact retained hold, kernel CR3, live owner/assignment and enabled
interrupts. Cleanup removes the VM page before the existing pages; uncertain
unmapping retains the ledger and assignment pins. An inherited assignment
remains quarantined, even after all CPU mappings and capabilities are removed.

The report preserves L2 control, contexts0/1 control, context0 start/end,
system aperture low/high/default, context0 fault default and all 16 VMID table
bases as raw words. VMIDs 8..15 occupy a separate register bank preceding 0..7.
Disabled or unknown controls and address bits remain raw; they do not become
address authority. No pointer is dereferenced, including a default-page pointer.
The inventory does not establish table extents, placement of every firmware
resource, GPU/DMA completion, ownership, release or safe device reuse.

[The review](POLARIS_VM_REVIEW.json) pins register definitions and GMC8 source.
The source audit compares all 25 compiled offsets with those definitions. Source
review does not establish physical safety outside the tested operational target.
The VM path changes no native/rescue sequence, Ring3 protocol, boot ABI or
physical allocation provider. Matched original-board capture passed;see the qualification below.

`make -f Makefile.msys2 test-polaris-vm` runs the pure decoder and production
controller with routing/lifetime doubles. It covers all 70 read failures, all 70
all-ones responses, all 29 changed second-sample fields, all six changed CRTC
brackets, admission/cleanup failures and shared no-retry behavior. The MMIO host
suite separately exercises all 25 exact routes, RO leaf checks, stale/foreign
holds, write-promotion refusal and retained partial/poisoned teardown. QEMU
executes the pure test through `test display-probe` and confirms unqualified
capture and malformed command refusal. These checks do not read a physical GPU.

V53 software validation (2026-11-30):22 host suites,12 pinned-source audits and
four final-image QEMU runs passed;normal89/89,deep89/89 over612 iterations.
All27 rootfs files and21 userspace ELFs match V52;boot ABI11 and native/ROM
private protocols remain unchanged. Software evidence is retained in
`build/rx570-vm-v53/validation.json`. Matched original-board physical capture is recorded below;software checks alone
do not qualify live VM register reads.

## Original-board VM capture qualification

V53 passed the original RX570/Z390 F10/Philips DisplayPort check on 2026-11-30.
The controller performed 70 ordered register loads and zero stores. Both samples
and CRTC brackets matched. Both sampled context controls were 0x00FFFED8, with
the enable bit clear; all 16 page-table base words, context 0 start/end and system
aperture/default words were zero. L2 control was 0x0C0B8602. These are bounded
observations;they do not establish free VRAM or complete resource placement.

The controller reported successful hold/cap removal and exact mapping cleanup,
retained the inherited assignment quarantine, and refused the shared VM/memory/
reservation/stream retry paths. The monitor remained readable. COM7 control
survived capture and one controlled reboot;the operator confirmed readable JA OS
output without boot-menu, reset or power intervention. The final boot state has
zero dynamic framebuffer CPU pins and the permanent device pin intact.

Three active sessions covered 29 commands, 32,090 received bytes and 375 sent bytes;
all active receive bytes belong to exact command response spans. Passive capture
retained 1,695 kernel-boot bytes plus one zero-byte disconnected attempt. Full
initial boot/loader output, inter-session gaps and USB image byte readback are
excluded. This pass did not repeat the native GPU write/recovery matrix.

Evidence:`build/rx570-vm-v53/hardware/validation.json` and `vm-inspection.json`.
Image SHA-256:`f24fbea64f0737284800894c26479869d0b50ec2d264acd60bda5cde58cf2e67`.
All 1,717 software files and 622 source fingerprints matched after execution
before this documentation update. The 22-host/12-audit/four-QEMU software evidence
remains separate. No production code, image, read budget or ABI changed afterward.
Owned VRAM, complete ownership/exclusions, GPU completion/reuse and independent
output initialization remain open.
