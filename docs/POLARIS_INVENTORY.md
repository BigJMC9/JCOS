# Joint Polaris memory inventory

`polaris-inventory` observes the original qualified RX 570 using one assignment,
one retained MMIO hold and one bounded read window. It shares the existing
link/timing/memory one-attempt-per-boot budget. It performs no GPU writes or VRAM
content access and adds no allocation or native-output authority.

The fixed schedule is six CRTC controls, two 165-word samples and six CRTC
controls again: 342 load attempts at most. Each sample contains four memory
fields, 25 VM configuration fields, eight engine fields, VGA/viewport, and all
126 primary/secondary/cursor fields. Every selector already belongs to an
existing reviewed capture. Memory must decode before VM reads; disabled VM
contexts and zero bases must be observed before engine reads. The second memory
and VM prefixes must match the first. An all-ones value, callback failure or
expired admission ends collection without retry and clears the collected output.

The explicit joint MMIO mode uses the eleven existing supervisor RO/NX/UC leaves
from engine inventory. VGA uses its existing page-zero mapping. No new leaves,
raw addresses, user mappings or write promotion are introduced. Ordinary surface,
reservation and engine modes retain their restrictions. Holds prevent teardown;
failed cleanup retains the binding and assignment pins.

Only complete captures with checked CPU cleanup reach the existing reservation,
surface and engine decoders and combined exclusion planner. Shared control and
memory words are projected into each decoder's original input format. Firmware
ROM declarations are parsed after MMIO closes. The output reports exclusions,
unresolved pipes, blockers and any geometric candidate.

After validation, a CRC32 over all 342 explicit little-endian words accompanies
the report. The host checks it before saving the binary and replaying the
decoders. This detects transfer damage; it provides no authentication or ownership
proof. Incomplete data is never retried by reopening GPU access.

`polaris-inventory-data` reports a retained RAM record after complete capture,
checked MMIO cleanup and successful decoding. It accepts no argument for metadata
or a strict decimal chunk index `0..21`. Publication is once per boot into fixed
kernel storage. Queries cannot reopen MMIO, change the capture budget, replace the
record or grant GPU access. The current UP monitor serializes queries/publication.

The `POLARIS_INVENTORY_DATA V1` metadata contains `WORDS=342`, `CHUNKS=22`, the
whole-record CRC32 and `STATE=VALIDATED`. Each `POLARIS_INVENTORY_CHUNK V1` contains
its index, count, record CRC32, chunk CRC32, an uppercase hex `DATA` line and
`END_POLARIS_INVENTORY_CHUNK`. Chunks 0..20 contain 16 words; chunk 21 contains six.
Chunk CRC covers LE32 index, count, whole-record CRC, then each LE32 payload word.
Every query rechecks the retained record CRC; corrupt or moved records are refused.

From a host with pyserial installed and the target in its kernel monitor, run
`python tools/polaris_inventory_export.py --port COM7 --output build/joint-export`.
The exporter requests metadata, all 22 chunks, then metadata again. It validates
identity, count, each chunk CRC and the full 1,368-byte record before publishing
`joint-inventory.bin`. It uses 115200 8N1 and the existing 15 ms input pacing.
Each RAM query has at most three attempts; responses and rejected attempts are
preserved in a new output directory. Existing directories are refused. No GPU
capture command, reset, reboot or erasure reconstruction occurs during export.
CRC32 detects damage and is not authentication or proof of hardware provenance.
The separate surface-data V1 format and its 272-word record remain unchanged.

V62 software checks passed: 27 host suites, 15 audits and four QEMU configurations
(normal 89/89; deep 89/89 with 612 iterations). Matched original-board capture and RAM retrieval passed as recorded below. V61's seven reconstructed words remain labeled in its immutable evidence.

A shared window is neither an atomic snapshot nor evidence of an idle interval.
Matching endpoints cannot detect a change that occurred and reversed between
reads. The planner's observation/coherence, ownership, completion, other-client
and scratch-placement blockers remain. Unsupported enabled display layouts still
prevent candidate selection. Native initialization, physical allocation, device
completion and reuse remain separate work.

Read safety retains the operational-domain assumptions from the existing
[surface](POLARIS_SURFACES_REVIEW.json), [engine](POLARIS_ENGINE_REVIEW.json),
[VM](POLARIS_VM_REVIEW.json), [reservation](POLARIS_RESERVATION_REVIEW.json) and
[memory](POLARIS_MEMORY_MAP_REVIEW.json) reviews. Exact board/GOP/BAR/D0, independent
serial control, interrupts and preemption are required. Two seconds limits
software admission between transactions; it cannot time out a stalled bus read.

The production collector runs with injected CPU reads in `test-polaris-inventory`
and `test display-probe`. Tests cover the complete schedule, all read/all-ones/
admission failure boundaries, dependent prefix refusal, shared decoder inputs,
changed endpoints, unresolved surfaces and output alias refusal. Production MMIO
tests independently check all 128 changed surface/VGA routes, read-only leaves,
mode separation, native-write refusal and retained partial cleanup. The combined
schedule audit verifies compiled selectors and the pinned source hashes used by
the constituent reviews.

V61 acceptance passed on 2026-12-01: 27 host suites, 15 audits, four QEMU runs
(normal 89/89; deep 89/89 with 612 iterations), serial installation and independent
persisted-hash verification. The original board completed one 342-load/zero-store
capture, checked CPU cleanup, shared no-retry, explicitly reconstructed binary/production decoder
replay, existing RAM regressions and a readable unassisted reboot. The plan reports
blockers 0x3f, unresolved pipes 0x3c and an unowned
geometric candidate of 0 bytes.
The raw stream contains 335 complete words; seven erased second-sample words
were reconstructed from their decoder-enforced equal pair and checked against
the kernel CRC32 (0x3330481E). The loss cause is unresolved; reconstruction
provenance is retained. V62 adds checked RAM retrieval, with acceptance recorded
separately. This does not qualify live ownership or device completion. Prior physical write
matrices were not repeated. Evidence: `build/rx570-inventory-v61/hardware/validation.json`.

V62 original-board acceptance passed on 2026-12-01. One 342-load/zero-store capture
was cleaned up, then exported twice from RAM. Both 1,368-byte files contain all 342
words without reconstruction and match CRC32 `3330481E` and
SHA-256 `808f80b401388d4aab7a792c666c732b443209515b4072bd117f4fd40c1d3927`. The second export deliberately hid one received
six-word tail response from the parser; its saved original and successful RAM query
retry are labeled as a host fault injection. The two exports used 24 and 25 queries.
Production replay matches blockers `0x3f`, unresolved pipes
`0x3c` and a zero-byte candidate. Shared capture refusal, RAM
regressions, readable output and an unassisted reboot passed; the record is empty
after reboot. Existing physical write tests retain their earlier image scope.
The per-read debug stream contains 337 complete rows;
both checked RAM exports are complete. The cause of debug-stream loss remains
unknown. The export mechanism avoids reconstructing those missing debug rows.
V61 raw loss and initial QEMU timeouts remain unresolved at their original scope;
this retrieval mechanism does not establish their cause or a fix. Evidence:
`build/rx570-inventory-data-v62/hardware/validation.json`.
