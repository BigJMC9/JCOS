# JCOS documentation

Public documentation describes implemented behavior, supported contracts, and
how to reproduce or qualify it. The repository root [README](../README.md) is
the entry point for building and running JCOS.

| Reference | Authoritative scope |
| --- | --- |
| [Service boundary](SERVICE_BOUNDARY.md) | Privileged mechanisms, userspace policy, capability authority, graphics, device mediation and recovery. |
| [Runtime profile](RUNTIME_PROFILE.md) | Single-CPU scheduling, integer-only applications, entry/startup and fault behavior. |
| [Memory ownership](memory.md) | PMM/VMM ownership, shared mappings, permissions, stack/image teardown and DMA lifetime. |
| [Display inventory](DISPLAY_PROBE.md) | Read-only PCI/GOP provenance, hardware handoff and native bring-up limits. |
| [AMD Polaris display](AMD_POLARIS_DISPLAY.md) | Userspace DCE decoding, finite protected capture, BAR5 preparation and physical qualification boundary. |
| [Graphics recovery](GRAPHICS_RECOVERY.md) | Conditional firmware recovery, required native rescue and independent serial/reboot acceptance. |
| [Console capture](CONSOLE_CAPTURE.md) | Host serial file capture, QEMU logs, UART counters and storage limits. |
| [Developer COM1 updates](SERIAL_UPDATE.md) | Whole-image patch inputs, compact baselines, transport retries, verified A/B slots, limitations and future work. |
| [Testing](TESTING.md) | Diagnostic commands, aggregate/deep runs, hardware checks and evidence capture. |
| [USB host support profile](USB_HOST_V1.md) | Supported xHCI keyboard topology, diagnostics and limits. |
| [Versioning](VERSIONING.md) | Public release labels, unreleased source references and interface compatibility. |

For staged Polaris bring-up, see [scanout memory](SCANOUT_MEMORY.md) and
[staged framebuffer targets](POLARIS_TARGETS.md) for backing and binding
contracts; [surface capture](POLARIS_SURFACES.md), [joint inventory](POLARIS_INVENTORY.md),
and [pipe state](POLARIS_PIPE_STATE.md) for diagnostics and their qualification
records; and [memory exclusions](POLARIS_MEMORY_PLAN.md) and
[stopped-plane preparation](POLARIS_STOP.md) for planning and CPU-only checks.
These pages do not establish live VRAM ownership or qualify a physical stop
operation.

Keep one maintained reference per topic. Update the owning reference when a
contract changes, and link to it from overview pages instead of copying its
full details. Use Git history for superseded text rather than adding numbered
or `UPDATED` copies beside current documents.

Interface constants and executable behavior live in the source. A document's
reviewed revision tells readers which source it describes; a test name or
example output does not establish that a new build or platform was tested.
