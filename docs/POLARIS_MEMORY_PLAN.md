# Polaris memory exclusion plan

The pure `polaris_memory_plan_build` function combines the existing reservation,
six-pipe surface and engine/VM decoders. It adds no GPU access, mappings, write
authority or physical allocator. Runtime capture and ownership enforcement remain
separate work.

Each input must pass its existing decoder. Memory descriptors, aperture, retained
GOP extent and all six CRTC controls must agree between inputs. Agreement does
not make separately captured samples contemporaneous.

The plan excludes the conservative pre-OS region, declared firmware region,
declared driver-access region and every described primary, secondary and cursor
range. It rounds outward to 4 KiB pages and sorts/merges overlapping or adjacent
ranges, preserving a mask of contributing sources. Up to 21 contributors fit the
bounded object. Ranges outside the CPU aperture remain in the exclusion ledger;
gap selection is confined to that aperture. Source masks describe contributors,
not ownership of every byte in a merged interval.

An unresolved display range suppresses the candidate entirely. Unsatisfactory or
changed engine samples also suppress it. Otherwise, the candidate is the largest
gap among known exclusions with a 16 MiB aligned start. It remains an unowned
geometric result. The earlier reservation planner remains available with its
original narrower meaning; callers must not substitute that plan for this union.

The following blockers cannot be cleared through this interface: ownership,
device completion, coverage of other memory clients and separate observations.
A declared scratch request retains the scratch-placement blocker even when its
conservative exclusion can be calculated. No output initializes an owned arena,
retires a device pin or authorizes access to a candidate.

The ATOM 1.5 driver-access rule remains the one reviewed in
[the reservation contract](POLARIS_RESERVATION.md#atom-15-driver-access-exclusion).
It describes an exclusion derived from firmware declarations. It is distinct
from the host RAM scratch allocation used by an ATOM interpreter; neither is a
live hardware ownership registry.

`test-polaris-memory-plan` checks the production planner and existing decoders:
all 21 contributors, overlapping source masks, page rounding, outside-aperture
ranges, unresolved/changed inputs, output alias refusal and 32 independent page
oracles. The pure test also runs through `test display-probe`. Optional archived
surface/reservation/engine binaries and the captured ROM can be replayed with
the host tool; those inputs retain their original boot and qualification scope.

The [joint diagnostic inventory](POLARIS_INVENTORY.md) now supplies the inputs
under shared CRTC brackets; its contract records physical qualification separately.
Reviewed client containment, complete live scratch placement and device lifetime
proof remain required before enabling physical VRAM allocation. Other AMD boards
and generations remain outside the authorized physical profile.

V60 validation passed on 2026-12-01: 26 host suites, 14 source audits and four QEMU
configurations (normal 89/89; deep 89/89 with 612 iterations). Archival
V50/V54/V59/ROM replay gives blockers 0x3F, unresolved pipes 0x3C and no candidate.
The original-board kernel/Ring3 RAM baseline, serial cleanup and operator-confirmed
readable unassisted reboot passed after compatible serial installation and
independent verification of the persisted bundle hash. No new GPU MMIO operations
were performed, and the physical native-write matrix was not repeated. This is
RAM/model validation; live ownership remains unqualified. Prior V59 timeout
evidence remains unchanged. Evidence: `build/rx570-plan-v60/hardware/validation.json`.
