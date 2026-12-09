// ============================================================================
//  fx_hv_sdk.h - FX.RIP Ring -1 Hypervisor Userland C / ASM Developer SDK
//
//  Drop-in header for writing custom userland C, C++, or Assembly tools on
//  Windows or Arch Linux that program the Ring -1 hypervisor at runtime:
//    - Arbitrary CPUID leaf / subleaf spoofing (64 dynamic rule slots)
//    - Arbitrary 48-byte Processor Brand String spoofing (+ AMD MSRs)
//    - Arbitrary MSR read/write spoofing & raw Ring -1 RDMSR / WRMSR
//    - Nested Page Table (NPT) 4 KiB physical page shadowing & remapping
//    - Driverless Physical RAM & 64-bit MMIO BAR read/write (0 .. 512 GiB)
//    - Driverless I/O Port IN/OUT (ThinkPad EC 0x62/0x66 fan/sensors, PCI, CMOS)
//    - Driverless AMD SMN (System Management Network) internal bus read/write
// ============================================================================
#pragma once
#include <stdint.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

#define FX_HV_MAGIC            0x46585250u           // 'FXRP'
#define FX_HV_SIG              0x4658485632303030ull  // "FXHV2000"
#define FX_DEFAULT_AUTH_KEY    0x46585F4341505F31ull  // "FX_CAP_1"

// Hypercall Command IDs (passed in RCX with RAX = FX_HV_MAGIC)
#define FX_CMD_PING            0x00u
#define FX_CMD_STATS           0x01u
#define FX_CMD_SET_BRAND       0x02u
#define FX_CMD_GET_BRAND       0x03u
#define FX_CMD_GET_CPU_STATE   0x04u
#define FX_CMD_GET_FW_TABLES   0x05u
#define FX_CMD_SET_TSC_OFFSET  0x06u
#define FX_CMD_SET_STEALTH     0x07u
#define FX_CMD_AUTH_UNLOCK     0x08u
#define FX_CMD_AUTH_LOCK       0x09u
#define FX_CMD_SET_STEALTH_FLAGS 0x0Au
#define FX_CMD_GET_STEALTH_FLAGS 0x0Bu
#define FX_CMD_SYNC_CORE       0x0Cu
#define FX_CMD_GET_CORE_STATUS 0x0Du
#define FX_CMD_ENLIST_PREP     0x0Eu

#define FX_STEALTH_TSC            (1u << 0)
#define FX_STEALTH_HIDE_CPUID     (1u << 1)
#define FX_STEALTH_UD_BAD_VMMCALL (1u << 2)
#define FX_STEALTH_HIDE_HV_RAM    (1u << 3)
#define FX_STEALTH_ALL            (FX_STEALTH_TSC | FX_STEALTH_HIDE_CPUID | FX_STEALTH_UD_BAD_VMMCALL | FX_STEALTH_HIDE_HV_RAM)

#define FX_CMD_CPUID_SET_RULE  0x10u
#define FX_CMD_CPUID_CLR_RULE  0x11u
#define FX_CMD_CPUID_CLR_ALL   0x12u

#define FX_CMD_MSR_SET_RULE    0x20u
#define FX_CMD_MSR_CLR_RULE    0x21u
#define FX_CMD_RDMSR           0x22u
#define FX_CMD_WRMSR           0x23u

#define FX_CMD_PHYS_READ64     0x30u
#define FX_CMD_PHYS_WRITE64    0x31u
#define FX_CMD_PHYS_COPY_OUT   0x32u
#define FX_CMD_PHYS_COPY_IN    0x33u
#define FX_CMD_GVA_TO_GPA      0x34u
#define FX_CMD_VIRT_QUERY_PTE  0x35u
#define FX_CMD_VIRT_READ       0x36u
#define FX_CMD_VIRT_WRITE      0x37u
#define FX_CMD_VIRT_SCAN       0x38u

#define FX_CMD_NPT_SHADOW_4K   0x40u
#define FX_CMD_NPT_REMAP_4K    0x41u
#define FX_CMD_NPT_RESTORE_4K  0x42u
#define FX_CMD_EXEC_PROTECT_SET 0x43u
#define FX_CMD_EXEC_PROTECT_CLR 0x44u
#define FX_CMD_EXEC_PF_POLL    0x45u

#define FX_CMD_PORT_IN         0x50u
#define FX_CMD_PORT_OUT        0x51u
#define FX_CMD_SMN_READ        0x52u
#define FX_CMD_SMN_WRITE       0x53u
#define FX_CMD_PORT_SET_RULE   0x54u
#define FX_CMD_PORT_CLR_RULE   0x55u

#define FX_CMD_BP_SET          0x60u
#define FX_CMD_BP_CLR          0x61u
#define FX_CMD_BP_POLL         0x62u
#define FX_CMD_CR3_WATCH       0x63u
#define FX_CMD_CR3_POLL        0x64u

#define FX_BP_EXEC             0u
#define FX_BP_WRITE            1u
#define FX_BP_RW               3u
#define FX_BP_FLAG_ACTIVE      (1u << 0)
#define FX_BP_FLAG_ONESHOT     (1u << 1)

// MSR Rule Flags
#define FX_MSR_TRAP_READ       (1u << 0)
#define FX_MSR_TRAP_WRITE      (1u << 1)
#define FX_MSR_UPDATE_ON_WRITE (1u << 2)

typedef struct fx_exec_protect_req {
    uint64_t target_cr3;
    uint64_t base_va;
    uint64_t size;
    uint64_t flags;
} fx_exec_protect_req;

typedef struct fx_cpuid_rule {
    uint32_t active;
    uint32_t match_subleaf;
    uint32_t leaf;
    uint32_t subleaf;
    uint32_t and_mask[4]; // EAX, EBX, ECX, EDX mask on real hardware output (0 = overwrite)
    uint32_t or_val[4];   // EAX, EBX, ECX, EDX value ORed into output
} fx_cpuid_rule;

typedef struct fx_virt_rw_req {
    uint64_t target_cr3;
    uint64_t target_gva;
    uint64_t local_gva;
    uint64_t size;
    uint64_t flags;
} fx_virt_rw_req;

typedef struct fx_virt_scan_req {
    uint64_t target_cr3;
    uint64_t start_gva;
    uint64_t scan_len;
    uint64_t out_matches_gva;
    uint32_t pattern_len;
    uint32_t max_matches;
    uint32_t flags;
    uint32_t reserved;
    uint8_t  pattern[64];
    uint8_t  mask[64];
} fx_virt_scan_req;

typedef struct fx_bp_req {
    uint32_t slot;
    uint32_t type;
    uint32_t size;
    uint32_t flags;
    uint64_t addr;
    uint64_t target_cr3;
    uint64_t redirect_rip;
} fx_bp_req;

typedef struct fx_bp_event {
    uint64_t rip;
    uint64_t cr3;
    uint64_t rax;
    uint64_t rcx;
    uint64_t rdx;
    uint64_t rbx;
    uint64_t rsp;
    uint64_t rbp;
    uint64_t rsi;
    uint64_t rdi;
    uint64_t r8;
    uint64_t r9;
    uint64_t tsc;
    uint32_t slot;
    uint32_t core_id;
    uint32_t hit_seq;
    uint32_t reserved;
} fx_bp_event;

typedef struct fx_cr3_entry {
    uint64_t cr3;
    uint64_t last_rip;
    uint64_t seen_count;
    uint32_t last_core;
    uint32_t reserved;
} fx_cr3_entry;

typedef struct fx_pf_event {
    uint64_t cr3;
    uint64_t rip;
    uint64_t fault_va;
    uint64_t rsp;
    uint64_t info1;
    uint32_t core_id;
    uint32_t seq;
} fx_pf_event;

// Assembly VMMCALL bridge (linked from entry.obj on MSVC, or inline asm on GCC/Clang)
#if defined(_MSC_VER)
extern uint64_t fx_hypercall(uint64_t cmd, uint64_t arg1, uint64_t arg2, uint64_t arg3,
                             uint64_t *out_rbx, uint64_t *out_rcx, uint64_t *out_rdx);
#else
static inline uint64_t fx_hypercall(uint64_t cmd, uint64_t arg1, uint64_t arg2, uint64_t arg3,
                                    uint64_t *out_rbx, uint64_t *out_rcx, uint64_t *out_rdx) {
    uint64_t rax = FX_HV_MAGIC, rbx = 0, rcx = cmd, rdx = arg1;
    register uint64_t r8 __asm__("r8") = arg2;
    register uint64_t r9 __asm__("r9") = arg3;
    __asm__ volatile("vmmcall"
                     : "+a"(rax), "=b"(rbx), "+c"(rcx), "+d"(rdx), "+r"(r8), "+r"(r9)
                     :
                     : "memory");
    if (out_rbx) *out_rbx = rbx;
    if (out_rcx) *out_rcx = rcx;
    if (out_rdx) *out_rdx = rdx;
    return rax;
}
#endif

// ---- High-Level C SDK Wrappers ---------------------------------------------

static inline int fx_hv_is_active(void) {
    uint64_t sig = fx_hypercall(FX_CMD_PING, 0, 0, 0, NULL, NULL, NULL);
    return (sig == FX_HV_SIG);
}

static inline int fx_hv_auth_unlock(uint64_t auth_key) {
    return fx_hypercall(FX_CMD_AUTH_UNLOCK, auth_key, 0, 0, NULL, NULL, NULL) == FX_HV_SIG;
}

static inline int fx_hv_auth_lock(uint64_t new_auth_key) {
    return fx_hypercall(FX_CMD_AUTH_LOCK, new_auth_key, 0, 0, NULL, NULL, NULL) == FX_HV_SIG;
}

// Set or clear 48-byte CPU Brand String spoof (pass NULL or "" to restore real brand)
static inline int fx_hv_set_brand(const char *brand_str) {
    char buf[48];
    memset(buf, 0, sizeof(buf));
    if (brand_str && brand_str[0]) {
        size_t n = strlen(brand_str);
        if (n > 47) n = 47;
        memcpy(buf, brand_str, n);
    }
    volatile char touch = buf[0];
    (void)touch;
    return fx_hypercall(FX_CMD_SET_BRAND, (uint64_t)(uintptr_t)buf, 0, 0, NULL, NULL, NULL) == FX_HV_SIG;
}

// Replace a full CPUID leaf (and optional subleaf) with custom EAX, EBX, ECX, EDX values
static inline uint64_t fx_hv_spoof_cpuid_leaf(uint32_t leaf, int match_subleaf, uint32_t subleaf,
                                              uint32_t eax, uint32_t ebx, uint32_t ecx, uint32_t edx) {
    volatile fx_cpuid_rule rule;
    memset((void *)&rule, 0, sizeof(rule));
    rule.active        = 1;
    rule.match_subleaf = match_subleaf ? 1u : 0u;
    rule.leaf          = leaf;
    rule.subleaf       = subleaf;
    rule.or_val[0]     = eax;
    rule.or_val[1]     = ebx;
    rule.or_val[2]     = ecx;
    rule.or_val[3]     = edx;
    return fx_hypercall(FX_CMD_CPUID_SET_RULE, (uint64_t)(uintptr_t)&rule, 0, 0, NULL, NULL, NULL);
}

// Custom mask+OR rule on a CPUID leaf (keep real bits where and_mask=1, override where and_mask=0)
static inline uint64_t fx_hv_cpuid_set_rule(const fx_cpuid_rule *rule) {
    volatile uint32_t touch = rule->leaf;
    (void)touch;
    return fx_hypercall(FX_CMD_CPUID_SET_RULE, (uint64_t)(uintptr_t)rule, 0, 0, NULL, NULL, NULL);
}

static inline uint64_t fx_hv_cpuid_clear_leaf(uint32_t leaf) {
    return fx_hypercall(FX_CMD_CPUID_CLR_RULE, leaf, 0xFFFFFFFFu, 0, NULL, NULL, NULL);
}

static inline void fx_hv_cpuid_clear_all(void) {
    fx_hypercall(FX_CMD_CPUID_CLR_ALL, 0, 0, 0, NULL, NULL, NULL);
}

// Dynamic MSR spoofing & raw hardware MSR access
static inline uint64_t fx_hv_msr_set_spoof(uint32_t msr, uint64_t spoof_val, uint32_t flags) {
    return fx_hypercall(FX_CMD_MSR_SET_RULE, msr, spoof_val, flags, NULL, NULL, NULL);
}

static inline uint64_t fx_hv_msr_clear_spoof(uint32_t msr) {
    return fx_hypercall(FX_CMD_MSR_CLR_RULE, msr, 0, 0, NULL, NULL, NULL);
}

static inline uint64_t fx_hv_rdmsr(uint32_t msr) {
    return fx_hypercall(FX_CMD_RDMSR, msr, 0, 0, NULL, NULL, NULL);
}

static inline int fx_hv_wrmsr(uint32_t msr, uint64_t val) {
    return (int)fx_hypercall(FX_CMD_WRMSR, msr, val, 0, NULL, NULL, NULL);
}

// Physical RAM & 64-bit MMIO BAR access
static inline uint64_t fx_hv_phys_read64(uint64_t gpa) {
    return fx_hypercall(FX_CMD_PHYS_READ64, gpa, 0, 0, NULL, NULL, NULL);
}

static inline int fx_hv_phys_write64(uint64_t gpa, uint64_t val) {
    return (int)fx_hypercall(FX_CMD_PHYS_WRITE64, gpa, val, 0, NULL, NULL, NULL);
}

static inline uint64_t fx_hv_phys_read(uint64_t src_gpa, void *dst_buf, uint64_t len) {
    memset(dst_buf, 0, (size_t)len);
    return fx_hypercall(FX_CMD_PHYS_COPY_OUT, (uint64_t)(uintptr_t)dst_buf, src_gpa, len, NULL, NULL, NULL);
}

static inline uint64_t fx_hv_phys_write(uint64_t dst_gpa, const void *src_buf, uint64_t len) {
    volatile uint8_t touch = *(const volatile uint8_t *)src_buf;
    (void)touch;
    return fx_hypercall(FX_CMD_PHYS_COPY_IN, dst_gpa, (uint64_t)(uintptr_t)src_buf, len, NULL, NULL, NULL);
}

static inline uint64_t fx_hv_gva_to_gpa(const void *gva) {
    return fx_hypercall(FX_CMD_GVA_TO_GPA, (uint64_t)(uintptr_t)gva, 0, 0, NULL, NULL, NULL);
}

// Nested Page Table (NPT) 4 KiB Shadowing (for spoofing SMBIOS, DMI, ACPI tables, or MMIO pages in place)
static inline uint64_t fx_hv_npt_shadow_4k(uint64_t target_gpa) {
    return fx_hypercall(FX_CMD_NPT_SHADOW_4K, target_gpa, 0, 0, NULL, NULL, NULL);
}

static inline int fx_hv_npt_remap_4k(uint64_t target_gpa, uint64_t new_hpa, uint64_t flags) {
    return (int)fx_hypercall(FX_CMD_NPT_REMAP_4K, target_gpa, new_hpa, flags, NULL, NULL, NULL);
}

static inline int fx_hv_npt_restore_4k(uint64_t target_gpa) {
    return (int)fx_hypercall(FX_CMD_NPT_RESTORE_4K, target_gpa, 0, 0, NULL, NULL, NULL);
}

// Raw Ring -1 Hardware I/O Ports & AMD SMN Bus
static inline uint32_t fx_hv_port_in(uint16_t port, uint32_t width) {
    return (uint32_t)fx_hypercall(FX_CMD_PORT_IN, port, width, 0, NULL, NULL, NULL);
}

static inline void fx_hv_port_out(uint16_t port, uint32_t width, uint32_t val) {
    fx_hypercall(FX_CMD_PORT_OUT, port, width, val, NULL, NULL, NULL);
}

static inline uint32_t fx_hv_smn_read(uint32_t smn_addr) {
    return (uint32_t)fx_hypercall(FX_CMD_SMN_READ, smn_addr, 0, 0, NULL, NULL, NULL);
}

static inline void fx_hv_smn_write(uint32_t smn_addr, uint32_t val) {
    fx_hypercall(FX_CMD_SMN_WRITE, smn_addr, val, 0, NULL, NULL, NULL);
}

// Programmable I/O Port Spoofing (IOPM + VMEXIT_IOIO in Ring -1)
static inline uint64_t fx_hv_port_set_spoof(uint16_t port, uint32_t spoof_val, uint16_t flags) {
    return fx_hypercall(FX_CMD_PORT_SET_RULE, port, spoof_val, flags, NULL, NULL, NULL);
}

static inline uint64_t fx_hv_port_clear_spoof(uint16_t port) {
    return fx_hypercall(FX_CMD_PORT_CLR_RULE, port, 0, 0, NULL, NULL, NULL);
}

// Instant KASLR Bypass & Live Kernel State Discovery
static inline void fx_hv_get_kernel_state(uint64_t *out_cr3, uint64_t *out_lstar,
                                          uint64_t *out_kpcr, uint64_t *out_idtr) {
    uint64_t rbx = 0, rcx = 0, rdx = 0;
    uint64_t rax = fx_hypercall(FX_CMD_GET_CPU_STATE, 0, 0, 0, &rbx, &rcx, &rdx);
    if (out_cr3)   *out_cr3   = rax;
    if (out_lstar) *out_lstar = rbx;
    if (out_kpcr)  *out_kpcr  = rcx;
    if (out_idtr)  *out_idtr  = rdx;
}

// Instant Physical SMBIOS & ACPI Firmware Table Discovery
static inline void fx_hv_get_fw_tables(uint64_t *out_smbios3_pa, uint64_t *out_smbios2_pa,
                                       uint64_t *out_acpi20_pa, uint64_t *out_acpi10_pa) {
    uint64_t rbx = 0, rcx = 0, rdx = 0;
    uint64_t rax = fx_hypercall(FX_CMD_GET_FW_TABLES, 0, 0, 0, &rbx, &rcx, &rdx);
    if (out_smbios3_pa) *out_smbios3_pa = rax;
    if (out_smbios2_pa) *out_smbios2_pa = rbx;
    if (out_acpi20_pa)  *out_acpi20_pa  = rcx;
    if (out_acpi10_pa)  *out_acpi10_pa  = rdx;
}

// Hardware RDTSC / RDTSCP Stealth Compensation & TSC Offset Control
static inline int fx_hv_set_stealth_tsc(int enable) {
    return (int)fx_hypercall(FX_CMD_SET_STEALTH, enable ? 1ull : 0ull, 0, 0, NULL, NULL, NULL);
}

static inline uint64_t fx_hv_set_tsc_offset(int64_t offset) {
    return fx_hypercall(FX_CMD_SET_TSC_OFFSET, (uint64_t)offset, 0, 0, NULL, NULL, NULL);
}

static inline uint32_t fx_hv_set_stealth_flags(uint32_t flags, uint64_t tsc_exit_overhead, uint64_t *out_overhead) {
    uint64_t rbx = 0;
    uint64_t ret = fx_hypercall(FX_CMD_SET_STEALTH_FLAGS, flags, tsc_exit_overhead, 0, &rbx, NULL, NULL);
    if (out_overhead) *out_overhead = rbx;
    return (uint32_t)ret;
}

static inline uint32_t fx_hv_get_stealth_flags(uint64_t *out_overhead, uint64_t *out_state_gen, uint64_t *out_hidden_pages) {
    uint64_t rbx = 0, rcx = 0, rdx = 0;
    uint64_t ret = fx_hypercall(FX_CMD_GET_STEALTH_FLAGS, 0, 0, 0, &rbx, &rcx, &rdx);
    if (out_overhead)     *out_overhead     = rbx;
    if (out_state_gen)    *out_state_gen    = rcx;
    if (out_hidden_pages) *out_hidden_pages = rdx;
    return (uint32_t)ret;
}

static inline uint32_t fx_hv_sync_core(uint64_t *out_exits, uint64_t *out_spoofs, uint64_t *out_tsc_off) {
    return (uint32_t)fx_hypercall(FX_CMD_SYNC_CORE, 0, 0, 0, out_exits, out_spoofs, out_tsc_off);
}

static inline uint64_t fx_hv_get_core_status(uint64_t *out_live_mask, uint64_t *out_booted_mask, uint64_t *out_exec_ranges) {
    return fx_hypercall(FX_CMD_GET_CORE_STATUS, 0, 0, 0, out_live_mask, out_booted_mask, out_exec_ranges);
}

static inline int fx_hv_exec_protect_set(uint64_t target_cr3, uint64_t base_va, uint64_t size, uint64_t flags) {
    volatile fx_exec_protect_req req;
    req.target_cr3 = target_cr3;
    req.base_va    = base_va;
    req.size       = size;
    req.flags      = flags;
    return fx_hypercall(FX_CMD_EXEC_PROTECT_SET, (uint64_t)(uintptr_t)&req, 0, 0, NULL, NULL, NULL) != 0;
}

static inline uint32_t fx_hv_exec_protect_clr(uint64_t target_cr3, uint64_t base_va) {
    return (uint32_t)fx_hypercall(FX_CMD_EXEC_PROTECT_CLR, target_cr3, base_va, 0, NULL, NULL, NULL);
}

static inline uint32_t fx_hv_exec_pf_poll(fx_pf_event *out_events, uint32_t max_events, uint64_t *out_total) {
    return (uint32_t)fx_hypercall(FX_CMD_EXEC_PF_POLL, (uint64_t)(uintptr_t)out_events,
                                    (uint64_t)max_events, 0, out_total, NULL, NULL);
}

// Cross-Process Virtual Memory, Page Table Inspection & Ring -1 AOB Scanning
static inline uint64_t fx_hv_virt_query_pte(uint64_t target_cr3, const void *gva,
                                            uint64_t *out_pte, uint64_t *out_page_size, uint64_t *out_eff_flags) {
    return fx_hypercall(FX_CMD_VIRT_QUERY_PTE, (uint64_t)(uintptr_t)gva, target_cr3, 0,
                        out_pte, out_page_size, out_eff_flags);
}

static inline uint64_t fx_hv_virt_read(uint64_t target_cr3, uint64_t target_gva, void *local_buf, uint64_t size) {
    if (!local_buf || size == 0) return 0;
    volatile uint8_t *p = (volatile uint8_t *)local_buf;
    for (uint64_t off = 0; off < size; off += 4096ull) p[off] = 0;
    p[size - 1] = 0;
    volatile fx_virt_rw_req req;
    req.target_cr3 = target_cr3;
    req.target_gva = target_gva;
    req.local_gva  = (uint64_t)(uintptr_t)local_buf;
    req.size       = size;
    req.flags      = 0;
    return fx_hypercall(FX_CMD_VIRT_READ, (uint64_t)(uintptr_t)&req, 0, 0, NULL, NULL, NULL);
}

static inline uint64_t fx_hv_virt_write(uint64_t target_cr3, uint64_t target_gva, const void *local_buf, uint64_t size) {
    if (!local_buf || size == 0) return 0;
    const volatile uint8_t *p = (const volatile uint8_t *)local_buf;
    volatile uint8_t sink = 0;
    for (uint64_t off = 0; off < size; off += 4096ull) sink ^= p[off];
    sink ^= p[size - 1];
    (void)sink;
    volatile fx_virt_rw_req req;
    req.target_cr3 = target_cr3;
    req.target_gva = target_gva;
    req.local_gva  = (uint64_t)(uintptr_t)local_buf;
    req.size       = size;
    req.flags      = 0;
    return fx_hypercall(FX_CMD_VIRT_WRITE, (uint64_t)(uintptr_t)&req, 0, 0, NULL, NULL, NULL);
}

static inline uint32_t fx_hv_virt_scan(uint64_t target_cr3, uint64_t start_gva, uint64_t scan_len,
                                       const uint8_t *pattern, const uint8_t *mask, uint32_t pattern_len,
                                       uint64_t *out_matches, uint32_t max_matches, uint64_t *out_bytes_scanned) {
    if (!pattern || !out_matches || pattern_len == 0 || pattern_len > 64u || max_matches == 0) return 0;
    for (uint32_t i = 0; i < max_matches; ++i) ((volatile uint64_t *)out_matches)[i] = 0;
    volatile fx_virt_scan_req req;
    memset((void *)&req, 0, sizeof(req));
    req.target_cr3      = target_cr3;
    req.start_gva       = start_gva;
    req.scan_len        = scan_len;
    req.out_matches_gva = (uint64_t)(uintptr_t)out_matches;
    req.pattern_len     = pattern_len;
    req.max_matches     = max_matches;
    for (uint32_t i = 0; i < pattern_len; ++i) {
        req.pattern[i] = pattern[i];
        req.mask[i]    = mask ? mask[i] : 0xFFu;
    }
    return (uint32_t)fx_hypercall(FX_CMD_VIRT_SCAN, (uint64_t)(uintptr_t)&req, 0, 0, out_bytes_scanned, NULL, NULL);
}

// Ring -1 Invisible Hardware Breakpoints (DR0..DR3) & CR3 Switch Observer
static inline int fx_hv_bp_set(uint32_t slot, uint32_t type, uint32_t size, uint32_t flags,
                               uint64_t addr, uint64_t target_cr3, uint64_t redirect_rip) {
    volatile fx_bp_req req;
    req.slot         = slot;
    req.type         = type;
    req.size         = size;
    req.flags        = flags | FX_BP_FLAG_ACTIVE;
    req.addr         = addr;
    req.target_cr3   = target_cr3;
    req.redirect_rip = redirect_rip;
    return fx_hypercall(FX_CMD_BP_SET, (uint64_t)(uintptr_t)&req, 0, 0, NULL, NULL, NULL) != 0;
}

static inline uint32_t fx_hv_bp_clear(uint32_t slot) {
    return (uint32_t)fx_hypercall(FX_CMD_BP_CLR, slot, 0, 0, NULL, NULL, NULL);
}

static inline uint32_t fx_hv_bp_poll(fx_bp_event *out_events, uint32_t max_events,
                                     uint64_t *out_total_hits, uint64_t *out_dropped, uint64_t *out_active_mask) {
    if (!out_events || max_events == 0) return 0;
    memset(out_events, 0, (size_t)max_events * sizeof(fx_bp_event));
    return (uint32_t)fx_hypercall(FX_CMD_BP_POLL, (uint64_t)(uintptr_t)out_events, max_events, 0,
                                  out_total_hits, out_dropped, out_active_mask);
}

static inline int fx_hv_cr3_watch(int enable) {
    return (int)fx_hypercall(FX_CMD_CR3_WATCH, enable ? 1ull : 0ull, 0, 0, NULL, NULL, NULL);
}

static inline uint32_t fx_hv_cr3_poll(fx_cr3_entry *out_entries, uint32_t max_entries, uint64_t *out_total_unique) {
    if (!out_entries || max_entries == 0) return 0;
    memset(out_entries, 0, (size_t)max_entries * sizeof(fx_cr3_entry));
    return (uint32_t)fx_hypercall(FX_CMD_CR3_POLL, (uint64_t)(uintptr_t)out_entries, max_entries, 0,
                                  out_total_unique, NULL, NULL);
}

// ThinkPad Embedded Controller (ACPI EC ports 0x62 Data / 0x66 Command) helpers
static inline int fx_hv_ec_wait_ibf(void) {
    for (int i = 0; i < 20000; ++i)
        if ((fx_hv_port_in(0x66, 1) & 0x02u) == 0) return 1;
    return 0;
}

static inline int fx_hv_ec_wait_obf(void) {
    for (int i = 0; i < 20000; ++i)
        if ((fx_hv_port_in(0x66, 1) & 0x01u) != 0) return 1;
    return 0;
}

static inline int fx_hv_ec_read_safe(uint8_t reg, uint8_t *out_val) {
    if (!fx_hv_ec_wait_ibf()) return 0;
    fx_hv_port_out(0x66, 1, 0x80u); // RD_EC
    if (!fx_hv_ec_wait_ibf()) return 0;
    fx_hv_port_out(0x62, 1, reg);
    if (!fx_hv_ec_wait_obf()) return 0;
    if (out_val) *out_val = (uint8_t)fx_hv_port_in(0x62, 1);
    return 1;
}

static inline uint8_t fx_hv_ec_read(uint8_t reg) {
    uint8_t v = 0xFFu;
    fx_hv_ec_read_safe(reg, &v);
    return v;
}

static inline int fx_hv_ec_write(uint8_t reg, uint8_t val) {
    if (!fx_hv_ec_wait_ibf()) return 0;
    fx_hv_port_out(0x66, 1, 0x81u); // WR_EC
    if (!fx_hv_ec_wait_ibf()) return 0;
    fx_hv_port_out(0x62, 1, reg);
    if (!fx_hv_ec_wait_ibf()) return 0;
    fx_hv_port_out(0x62, 1, val);
    return 1;
}

#ifdef __cplusplus
}
#endif
