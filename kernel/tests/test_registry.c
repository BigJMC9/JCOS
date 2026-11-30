#include "test_registry.h"
#include "scanout_memory_test.h"
#include "display_lease_test.h"
#include "polaris_native_test.h"
#include "graphics_policy_test.h"
#include "graphics_worker_test.h"
#include "device_register_reader_test.h"
#include "display_probe_test.h"
#include "polaris_read_profile_test.h"
#include "display_service_test.h"
#include "native_presentation_test.h"
#include "display_surface_test.h"

#include "capability_test.h"
#include "constructor_test.h"
#include "console_service_test.h"
#include "console_client_test.h"
#include "console_input_test.h"
#include "boot_archive_policy_test.h"
#include "elf_malformed_test.h"
#include "elf_reclaim_test.h"
#include "execution_profile_test.h"
#include "force_thread_test.h"
#include "foreground_launch_policy_test.h"
#include "ipc_timeout_order_test.h"
#include "ipc_wait_order_test.h"
#include "interrupt_state_test.h"
#include "lib.h"
#include "peer_death_test.h"
#include "pci_assignment_test.h"
#include "pci_bar_access_test.h"
#include "pci_bar_resource_test.h"
#include "pci_config_test.h"
#include "pci_dma_buffer_test.h"
#include "pci_dma_submission_test.h"
#include "pci_device_recovery_test.h"
#include "pci_irq_resource_test.h"
#include "pci_irq_router_test.h"
#include "program_launch_test.h"
#include "program_startup_test.h"
#include "runtime_preemption_test.h"
#include "service_order_test.h"
#include "supervisor_recovery_test.h"
#include "managed_service_test.h"
#include "service_recovery_acceptance_test.h"
#include "service_policy_test.h"
#include "scheduler_idle_test.h"
#include "scheduler_idle_exit_test.h"
#include "process_terminate_test.h"
#include "process_exit_test.h"
#include "process_exit_queue_test.h"
#include "lifetime_ipc_acceptance_test.h"
#include "lifetime_stress_test.h"
#include "permission_audit_test.h"
#include "stack_reclaim_test.h"
#include "system_console_test.h"
#include "user_ipc_cancel_test.h"
#include "user_process_cleanup_test.h"
#include "user_protection_test.h"
#include "user_stack_guard_test.h"
#include "user_runtime_block_test.h"
#include "user_runtime_test.h"
#include "userspace_shell_test.h"
#include "usb_host_test.h"
#include "user_test_fixture.h"
#include "vmm_reclaim_test.h"

#define KERNEL_TEST_CAPACITY 65U

static KernelTest g_tests[KERNEL_TEST_CAPACITY];
static u32 g_test_count;
static bool g_test_registry_initialized;

static void kernel_test_add(const char *name, const char *description, KernelTestGroup group,
    void (*run)(void), void (*cleanup)(void)) {
    if (g_test_count >= KERNEL_TEST_CAPACITY) return;
    KernelTest *test = &g_tests[g_test_count++];
    test->name = name;
    test->description = description;
    test->group = group;
    test->run = run;
    test->cleanup = cleanup;
    test->live_preemption = false;
    test->deep_runs = 1U;
}

static void kernel_test_add_live(const char *name, const char *description, KernelTestGroup group,
    void (*run)(void), void (*cleanup)(void)) {
    u32 before = g_test_count;
    kernel_test_add(name, description, group, run, cleanup);
    if (g_test_count == before + 1U) {
        g_tests[before].live_preemption = true;
        g_tests[before].deep_runs = 4U;
    }
}

static void kernel_test_set_deep_runs(const char *name, u32 runs) {
    if (!name || !runs) return;
    for (u32 i = 0; i < g_test_count; ++i) {
        if (k_strieq(name, g_tests[i].name)) {
            g_tests[i].deep_runs = runs;
            return;
        }
    }
}

static void kernel_test_registry_init(void) {
    if (g_test_registry_initialized) return;
    g_test_registry_initialized = true;
    kernel_test_add("scanout-memory","offset allocator/exclusions, stale identities, pins and retained quarantine; no GPU IO",
        KERNEL_TEST_ACCEPTANCE,scanout_memory_test_run,0);
    kernel_test_add_live("native-presentation","generation-bound normal GUI,app input and isolated presenter/compositor recovery",
        KERNEL_TEST_ACCEPTANCE,native_presentation_test_run,native_presentation_test_cleanup_run);
    kernel_test_add_live("graphics-worker","periodic independent work, actual Ring3 policy/driver failures and safe worker drain",
        KERNEL_TEST_ACCEPTANCE,graphics_worker_test_run,graphics_worker_test_cleanup_run);
    kernel_test_add_live("graphics-policy","Ring3 recovery decisions, stale-session refusals and unchanged supervisor authority",
        KERNEL_TEST_ACCEPTANCE,graphics_policy_test_run,graphics_policy_test_cleanup_run);
    kernel_test_add_live("polaris-native","reserved Ring3 rescue, read-only pages, bounded faults and fresh diagnostic pixels",
        KERNEL_TEST_ACCEPTANCE,polaris_native_test_run,polaris_native_test_cleanup_run);
    kernel_test_add_live("device-register-reader", "Ring3 semantic register reads, read-only capability, revocation and stale identity refusal",
        KERNEL_TEST_ACCEPTANCE, device_register_reader_test_run, device_register_reader_test_cleanup_run);
    kernel_test_add("display-lease", "validated GOP resource and exclusive framebuffer ownership handoff",
        KERNEL_TEST_ACCEPTANCE, display_lease_test_run, display_lease_test_cleanup_run);
    kernel_test_add_live("display-service", "Ring3 GOP service direct mapping, fault recovery and restart",
        KERNEL_TEST_ACCEPTANCE, display_service_test_run, display_service_test_cleanup_run);
    kernel_test_add_live("display-surface", "bounded shared RGB332 surface from Ring3 app through display service",
        KERNEL_TEST_ACCEPTANCE, display_surface_test_run, display_surface_test_cleanup_run);
    kernel_test_add("polaris-read-profile", "finite capture policy and immutable physical qualification refusals",
        KERNEL_TEST_ACCEPTANCE, polaris_read_profile_test_run, 0);
    kernel_test_add("display-probe", "read-only PCI display inventory, malformed snapshots and GOP provenance",
        KERNEL_TEST_ACCEPTANCE, display_probe_test_run, 0);
    kernel_test_add("pci-assignment", "exclusive PCI function ownership, quiesce and quarantine lifecycle",
        KERNEL_TEST_ACCEPTANCE, pci_assignment_test_run, pci_assignment_test_cleanup_run);
    kernel_test_add("pci-config", "serialized PCI config access and non-destructive BAR bounds discovery",
        KERNEL_TEST_ACCEPTANCE, pci_config_test_run, 0);
    kernel_test_add("pci-bar-resource", "capability-bound PCI BAR identity, bounds and parent lifetime",
        KERNEL_TEST_ACCEPTANCE, pci_bar_resource_test_run, pci_bar_resource_test_cleanup_run);
    kernel_test_add("pci-bar-access", "page-exact PCI MMIO mappings and mediated port-I/O authority",
        KERNEL_TEST_ACCEPTANCE, pci_bar_access_test_run, pci_bar_access_test_cleanup_run);
    kernel_test_add("pci-irq-resource", "capability-bound IRQ delivery, acknowledgement and storm containment",
        KERNEL_TEST_ACCEPTANCE, pci_irq_resource_test_run, pci_irq_resource_test_cleanup_run);
    kernel_test_add("pci-irq-router", "masked IOAPIC source leasing and PCI legacy INTx vector ownership",
        KERNEL_TEST_ACCEPTANCE, pci_irq_router_test_run, pci_irq_router_test_cleanup_run);
    kernel_test_add("pci-dma-buffer", "mediated DMA storage, active-access pinning and reset quarantine",
        KERNEL_TEST_ACCEPTANCE, pci_dma_buffer_test_run, pci_dma_buffer_test_cleanup_run);
    kernel_test_add("pci-dma-submission", "bounded DMA submission lease, register exclusion and quarantine",
        KERNEL_TEST_ACCEPTANCE, pci_dma_submission_test_run, pci_dma_submission_test_cleanup_run);
    kernel_test_add("pci-device-recovery", "assignment quarantine, IRQ masking and DMA recovery proof",
        KERNEL_TEST_ACCEPTANCE, pci_device_recovery_test_run, pci_device_recovery_test_cleanup_run);
    kernel_test_add_live("pci-driver-hostile", "hung Ring3 driver, IRQ storm and active DMA recovery",
        KERNEL_TEST_ACCEPTANCE, pci_driver_hostile_test_run, pci_driver_hostile_test_cleanup_run);
    kernel_test_add("capability", "capability handles, rights and revoke", KERNEL_TEST_LIFETIME, capability_table_test_run, 0);
    kernel_test_add("capability-lifetime", "capability lifetime and safe storage reuse", KERNEL_TEST_LIFETIME, capability_lifetime_test_run, 0);
    kernel_test_add("constructor", "creation rollback and storage lifetime", KERNEL_TEST_LIFETIME, constructor_test_run, 0);
    kernel_test_add("stack-reclaim", "atomic kernel-stack release and retry", KERNEL_TEST_MEMORY, stack_reclaim_test_run, 0);
    kernel_test_add("permission-audit", "effective page-table W/U/X permission audit", KERNEL_TEST_MEMORY, permission_audit_test_run, user_fixture_cleanup_retry_run);
    kernel_test_add("elf-reclaim", "ELF cleanup failure and retry", KERNEL_TEST_MEMORY, elf_reclaim_test_run, 0);
    kernel_test_add("elf-malformed", "malformed ELF rejection and rollback acceptance", KERNEL_TEST_USERSPACE, elf_malformed_test_run, user_fixture_cleanup_retry_run);
    kernel_test_add("vmm-reclaim", "page-table cleanup failure and retry", KERNEL_TEST_MEMORY, vmm_reclaim_test_run, 0);
    kernel_test_add("force-thread", "forced IPC thread termination", KERNEL_TEST_TASK, force_thread_test_run, force_thread_cleanup_run);
    kernel_test_add("published-cleanup", "published fixture cleanup and retry", KERNEL_TEST_LIFETIME, published_cleanup_test_run, force_thread_cleanup_run);
    kernel_test_add("process-exit", "process-wide user faults and retained terminal records",
        KERNEL_TEST_TASK, process_exit_test_run, user_fixture_cleanup_retry_run);
    kernel_test_add("exit-notify", "durable process-exit owner notification queue",
        KERNEL_TEST_TASK, process_exit_queue_test_run, 0);
    kernel_test_add("process-kill", "forced multi-thread process termination", KERNEL_TEST_TASK, process_terminate_test_run, user_fixture_cleanup_retry_run);
    kernel_test_add("wait-order", "bounded IPC completion ordering", KERNEL_TEST_IPC, ipc_wait_order_test_run, ipc_wait_order_cleanup_run);
    kernel_test_add("peer-death", "owned-endpoint peer-death propagation", KERNEL_TEST_IPC, peer_death_test_run, peer_death_cleanup_run);
    kernel_test_add("timeout", "IPC timeout/deadline ordering", KERNEL_TEST_IPC, ipc_timeout_order_test_run, ipc_timeout_order_cleanup_run);
    kernel_test_add("irq-state", "interrupt-state preservation across critical sections", KERNEL_TEST_SCHEDULING, interrupt_state_test_run, 0);
    kernel_test_add("program-launch", "generic protected program launch, rollback and reap", KERNEL_TEST_USERSPACE, program_launch_test_run, program_launch_test_cleanup_run);
    kernel_test_add("program-startup", "versioned startup ABI and common launcher adoption", KERNEL_TEST_USERSPACE, program_startup_test_run, program_startup_test_cleanup_run);
    kernel_test_add("execution-profile", "single-CPU restricted FP/SIMD execution profile",
        KERNEL_TEST_SCHEDULING, execution_profile_test_run, user_fixture_cleanup_retry_run);
    kernel_test_add("scheduler-idle", "last-runnable blocking and IF-preserving idle wait", KERNEL_TEST_SCHEDULING, scheduler_idle_test_run, scheduler_idle_test_cleanup_run);
    kernel_test_add("scheduler-idle-exit", "last-runnable exit/fault through private idle context", KERNEL_TEST_SCHEDULING, scheduler_idle_exit_test_run, user_fixture_cleanup_retry_run);
    kernel_test_add_live("runtime-preemption", "normal timer preemption and service progress under a spinning client",
        KERNEL_TEST_SCHEDULING, runtime_preemption_test_run, user_fixture_cleanup_retry_run);
    kernel_test_add_live("service-order", "bounded supervisor shutdown under varied scheduling order",
        KERNEL_TEST_SCHEDULING, service_order_test_run, service_order_test_cleanup_run);
    kernel_test_add_live("service-recovery", "supervisor lifecycle, bounded forced shutdown and fault recovery",
        KERNEL_TEST_SCHEDULING, supervisor_recovery_test_run, supervisor_recovery_test_cleanup_run);
    kernel_test_add_live("service-incarnation", "second C service, stale authority and explicit reconnect",
        KERNEL_TEST_ACCEPTANCE, managed_service_test_run, managed_service_test_cleanup_run);
    kernel_test_add_live("service-robustness", "repeated R6 service failure, reconnect and reclaim acceptance",
        KERNEL_TEST_ACCEPTANCE, service_recovery_acceptance_test_run, service_recovery_acceptance_test_cleanup_run);
    kernel_test_add_live("console-service", "userspace console output through versioned protocol and endpoint portal",
        KERNEL_TEST_ACCEPTANCE, console_service_test_run, console_service_test_cleanup_run);
    kernel_test_add_live("console-persistent", "persistent R7 console crash/restart with stable privileged portal",
        KERNEL_TEST_ACCEPTANCE, system_console_test_run, system_console_test_cleanup_run);
    kernel_test_add_live("userspace-shell", "Ring3 normal shell parser and kernel input handoff boundary",
        KERNEL_TEST_ACCEPTANCE, userspace_shell_test_run, userspace_shell_test_cleanup_run);
    kernel_test_add_live("console-app", "standalone Ring3 application using versioned console output authority",
        KERNEL_TEST_ACCEPTANCE, console_client_test_run, console_client_test_cleanup_run);
    kernel_test_add_live("console-input", "foreground Ring3 application with explicit input focus authority",
        KERNEL_TEST_ACCEPTANCE, console_input_test_run, console_input_test_cleanup_run);
    kernel_test_add_live("files-userspace", "Ring3 tar namespace over raw capability-controlled boot archive",
        KERNEL_TEST_ACCEPTANCE, boot_archive_policy_test_run, boot_archive_policy_test_cleanup_run);
    kernel_test_add_live("launch-userspace", "Ring3 pathname policy with generic foreground extent launch",
        KERNEL_TEST_ACCEPTANCE, foreground_launch_policy_test_run, foreground_launch_policy_test_cleanup_run);
    kernel_test_add("usb-host", "xHCI capability model and USB Boot HID descriptor parsing",
        KERNEL_TEST_ACCEPTANCE, usb_host_test_run, 0);
    kernel_test_add_live("service-policy", "Ring3 service naming/executable replacement over generic extent broker",
        KERNEL_TEST_ACCEPTANCE, service_policy_test_run, service_policy_test_cleanup_run);
    kernel_test_add("user-ipc-cancel", "Ring3 IPC cancellation and close", KERNEL_TEST_USERSPACE, user_ipc_cancel_test_run, user_fixture_cleanup_retry_run);
    kernel_test_add("user-process-cleanup", "shared user-process cleanup", KERNEL_TEST_USERSPACE, user_process_cleanup_test_run, user_fixture_cleanup_retry_run);
    kernel_test_add("user-protection", "hardware NX and W^X enforcement", KERNEL_TEST_USERSPACE, user_protection_test_run, user_fixture_cleanup_retry_run);
    kernel_test_add("user-stack-guard", "guarded user-stack overflow containment", KERNEL_TEST_USERSPACE, user_stack_guard_test_run, user_fixture_cleanup_retry_run);
    kernel_test_add("user-runtime", "shared Ring3 C runtime", KERNEL_TEST_USERSPACE, user_runtime_test_run, user_fixture_cleanup_retry_run);
    kernel_test_add("user-runtime-block", "blocking Ring3 C runtime", KERNEL_TEST_USERSPACE, user_runtime_block_test_run, user_fixture_cleanup_retry_run);
    kernel_test_add("lifetime-stress", "IPC/process lifetime recovery stress", KERNEL_TEST_ACCEPTANCE, lifetime_stress_test_run, user_fixture_cleanup_retry_run);
    kernel_test_add("lifetime-ipc-acceptance", "integrated lifetime and IPC robustness gate", KERNEL_TEST_ACCEPTANCE, lifetime_ipc_acceptance_test_run, lifetime_ipc_acceptance_cleanup_run);

    /*
     * Deep mode is deliberately uneven: deterministic model checks stay at one
     * run while lifetime, ordering, scheduling and recovery paths get repeated.
     */
    kernel_test_set_deep_runs("pci-assignment", 4U);
    kernel_test_set_deep_runs("pci-config", 4U);
    kernel_test_set_deep_runs("display-probe", 4U);
    kernel_test_set_deep_runs("pci-bar-resource", 4U);
    kernel_test_set_deep_runs("pci-bar-access", 4U);
    kernel_test_set_deep_runs("pci-irq-resource", 8U);
    kernel_test_set_deep_runs("pci-irq-router", 4U);
    kernel_test_set_deep_runs("pci-dma-buffer", 8U);
    kernel_test_set_deep_runs("pci-dma-submission", 8U);
    kernel_test_set_deep_runs("pci-device-recovery", 8U);
    kernel_test_set_deep_runs("pci-driver-hostile", 8U);
    kernel_test_set_deep_runs("capability-lifetime", 8U);
    kernel_test_set_deep_runs("constructor", 8U);
    kernel_test_set_deep_runs("stack-reclaim", 8U);
    kernel_test_set_deep_runs("elf-reclaim", 8U);
    kernel_test_set_deep_runs("vmm-reclaim", 8U);
    kernel_test_set_deep_runs("force-thread", 8U);
    kernel_test_set_deep_runs("process-exit", 8U);
    kernel_test_set_deep_runs("process-kill", 8U);
    kernel_test_set_deep_runs("wait-order", 16U);
    kernel_test_set_deep_runs("peer-death", 16U);
    kernel_test_set_deep_runs("timeout", 16U);
    kernel_test_set_deep_runs("program-launch", 8U);
    kernel_test_set_deep_runs("program-startup", 8U);
    kernel_test_set_deep_runs("scheduler-idle", 8U);
    kernel_test_set_deep_runs("scheduler-idle-exit", 8U);
    kernel_test_set_deep_runs("runtime-preemption", 16U);
    kernel_test_set_deep_runs("service-order", 16U);
    kernel_test_set_deep_runs("service-recovery", 8U);
    kernel_test_set_deep_runs("service-incarnation", 8U);
    kernel_test_set_deep_runs("service-robustness", 4U);
    kernel_test_set_deep_runs("console-service", 4U);
    kernel_test_set_deep_runs("console-persistent", 4U);
    kernel_test_set_deep_runs("userspace-shell", 4U);
    kernel_test_set_deep_runs("console-app", 4U);
    kernel_test_set_deep_runs("console-input", 4U);
    kernel_test_set_deep_runs("files-userspace", 4U);
    kernel_test_set_deep_runs("launch-userspace", 4U);
    kernel_test_set_deep_runs("service-policy", 4U);
    kernel_test_set_deep_runs("user-ipc-cancel", 8U);
    kernel_test_set_deep_runs("user-process-cleanup", 8U);
    kernel_test_set_deep_runs("user-protection", 4U);
    kernel_test_set_deep_runs("user-stack-guard", 4U);
    kernel_test_set_deep_runs("user-runtime", 8U);
    kernel_test_set_deep_runs("user-runtime-block", 8U);
    kernel_test_set_deep_runs("lifetime-stress", 4U);
    kernel_test_set_deep_runs("lifetime-ipc-acceptance", 4U);
}

u32 kernel_test_registry_count(void) {
    kernel_test_registry_init();
    return g_test_count;
}

const KernelTest *kernel_test_registry_at(u32 index) {
    kernel_test_registry_init();
    return index < g_test_count ? &g_tests[index] : 0;
}

const KernelTest *kernel_test_registry_find(const char *name) {
    kernel_test_registry_init();
    if (!name || !*name) return 0;
    for (u32 i = 0; i < g_test_count; ++i) {
        if (k_strieq(name, g_tests[i].name)) return &g_tests[i];
    }
    return 0;
}

const char *kernel_test_group_slug(KernelTestGroup group) {
    switch (group) {
        case KERNEL_TEST_MEMORY: return "memory";
        case KERNEL_TEST_TASK: return "task";
        case KERNEL_TEST_IPC: return "ipc";
        case KERNEL_TEST_LIFETIME: return "lifetime";
        case KERNEL_TEST_USERSPACE: return "userspace";
        case KERNEL_TEST_SCHEDULING: return "scheduling";
        case KERNEL_TEST_ACCEPTANCE: return "acceptance";
        default: return "unknown";
    }
}

const char *kernel_test_group_title(KernelTestGroup group) {
    switch (group) {
        case KERNEL_TEST_MEMORY: return "MEMORY";
        case KERNEL_TEST_TASK: return "TASKS";
        case KERNEL_TEST_IPC: return "IPC";
        case KERNEL_TEST_LIFETIME: return "CAPABILITIES / LIFETIME";
        case KERNEL_TEST_USERSPACE: return "USERSPACE";
        case KERNEL_TEST_SCHEDULING: return "SCHEDULING";
        case KERNEL_TEST_ACCEPTANCE: return "ACCEPTANCE";
        default: return "OTHER";
    }
}
