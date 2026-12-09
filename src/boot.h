#pragma once
#include "efi.h"

#define offsetof(type, member) ((UINTN)&(((type *)0)->member))
#define EfiRuntimeServicesCode 5

unsigned __int64 __readmsr(unsigned long reg);
void __writemsr(unsigned long reg, unsigned __int64 value);
void __cpuid(int info[4], int leaf);
void __cpuidex(int info[4], int leaf, int subleaf);
unsigned __int64 __readcr0(void);
unsigned __int64 __readcr3(void);
unsigned __int64 __readcr4(void);
void __writecr0(unsigned __int64 value);
void __writecr3(unsigned __int64 value);
void __writecr4(unsigned __int64 value);
unsigned char __inbyte(unsigned short port);
unsigned short __inword(unsigned short port);
unsigned long __indword(unsigned short port);
void __outbyte(unsigned short port, unsigned char data);
void __outword(unsigned short port, unsigned short data);
void __outdword(unsigned short port, unsigned long data);
unsigned __int64 __rdtsc(void);
long _InterlockedExchange(long volatile *Target, long Value);
long _InterlockedIncrement(long volatile *Addend);
__int64 _InterlockedIncrement64(__int64 volatile *Addend);
#pragma intrinsic(__readmsr, __writemsr, __cpuid, __cpuidex, __readcr0, __readcr3, __readcr4, __writecr0, __writecr3, __writecr4)
#pragma intrinsic(__inbyte, __inword, __indword, __outbyte, __outword, __outdword, __rdtsc)
#pragma intrinsic(_InterlockedExchange, _InterlockedIncrement, _InterlockedIncrement64)

typedef struct { UINT16 scan, unicode; } FX_KEY;
typedef struct FX_INPUT {
    EFI_STATUS (EFIAPI *Reset)(struct FX_INPUT *, BOOLEAN);
    EFI_STATUS (EFIAPI *ReadKey)(struct FX_INPUT *, FX_KEY *);
    VOID *WaitForKey;
} FX_INPUT;
typedef EFI_STATUS (EFIAPI *FX_FREE_PAGES)(UINT64, UINTN);
typedef EFI_STATUS (EFIAPI *FX_WAIT)(UINTN, VOID **, UINTN *);

typedef struct {
    UINT64 rbx, rcx, rdx, rsi, rdi, rbp;
    UINT64 r8, r9, r10, r11, r12, r13, r14, r15;
} FX_REGS;

#pragma pack(push, 1)
typedef struct {
    UINT16 cs, ss, ds, es, fs, gs, tr, ldtr;
    UINT16 gdt_limit;
    UINT64 gdt_base;
    UINT16 idt_limit;
    UINT64 idt_base;
} fx_cpu_desc;
#pragma pack(pop)

// ============================================================================
//  FX.RIP Ring -1 Programmable Spoofing & Hardware Control Hypercall ABI
// ============================================================================
#define FX_HV_MAGIC            0x46585250u           // 'FXRP'
#define FX_HV_SIG              0x4658485632303030ull  // "FXHV2000"
#define FX_DEFAULT_AUTH_KEY    0x46585F4341505F31ull  // "FX_CAP_1"

#define FX_CMD_PING            0x00u
#define FX_CMD_STATS           0x01u
#define FX_CMD_SET_BRAND       0x02u
#define FX_CMD_GET_BRAND       0x03u
#define FX_CMD_GET_CPU_STATE   0x04u
#define FX_CMD_GET_FW_TABLES   0x05u
#define FX_CMD_SET_TSC_OFFSET  0x06u
#define FX_CMD_SET_STEALTH     0x07u
#define FX_CMD_AUTH_UNLOCK     0x08u // RDX=auth_key -> unlocks privileged commands on current session
#define FX_CMD_AUTH_LOCK       0x09u // Locks privileged hardware/memory write commands
#define FX_CMD_SET_STEALTH_FLAGS 0x0Au // RDX=bitmask, R8=tsc_exit_overhead (0 = keep)
#define FX_CMD_GET_STEALTH_FLAGS 0x0Bu // Returns RAX=flags, RBX=tsc_overhead, RCX=state_gen, RDX=hidden_pages
#define FX_CMD_SYNC_CORE       0x0Cu // Syncs calling core VMCB/MSRs/DRs; returns core stats
#define FX_CMD_GET_CORE_STATUS 0x0Du // Returns calling core_id in RAX, live_mask in RBX, ap_booted in RCX, exec_ranges in RDX
#define FX_CMD_ENLIST_PREP     0x0Eu // RDX=core_idx, R8=sys_cr3 -> RAX=core_ptr, RBX=ap_enter_pa, RCX=bridge_pml4_pa, RDX=live_mask|(total<<32)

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
#define FX_CMD_AP_WAIT_SIPI    0x7Fu // internal Wait-for-SIPI loop hypercall

#define FX_MAX_CPUID_RULES     64u
#define FX_MAX_MSR_RULES       32u
#define FX_MAX_NPT_SHADOWS     128u
#define FX_MAX_PORT_RULES      32u
#define FX_MAX_CORES           64u
#define FX_MAX_HV_RANGES       256u
#define FX_SPARE_PAGES         512u
#define FX_MAX_BP_SLOTS        4u
#define FX_BP_LOG_CAP          64u
#define FX_CR3_LOG_CAP         64u
#define FX_MAX_EXEC_RANGES     8u
#define FX_PF_LOG_CAP          32u

#define FX_BP_EXEC             0u
#define FX_BP_WRITE            1u
#define FX_BP_RW               3u
#define FX_BP_FLAG_ACTIVE      (1u << 0)
#define FX_BP_FLAG_ONESHOT     (1u << 1)

typedef struct fx_exec_protect_req {
    UINT64 target_cr3;
    UINT64 base_va;
    UINT64 size;
    UINT64 flags;
} fx_exec_protect_req;

typedef struct fx_exec_range {
    UINT32 active;
    UINT32 reserved;
    UINT64 target_cr3;
    UINT64 base_va;
    UINT64 end_va;
} fx_exec_range;

typedef struct fx_pf_event {
    UINT64 cr3;
    UINT64 rip;
    UINT64 fault_va;
    UINT64 rsp;
    UINT64 info1;
    UINT32 core_id;
    UINT32 seq;
} fx_pf_event;

typedef struct fx_cpuid_rule {
    UINT32 active;
    UINT32 match_subleaf;
    UINT32 leaf;
    UINT32 subleaf;
    UINT32 and_mask[4];
    UINT32 or_val[4];
} fx_cpuid_rule;

typedef struct fx_msr_rule {
    UINT32 active;
    UINT32 msr;
    UINT64 spoof_val;
    UINT32 flags;
    UINT32 reserved;
} fx_msr_rule;

typedef struct fx_npt_shadow {
    UINT32 active;
    UINT32 reserved;
    UINT64 target_gpa;
    UINT64 shadow_hpa;
    UINT64 orig_flags;
} fx_npt_shadow;

typedef struct fx_port_rule {
    UINT32 active;
    UINT16 port;
    UINT16 flags;
    UINT32 spoof_val;
    UINT32 reserved;
} fx_port_rule;

typedef struct fx_pa_range {
    UINT64 base;
    UINT64 size;
} fx_pa_range;

typedef struct fx_virt_rw_req {
    UINT64 target_cr3;
    UINT64 target_gva;
    UINT64 local_gva;
    UINT64 size;
    UINT64 flags;
} fx_virt_rw_req;

typedef struct fx_virt_scan_req {
    UINT64 target_cr3;
    UINT64 start_gva;
    UINT64 scan_len;
    UINT64 out_matches_gva;
    UINT32 pattern_len;
    UINT32 max_matches;
    UINT32 flags;
    UINT32 reserved;
    UINT8  pattern[64];
    UINT8  mask[64];
} fx_virt_scan_req;

typedef struct fx_bp_req {
    UINT32 slot;
    UINT32 type;
    UINT32 size;
    UINT32 flags;
    UINT64 addr;
    UINT64 target_cr3;
    UINT64 redirect_rip;
} fx_bp_req;

typedef struct fx_bp_event {
    UINT64 rip;
    UINT64 cr3;
    UINT64 rax;
    UINT64 rcx;
    UINT64 rdx;
    UINT64 rbx;
    UINT64 rsp;
    UINT64 rbp;
    UINT64 rsi;
    UINT64 rdi;
    UINT64 r8;
    UINT64 r9;
    UINT64 tsc;
    UINT32 slot;
    UINT32 core_id;
    UINT32 hit_seq;
    UINT32 reserved;
} fx_bp_event;

typedef struct fx_cr3_entry {
    UINT64 cr3;
    UINT64 last_rip;
    UINT64 seen_count;
    UINT32 last_core;
    UINT32 reserved;
} fx_cr3_entry;

typedef struct fx_hv_shared {
    volatile long lock;
    BOOLEAN brand_spoof_active;
    BOOLEAN stealth_tsc_active;
    BOOLEAN hw_auth_unlocked;
    BOOLEAN cr3_watch_active;
    UINT32 stealth_flags;
    UINT32 hv_ram_hidden;
    UINT64 auth_key;
    UINT64 tsc_exit_overhead;
    UINT64 decoy_zero_pa;
    UINT64 hv_hidden_pages;
    char   real_brand[48];
    char   spoof_brand[48];
    UINT64 npt_pml4_pa;
    UINT64 host_pml4_pa;
    UINT64 msrpm_pa;
    UINT64 iopm_pa;
    UINT64 smbios3_pa;
    UINT64 smbios2_pa;
    UINT64 acpi20_pa;
    UINT64 acpi10_pa;
    UINT64 host_gdt_pa;
    UINT64 host_idt_pa;
    UINT64 reloc_delta;
    volatile __int64 tlb_generation;
    volatile __int64 state_generation;
    UINT64 spare_pages[FX_SPARE_PAGES];
    UINT64 spare_bitmap[(FX_SPARE_PAGES + 63u) / 64u];
    volatile UINT32 spare_used;
    volatile long total_cores;
    volatile long vmrun_cores;
    volatile long msr_spoof_cores;
    volatile UINT32 active_cpuid_rules;
    volatile UINT32 active_msr_rules;
    volatile UINT32 active_npt_shadows;
    volatile UINT32 active_port_rules;
    volatile UINT32 active_bp_mask;
    volatile UINT32 cr3_log_count;
    volatile __int64 total_exits;
    volatile __int64 total_spoofs;
    volatile __int64 total_vmmcalls;
    volatile __int64 total_bp_hits;
    volatile __int64 dropped_bp_hits;
    UINT32 bp_log_head;
    UINT32 bp_log_tail;
    UINT32 hv_range_count;
    UINT32 reserved_r;
    fx_pa_range   hv_ranges[FX_MAX_HV_RANGES];
    fx_cpuid_rule cpuid_rules[FX_MAX_CPUID_RULES];
    fx_msr_rule   msr_rules[FX_MAX_MSR_RULES];
    fx_npt_shadow npt_shadows[FX_MAX_NPT_SHADOWS];
    fx_port_rule  port_rules[FX_MAX_PORT_RULES];
    fx_bp_req     hv_bps[FX_MAX_BP_SLOTS];
    fx_bp_event   bp_log[FX_BP_LOG_CAP];
    fx_cr3_entry  cr3_log[FX_CR3_LOG_CAP];
    UINT64        apic_base_pa;
    UINT64        bsp_npt_pml4_pa;
    UINT64        bsp_apic_pte_va;
    UINT64        ap_wait_stub_pa;
    UINT64        bridge_pml4_pa;
    UINT64        ap_enter_pa;
    volatile UINT64 live_core_mask;
    volatile UINT64 ap_init_pending_mask;
    volatile UINT64 ap_init_req_mask;
    volatile UINT64 ap_booted_mask;
    volatile UINT32 ap_sipi_watch_active;
    volatile UINT32 active_exec_ranges;
    void         *core_ptrs[FX_MAX_CORES];
    volatile UINT32 ap_sipi_vector[FX_MAX_CORES];
    fx_exec_range exec_ranges[FX_MAX_EXEC_RANGES];
    UINT32        pf_log_head;
    UINT32        pf_log_tail;
    volatile long pf_total_events;
    UINT32        pf_reserved;
    fx_pf_event   pf_log[FX_PF_LOG_CAP];
} fx_hv_shared;

typedef struct fx_core_state {
    UINT64 guest_vmcb_pa;   // offset 0
    UINT64 host_vmcb_pa;    // offset 8
    UINT64 hsave_pa;        // offset 16
    UINT64 host_stack_top;  // offset 24
    FX_REGS regs;           // offset 32 (112 bytes)
    fx_hv_shared *shared;   // offset 144
    UINT32 core_id;
    UINT32 bp_was_active;
    UINT64 local_tlb_gen;
    UINT64 local_state_gen;
    UINT64 guest_dr[8];
    volatile UINT64 exit_count;
    volatile UINT64 spoof_count;
    UINT32 apic_id;
    UINT32 apic_step_active;
    UINT64 apic_step_saved_rflags;
    UINT64 apic_step_gpa;
    UINT32 armed_bp_mask;
    UINT32 reserved_bp_pad;
    UINT64 armed_bp_addr[FX_MAX_BP_SLOTS];
} fx_core_state;

void svm_enter(UINT64 guest, UINT64 host, UINT64 hsave, FX_REGS *regs);
void cpu_capture_state(fx_cpu_desc *d);
void cpu_load_gdt(const void *gdtr_ptr);
void cpu_load_idt(const void *idtr_ptr);
void host_isr_no_err(void);
void host_isr_with_err(void);
UINT32 test_host_ud2_recovery(void);
UINT32 try_wrmsr_safe(UINT32 msr, UINT64 value);
UINT32 try_rdmsr_safe(UINT32 msr, UINT64 *out_value);
UINT32 try_read_phys64_safe(UINT64 hpa, UINT64 *out_value);
UINT32 try_write_phys64_safe(UINT64 hpa, UINT64 value);
UINT32 try_read_phys8_safe(UINT64 hpa, UINT8 *out_value);
UINT32 try_write_phys8_safe(UINT64 hpa, UINT8 value);
UINT64 svm_resident_loop(fx_core_state *core);
UINT64 fx_hypercall(UINT64 cmd, UINT64 arg1, UINT64 arg2, UINT64 arg3,
                    UINT64 *out_rbx, UINT64 *out_rcx, UINT64 *out_rdx);
UINT64 cpu_read_dr(UINT32 idx);
void   cpu_write_dr(UINT32 idx, UINT64 val);
void   cpu_pause(void);
void   consume_pending_nmi(void);

void out(const CHAR16 *s);
void out_ascii(const char *s);
void hex(UINT64 n);
void dec(UINT64 n);

BOOLEAN svm_probe(void);
BOOLEAN svm_test(EFI_BOOT_SERVICES *bs);
BOOLEAN svm_is_resident(void);
BOOLEAN svm_go_resident(EFI_HANDLE image, EFI_SYSTEM_TABLE *st, BOOLEAN enable_boot_brand_spoof);
const char *svm_get_brand_preset(void);
const char *svm_cycle_brand_preset(void);
void svm_read_cpu_brand(char out_brand[49]);

_Static_assert(offsetof(EFI_SYSTEM_TABLE, ConOut) == 64, "UEFI ConOut ABI");
_Static_assert(offsetof(EFI_SYSTEM_TABLE, BootServices) == 96, "UEFI BS ABI");
_Static_assert(offsetof(EFI_BOOT_SERVICES, AllocatePages) == 40, "UEFI allocate ABI");
_Static_assert(offsetof(EFI_BOOT_SERVICES, WaitForEvent) == 96, "UEFI wait ABI");
_Static_assert(offsetof(EFI_BOOT_SERVICES, Stall) == 248, "UEFI stall ABI");
_Static_assert(offsetof(EFI_SIMPLE_TEXT_OUTPUT_PROTOCOL, ClearScreen) == 48, "UEFI clear ABI");
_Static_assert(sizeof(FX_REGS) == 112, "ASM register ABI");
_Static_assert(offsetof(fx_core_state, guest_vmcb_pa) == 0, "core guest_vmcb_pa offset");
_Static_assert(offsetof(fx_core_state, host_vmcb_pa) == 8, "core host_vmcb_pa offset");
_Static_assert(offsetof(fx_core_state, host_stack_top) == 24, "core host_stack_top offset");
_Static_assert(offsetof(fx_core_state, regs) == 32, "core regs offset");
_Static_assert(sizeof(fx_core_state) <= 4096, "fx_core_state fits in 1 page");
