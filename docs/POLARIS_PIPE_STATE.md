# Polaris pipe power and update observations

`polaris-pipe-state` collects two bounded samples from all six DCE11.2 pipes.
Each sample reads the six `PIPE*_PG_CONFIG`, `PG_ENABLE`, `PG_STATUS` triples,
then each pipe's CRTC, graphics-enable, cursor-control and graphics-update words.
The maximum is 84 ordered DWORD loads and 85 software admissions, with no retry.
The two-second admission limit cannot interrupt a stalled bus transaction.

Only the original RX570 `1002:67DF EF / 1458:2310`, selected firmware framebuffer
and qualified BAR5/D0/CPU/serial conditions are admitted. The explicit diagnostic
mode uses eleven existing supervisor RO/NX/UC leaves. It introduces no mapping,
GPU store, power transition, register grant or native-driver operation. All
captures share the existing single attempt per boot; cleanup retains inherited
DMA quarantine and does not authorize assignment reuse.

The decoder retains changed power/display masks, stopped-but-enabled planes,
pending/locked updates and bits outside the reviewed subset. Other documented
`GRPH_UPDATE` fields are reported as outside that subset, not as reserved silicon
bits. PGFSM and debug power fields remain raw codes: this review does not qualify
their on/off encodings or establish that a domain is safe for writes. Operational
inherited domains, no reset/power transition/hotplug, independent serial control
and interrupt/preemption availability remain assumptions. These are observations
within a window, not an atomic snapshot or a proof of inactivity between reads.

After complete capture, checked CPU cleanup and decoding, one fixed-address
immutable 84-word record is retained in kernel RAM. `polaris-pipe-state-data`
returns its CRC32 and all words; it has no arguments and performs no GPU access.
`tools/polaris_pipe_state_export.py --port COM7 --output <new-directory>` saves
two matching CRC-checked records as `pipe-state.bin` (336 little-endian bytes),
preserving every request and response. Each query has at most three RAM-only
attempts. No missing values are reconstructed. CRC detects damage; it does not
authenticate the device or prove power, ownership or completion.

Run `test-polaris-pipe-state`, `test-polaris-mmio`, and the pinned
`audit_polaris_pipe_state.py` check. `test display-probe` includes the pure
collector/decoder/record tests. Full normal primary/rescue executables are
unchanged. The existing 342-word inventory format is unchanged.

The [stop proposal](POLARIS_STOP.md) still has all five requirements: power
safety, current update state, exclusive ownership, independent partial-stop
recovery and device drain. This record cannot clear them or activate the
unlinked CPU stop model. Physical stopping, complete client containment, owned
VRAM and independent initialization remain unfinished. Definitions, assumptions
and primary sources are recorded in [the review](POLARIS_PIPE_STATE_REVIEW.json).
