# Polaris stopped-plane preparation

The original RX570 record has stopped CRTCs on pipes 2–5 with graphics planes
still enabled and unsupported geometry. Those unresolved ranges prevent even
geometric VRAM candidate selection. The stop proposal describes four fixed zero
values for those planes' `GRPH_ENABLE` registers. It grants no hardware access.

The kernel independently decodes the complete 342-word joint inventory and ROM
memory declaration. It accepts only the compiled original board profile, original
framebuffer/aperture, stable six-pipe surface state, disabled cursors, exactly
the original active pipe 0 and unresolved mask `0x3c`. The proposal retains all
21 surface words per pipe, the source CRC and every memory-planner blocker.
Copied profiles, changed samples, changed controls and output aliases are refused.
CRC is diagnostic damage detection, not authentication or a current-state witness.

`user/drivers/amd_polaris_stop.c` is an unlinked CPU callback model for future
Ring3 sequencing. It preflights all six pipes, checks stopped controls, graphics
enable, cursor state and idle update bits, then proposes one zero per target in
order 2, 3, 4, 5. It rechecks controls and the active pipe's full configuration
after each store and all six configurations at the end. Its maximum is 372
simulated reads, four simulated stores and 377 admission calls, with no retries.
The model is not linked into the primary, rescue, broker or normal kernel.
It takes pipe/control values from the descriptor; a CPU-only pipe permutation
test prevents those original board values from becoming embedded driver policy.
The kernel proposal still accepts only the original compiled physical profile.
Driver-held model state is sequencing policy. A future physical broker must
independently retain operation identity, budgets and consumption state. Clearing
proposal requirements cannot activate this model as a physical provider.

Once entered, model state is consumed, including failures. It records attempted
stores before invoking their callbacks: a failed callback can already have
changed the register. Confirmed masks mean observed zero only. Partial results
never imply drain, completed GPU transactions, safe memory release or permission
to resume. A copied or reused state cannot restart the recipe.

The pinned Linux disable path calls DPMS off before disabling the graphics plane
and also coordinates ATOM power gating and memory lifetime. JA OS has not
qualified the corresponding power, pending-update, exclusive ownership,
recovery and device-drain prerequisites. These five requirements remain set in
every proposal. A stable stopped CRTC or enabled register does not satisfy them.
The existing joint capture does not contain per-target update/power witnesses.

There is no physical stop provider, new native opcode, new MMIO mapping, register
grant, new GPU capture or live store in this change. The original qualified
native/recovery operations retain their prior scope. Broader client containment,
owned VRAM, independent initialization and additional modes remain unfinished.

Run `make -f Makefile.msys2 test-polaris-stop` for the CPU checks. They include
every read/admission failure boundary, changed/all-ones reads, failures before
and after each store, pending/reserved update bits, active-pipe changes, output
aliases and replay refusal. `test display-probe` includes the kernel proposal
tests. Optional `--snapshot` and `--rom` arguments to `tools/test_polaris_stop.py`
replay the checked V62 record; update witnesses remain synthetic. Source facts
and limitations are recorded in [the review](POLARIS_STOP_REVIEW.json).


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
