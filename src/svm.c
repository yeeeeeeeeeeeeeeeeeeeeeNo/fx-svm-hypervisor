#include "boot.h"
#include "vmcb.h"

#define EFER       0xC0000080u
#define HSAVE      0xC0010117u
#define VM_CR      0xC0010114u
#define IA32_PAT   0x00000277u
#define MSR_BRAND0 0xC0010030u
#define SVME       0x1000ull
#define PAGE       4096ull
#define PAGES      14
#define MAX_PHYS   (1ull << 48)

#define INTERCEPT_CPUID   (1u << 18)
#define INTERCEPT_IOIO    (1u << 27)
#define INTERCEPT_MSR     (1u << 28)
#define INTERCEPT_VMRUN   (1u << 0)
#define INTERCEPT_VMMCALL (1u << 1)

#define VMEXIT_CPUID      0x072ull
#define VMEXIT_IOIO       0x07Bull
#define VMEXIT_MSR        0x07Cull
#define VMEXIT_VMMCALL    0x081ull
#define VMEXIT_NPF        0x400ull

#define PTE_P   (1ull << 0)
#define PTE_RW  (1ull << 1)
#define PTE_US  (1ull << 2)
#define PTE_A   (1ull << 5)
#define PTE_D   (1ull << 6)
#define PTE_PS  (1ull << 7)

#define NPT_TABLE_FLAGS  (PTE_P | PTE_RW | PTE_US | PTE_A)
#define NPT_LEAF_FLAGS   (PTE_P | PTE_RW | PTE_US | PTE_A | PTE_D)
#define HOST_TABLE_FLAGS (PTE_P | PTE_RW | PTE_A)
#define HOST_LEAF_FLAGS  (PTE_P | PTE_RW | PTE_A | PTE_D)
#define ADDR_MASK        0x000FFFFFFFFFF000ull

#define ASSERT_OFFSET(member, off) _Static_assert(offsetof(vmcb, member) == off, #member)
ASSERT_OFFSET(control.intercept_vec3, 0x00c);
ASSERT_OFFSET(control.guest_asid, 0x058);
ASSERT_OFFSET(control.exit_code, 0x070);
ASSERT_OFFSET(control.np_enable, 0x090);
ASSERT_OFFSET(control.n_cr3, 0x0b0);
ASSERT_OFFSET(save.cs, 0x410);
ASSERT_OFFSET(save.efer, 0x4d0);
ASSERT_OFFSET(save.cr0, 0x558);
ASSERT_OFFSET(save.rip, 0x578);
ASSERT_OFFSET(save.rax, 0x5f8);
ASSERT_OFFSET(save.g_pat, 0x668);

static const char *const g_presets[] = {
    "AMD Ryzen Threadripper PRO 9995WX 128-Core",
    "AMD EPYC 9965 Turin 192-Core Quantum Monster",
    "FX.RIP Quantum Ryzen 9 9990X3D 64-Core @ 8.5GHz",
    "AMD Instinct MI400X Ultra 256-Core Neural APU",
    "Sony PlayStation 5 Pro Oberon-Plus DevKit APU"
};
#define PRESET_COUNT (sizeof(g_presets) / sizeof(g_presets[0]))
static UINT32 g_preset_idx = 0;

const char *svm_get_brand_preset(void) {
    return g_presets[g_preset_idx];
}

const char *svm_cycle_brand_preset(void) {
    g_preset_idx = (g_preset_idx + 1u) % (UINT32)PRESET_COUNT;
    return g_presets[g_preset_idx];
}

static void copy_brand_str(char dst[48], const char *src) {
    UINT32 i = 0;
    memset(dst, 0, 48);
    if (!src) return;
    while (i < 47u && src[i]) {
        dst[i] = src[i];
        i++;
    }
}

void svm_read_cpu_brand(char out_brand[49]) {
    int r[4];
    UINT32 i;
    memset(out_brand, 0, 49);
    for (i = 0; i < 3u; ++i) {
        __cpuid(r, (int)(0x80000002u + i));
        memcpy(&out_brand[i * 16u + 0u],  &r[0], 4);
        memcpy(&out_brand[i * 16u + 4u],  &r[1], 4);
        memcpy(&out_brand[i * 16u + 8u],  &r[2], 4);
        memcpy(&out_brand[i * 16u + 12u], &r[3], 4);
    }
}

BOOLEAN svm_is_resident(void) {
    int r[4];
    __cpuid(r, 0x400000f0);
    return ((UINT32)r[0] == FX_HV_MAGIC) ? TRUE : FALSE;
}

static const UINT8 guest[] = {
    0xb8,0xf0,0x00,0x00,0x40,
    0x0f,0xa2,
    0xa3,0x00,0x20,0x00,0x00,
    0xb8,0x31,0x50,0x58,0x46,
    0x0f,0x01,0xd9,
    0xa1,0x00,0x30,0x00,0x00,
    0xf4
};

BOOLEAN svm_probe(void) {
    int r[4]; UINT32 max_ext; UINT64 value;
    if (svm_is_resident()) {
        out(L"[CAPS PASS] FX.RIP Hypervisor is already resident in Ring -1.\r\n");
        return TRUE;
    }
    __cpuid(r, 0);
    if (!((r[1] == 0x68747541 && r[3] == 0x69746e65 && r[2] == 0x444d4163) ||
          (r[1] == 0x6f677948 && r[3] == 0x6e65476e && r[2] == 0x656e6975))) {
        out(L"[BLOCKED] Requires AMD-compatible SVM CPU.\r\n"); return FALSE;
    }
    __cpuid(r, (int)0x80000000); max_ext = (UINT32)r[0];
    if (max_ext < 0x8000000a) { out(L"[BLOCKED] SVM capability leaf absent.\r\n"); return FALSE; }
    __cpuid(r, (int)0x80000001);
    if (!(r[2] & 4)) { out(L"[BLOCKED] SVM unavailable.\r\n"); return FALSE; }
    __cpuid(r, (int)0x8000000a);
    if (!(r[3] & 1) || (UINT32)r[1] < 2) {
        out(L"[BLOCKED] Nested paging / guest ASID unavailable.\r\n"); return FALSE;
    }
    value = __readmsr(VM_CR);
    if (value & 16) { out(L"[BLOCKED] Firmware disabled SVM. No override attempted.\r\n"); return FALSE; }
    if (__readmsr(EFER) & SVME) {
        out(L"[BLOCKED] EFER.SVME already set; existing SVM owner not disturbed.\r\n"); return FALSE;
    }
    out(L"[CAPS PASS] SVM + nested paging available; firmware permits SVM.\r\n");
    return TRUE;
}

static void segment(vmcb_seg *s, UINT16 selector, UINT16 attr) {
    s->selector = selector; s->attrib = attr; s->limit = 0xffffffffu; s->base = 0;
}

static void report(vmcb *v) {
    out(L"  exit="); hex(v->control.exit_code);
    out(L" RIP="); hex(v->save.rip);
    out(L"\r\n  info1="); hex(v->control.exit_info1);
    out(L" info2="); hex(v->control.exit_info2); out(L"\r\n");
}

BOOLEAN svm_test(EFI_BOOT_SERVICES *bs) {
    UINT64 base = 0, old_efer, old_hsave;
    UINT64 *pml4, *pdpt, *pd, *pt;
    vmcb *v; FX_REGS regs; BOOLEAN pass = FALSE;
    UINT32 phase; EFI_STATUS status;
    if (svm_is_resident()) {
        out(L"[SKIP] Isolated 3-phase test requires Ring 0 standby (run T before R).\r\n");
        return FALSE;
    }
    if (!svm_probe()) return FALSE;
    status = bs->AllocatePages(AllocateAnyPages, EfiLoaderData, PAGES, &base);
    if (EFI_ERROR(status)) { out(L"[FAIL] AllocatePages: "); hex(status); out(L"\r\n"); return FALSE; }
    memset((void *)base, 0, PAGES * PAGE);
    memset(&regs, 0, sizeof(regs));
    v = (vmcb *)base;
    pml4 = (UINT64 *)(base + 5*PAGE); pdpt = (UINT64 *)(base + 6*PAGE);
    pd = (UINT64 *)(base + 7*PAGE); pt = (UINT64 *)(base + 8*PAGE);
    pml4[0] = (UINT64)pdpt | 0x27; pdpt[0] = (UINT64)pd | 0x27;
    pd[0] = (UINT64)pt | 0x27;
    pt[1] = (base + 3*PAGE) | 0x25;
    pt[2] = (base + 4*PAGE) | 0x67;
    memcpy((void *)(base + 3*PAGE), guest, sizeof(guest));
    memset((void *)(base + 9*PAGE), 0xff, 5*PAGE);
    v->control.iopm_base_pa = base + 9*PAGE;
    v->control.msrpm_base_pa = base + 12*PAGE;
    v->control.intercept_cr_read = 0xffff;
    v->control.intercept_cr_write = 0xffff;
    v->control.intercept_dr_read = 0xffff;
    v->control.intercept_dr_write = 0xffff;
    v->control.intercept_exceptions = 0xffffffffu;
    v->control.intercept_vec3 = (1u<<0)|(1u<<1)|(1u<<3)|(1u<<18)|
        (1u<<24)|(1u<<27)|(1u<<28)|(1u<<31);
    v->control.intercept_vec4 = 0x7f;
    v->control.guest_asid = 1;
    v->control.np_enable = 1; v->control.n_cr3 = (UINT64)pml4;
    segment(&v->save.cs, 8, 0xc9b);
    segment(&v->save.ss, 16, 0xc93);
    segment(&v->save.ds, 16, 0xc93);
    segment(&v->save.es, 16, 0xc93);
    v->save.cr0 = 0x11;
    v->save.efer = SVME;
    v->save.dr6 = 0xffff0ff0; v->save.dr7 = 0x400;
    v->save.rflags = 2; v->save.rip = 0x1000; v->save.rsp = 0x2ff0;
    v->save.g_pat = 0x0007040600070406ull;
    old_efer = __readmsr(EFER); old_hsave = __readmsr(HSAVE);
    for (phase = 0; phase < 3; ++phase) {
        out(L"[ENTER] phase "); hex(phase + 1); out(L"\r\n");
        v->control.tlb_control = 1;
        v->control.clean_bits = 0;
        svm_enter(base, base + PAGE, base + 2*PAGE, &regs);
        report(v);
        if (__readmsr(EFER) != old_efer || __readmsr(HSAVE) != old_hsave) {
            out(L"[FAIL] Host SVM state mismatch.\r\n"); break;
        }
        if (phase == 0) {
            if (v->control.exit_code != 0x72 || v->save.rip != 0x1005 ||
                v->save.rax != 0x400000f0) break;
            v->save.rax = 0x46585250;
            v->save.rip += 2;
            out(L"[PASS 1/3] CPUID intercepted; reply injected.\r\n");
        } else if (phase == 1) {
            if (v->control.exit_code != 0x81 || v->save.rip != 0x1011 ||
                v->save.rax != 0x46585031 || *(volatile UINT32 *)(base + 4*PAGE) != 0x46585250) break;
            v->save.rip += 3;
            out(L"[PASS 2/3] VMMCALL and guest memory reply verified.\r\n");
        } else {
            pass = v->control.exit_code == 0x400 && v->save.rip == 0x1014 &&
                v->control.exit_info2 == 0x3000 && (v->control.exit_info1 & 3) == 0;
            if (pass) out(L"[PASS 3/3] NPT denied guest read at GPA 0x3000.\r\n");
        }
    }
    status = ((FX_FREE_PAGES)bs->FreePages)(base, PAGES);
    if (EFI_ERROR(status)) { out(L"[FAIL] FreePages: "); hex(status); out(L"\r\n"); pass = FALSE; }
    return pass;
}

// ============================================================================
//  Ring -1 Programmable Spoofing & Hardware Control Engine
// ============================================================================

static void hv_lock(fx_hv_shared *sh) {
    while (_InterlockedExchange(&sh->lock, 1) != 0) {
        // spin while GIF=0 on this core
    }
}

static void hv_unlock(fx_hv_shared *sh) {
    _InterlockedExchange(&sh->lock, 0);
}

static void register_hv_range(fx_hv_shared *sh, UINT64 base, UINT64 pages) {
    if (!sh || !base || !pages || sh->hv_range_count >= FX_MAX_HV_RANGES) return;
    sh->hv_ranges[sh->hv_range_count].base = base;
    sh->hv_ranges[sh->hv_range_count].size = pages * PAGE;
    sh->hv_range_count++;
}

static BOOLEAN is_hv_protected_pa(const fx_hv_shared *sh, UINT64 pa, UINT64 len) {
    UINT32 i;
    if (!len) len = 1;
    if (pa > MAX_PHYS - len) return TRUE;
    for (i = 0; i < sh->hv_range_count; ++i) {
        UINT64 r_base = sh->hv_ranges[i].base;
        UINT64 r_end  = r_base + sh->hv_ranges[i].size;
        if (pa + len > r_base && pa < r_end) return TRUE;
    }
    return FALSE;
}

static UINT64 rt_alloc_pages(EFI_BOOT_SERVICES *bs, fx_hv_shared *sh, UINTN mem_type, UINTN count) {
    UINT64 pa = 0;
    if (EFI_ERROR(bs->AllocatePages(AllocateAnyPages, mem_type, count, &pa)))
        return 0;
    memset((void *)pa, 0, count * PAGE);
    if (sh) register_hv_range(sh, pa, count);
    return pa;
}

static BOOLEAN program_brand_msrs(const char brand[48]) {
    const UINT64 *q = (const UINT64 *)brand;
    UINT32 i;
    int r[4];
    for (i = 0; i < 6u; ++i) {
        if (!try_wrmsr_safe(MSR_BRAND0 + i, q[i]))
            return FALSE;
    }
    __cpuid(r, (int)0x80000002u);
    return ((UINT32)r[0] == *(const UINT32 *)&brand[0]) ? TRUE : FALSE;
}

static void msrpm_set_intercept(UINT8 *msrpm, UINT32 msr, BOOLEAN trap_r, BOOLEAN trap_w) {
    UINT32 base_off = 0, idx = 0, byte_off, shift;
    if (msr <= 0x1FFFu) {
        base_off = 0x0000u; idx = msr;
    } else if (msr >= 0xC0000000u && msr <= 0xC0001FFFu) {
        base_off = 0x0800u; idx = msr - 0xC0000000u;
    } else if (msr >= 0xC0010000u && msr <= 0xC0011FFFu) {
        base_off = 0x1000u; idx = msr - 0xC0010000u;
    } else {
        return;
    }
    byte_off = base_off + (idx >> 2);
    shift    = (idx & 3u) * 2u;
    if (trap_r) msrpm[byte_off] |= (UINT8)(1u << shift);
    else        msrpm[byte_off] &= (UINT8)~(1u << shift);
    if (trap_w) msrpm[byte_off] |= (UINT8)(1u << (shift + 1u));
    else        msrpm[byte_off] &= (UINT8)~(1u << (shift + 1u));
}

static void iopm_set_intercept(UINT8 *iopm, UINT16 port, BOOLEAN trap) {
    UINT32 byte_off = (UINT32)port >> 3;
    UINT8  bit_mask = (UINT8)(1u << (port & 7u));
    if (trap) iopm[byte_off] |= bit_mask;
    else      iopm[byte_off] &= (UINT8)~bit_mask;
}

static void iopm_refresh_all(fx_hv_shared *sh) {
    UINT8 *iopm = (UINT8 *)sh->iopm_pa;
    UINT32 i;
    if (!iopm) return;
    memset(iopm, 0, 3 * PAGE);
    for (i = 0; i < FX_MAX_PORT_RULES; ++i) {
        if (sh->port_rules[i].active) {
            iopm_set_intercept(iopm, sh->port_rules[i].port, TRUE);
        }
    }
}

static UINT64 build_identity_tables(EFI_BOOT_SERVICES *bs, fx_hv_shared *sh, BOOLEAN is_npt) {
    UINT64 t_flags = is_npt ? NPT_TABLE_FLAGS : HOST_TABLE_FLAGS;
    UINT64 l_flags = is_npt ? NPT_LEAF_FLAGS  : HOST_LEAF_FLAGS;
    UINT64 pml4_pa = rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 1);
    UINT64 pdpt_pa = rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 1);
    UINT64 pds_pa  = rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 64);
    int r[4];
    BOOLEAN has_1gb;
    UINT64 g, j;
    if (!pml4_pa || !pdpt_pa || !pds_pa) return 0;

    __cpuid(r, (int)0x80000001u);
    has_1gb = ((r[3] & (1 << 26)) != 0) ? TRUE : FALSE;

    ((UINT64 *)pml4_pa)[0] = pdpt_pa | t_flags;
    for (g = 0; g < 64ull; ++g) {
        UINT64 pd_pa = pds_pa + g * PAGE;
        UINT64 *pd = (UINT64 *)pd_pa;
        for (j = 0; j < 512ull; ++j) {
            UINT64 gpa = (g << 30) | (j << 21);
            pd[j] = gpa | l_flags | PTE_PS;
        }
        ((UINT64 *)pdpt_pa)[g] = pd_pa | t_flags;
    }
    if (has_1gb) {
        for (g = 64ull; g < 512ull; ++g) {
            ((UINT64 *)pdpt_pa)[g] = (g << 30) | l_flags | PTE_PS;
        }
    }
    return pml4_pa;
}

// Caller must hold hv_lock(sh)
static UINT64 *npt_get_or_split_4k_pte_locked(fx_hv_shared *sh, UINT64 gpa) {
    UINT64 *pml4 = (UINT64 *)sh->npt_pml4_pa;
    UINT64 pml4_i = (gpa >> 39) & 0x1FFull;
    UINT64 pdpt_i = (gpa >> 30) & 0x1FFull;
    UINT64 pd_i   = (gpa >> 21) & 0x1FFull;
    UINT64 pt_i   = (gpa >> 12) & 0x1FFull;
    UINT64 *pdpt, *pd, *pt;
    UINT64 e;

    if (gpa >= MAX_PHYS) return NULL;
    e = pml4[pml4_i];
    if (!(e & PTE_P)) return NULL;
    pdpt = (UINT64 *)(e & ADDR_MASK);

    e = pdpt[pdpt_i];
    if (!(e & PTE_P)) return NULL;
    if (e & PTE_PS) {
        UINT64 pd_pa, base_1g, j;
        if (sh->spare_used >= FX_SPARE_PAGES) return NULL;
        pd_pa = sh->spare_pages[sh->spare_used++];
        pd = (UINT64 *)pd_pa;
        base_1g = gpa & ~0x3FFFFFFFull;
        for (j = 0; j < 512ull; ++j) {
            pd[j] = (base_1g | (j << 21)) | NPT_LEAF_FLAGS | PTE_PS;
        }
        pdpt[pdpt_i] = pd_pa | NPT_TABLE_FLAGS;
        e = pdpt[pdpt_i];
    }
    pd = (UINT64 *)(e & ADDR_MASK);

    e = pd[pd_i];
    if (!(e & PTE_P)) return NULL;
    if (e & PTE_PS) {
        UINT64 pt_pa, base_2m, k;
        if (sh->spare_used >= FX_SPARE_PAGES) return NULL;
        pt_pa = sh->spare_pages[sh->spare_used++];
        pt = (UINT64 *)pt_pa;
        base_2m = gpa & ~0x1FFFFFull;
        for (k = 0; k < 512ull; ++k) {
            pt[k] = (base_2m | (k << 12)) | NPT_LEAF_FLAGS;
        }
        pd[pd_i] = pt_pa | NPT_TABLE_FLAGS;
        e = pd[pd_i];
    }
    pt = (UINT64 *)(e & ADDR_MASK);
    return &pt[pt_i];
}

static UINT64 npt_gpa_to_hpa(fx_hv_shared *sh, UINT64 gpa) {
    UINT64 *pml4, *pdpt, *pd, *pt;
    UINT64 e;
    if (gpa >= MAX_PHYS || !sh || !sh->npt_pml4_pa) return ~0ull;
    pml4 = (UINT64 *)sh->npt_pml4_pa;
    e = pml4[(gpa >> 39) & 0x1FFull];
    if (!(e & PTE_P)) return ~0ull;
    pdpt = (UINT64 *)(e & ADDR_MASK);
    e = pdpt[(gpa >> 30) & 0x1FFull];
    if (!(e & PTE_P)) return ~0ull;
    if (e & PTE_PS) return (e & 0x000FFFFFC0000000ull) | (gpa & 0x3FFFFFFFull);
    pd = (UINT64 *)(e & ADDR_MASK);
    e = pd[(gpa >> 21) & 0x1FFull];
    if (!(e & PTE_P)) return ~0ull;
    if (e & PTE_PS) return (e & 0x000FFFFFFFE00000ull) | (gpa & 0x1FFFFFull);
    pt = (UINT64 *)(e & ADDR_MASK);
    e = pt[(gpa >> 12) & 0x1FFull];
    if (!(e & PTE_P)) return ~0ull;
    return (e & ADDR_MASK) | (gpa & 0xFFFull);
}

static UINT64 translate_gva_to_gpa(fx_hv_shared *sh, UINT64 guest_cr3, UINT64 gva) {
    UINT64 gpa = guest_cr3 & ADDR_MASK;
    UINT64 hpa, e = 0;

    hpa = npt_gpa_to_hpa(sh, gpa);
    if (hpa == ~0ull || !try_read_phys64_safe(hpa + ((gva >> 39) & 0x1FFu) * 8ull, &e)) return ~0ull;
    if (!(e & PTE_P)) return ~0ull;

    gpa = e & ADDR_MASK;
    hpa = npt_gpa_to_hpa(sh, gpa);
    if (hpa == ~0ull || !try_read_phys64_safe(hpa + ((gva >> 30) & 0x1FFu) * 8ull, &e)) return ~0ull;
    if (!(e & PTE_P)) return ~0ull;
    if (e & PTE_PS) return (e & 0x000FFFFFC0000000ull) | (gva & 0x3FFFFFFFull);

    gpa = e & ADDR_MASK;
    hpa = npt_gpa_to_hpa(sh, gpa);
    if (hpa == ~0ull || !try_read_phys64_safe(hpa + ((gva >> 21) & 0x1FFu) * 8ull, &e)) return ~0ull;
    if (!(e & PTE_P)) return ~0ull;
    if (e & PTE_PS) return (e & 0x000FFFFFFFE00000ull) | (gva & 0x1FFFFFull);

    gpa = e & ADDR_MASK;
    hpa = npt_gpa_to_hpa(sh, gpa);
    if (hpa == ~0ull || !try_read_phys64_safe(hpa + ((gva >> 12) & 0x1FFu) * 8ull, &e)) return ~0ull;
    if (!(e & PTE_P)) return ~0ull;
    return (e & ADDR_MASK) | (gva & 0xFFFull);
}

static UINT64 guest_va_to_hpa_addr(fx_hv_shared *sh, UINT64 guest_cr3, UINT64 gva) {
    UINT64 gpa = translate_gva_to_gpa(sh, guest_cr3, gva);
    if (gpa == ~0ull) return ~0ull;
    return npt_gpa_to_hpa(sh, gpa);
}

static void inject_guest_pf(vmcb *v, UINT64 gpa, UINT64 info1) {
    UINT32 err = (UINT32)(info1 & 0x1Full);
    v->save.cr2 = gpa;
    v->control.eventinj = (1ull << 31) | (3ull << 8) | 14ull | (1ull << 11) | ((UINT64)err << 32);
}

static void handle_dynamic_npf(vmcb *v, fx_hv_shared *sh, UINT64 gpa) {
    UINT64 *npt_pml4, *host_pml4, *npt_pdpt, *host_pdpt, *npt_pd;
    UINT64 pml4_i = (gpa >> 39) & 0x1FFull;
    UINT64 pdpt_i = (gpa >> 30) & 0x1FFull;
    UINT64 pd_i   = (gpa >> 21) & 0x1FFull;

    // 1. Permission fault on an already-present page (e.g. guest writing to a read-only remapped page)
    //    or address beyond 48-bit physical range: preserve protection policy and inject #PF!
    if ((v->control.exit_info1 & PTE_P) || gpa >= MAX_PHYS) {
        inject_guest_pf(v, gpa, v->control.exit_info1);
        return;
    }

    hv_lock(sh);
    npt_pml4  = (UINT64 *)sh->npt_pml4_pa;
    host_pml4 = (UINT64 *)sh->host_pml4_pa;

    if (!(npt_pml4[pml4_i] & PTE_P)) {
        if (sh->spare_used + 2u > FX_SPARE_PAGES) {
            hv_unlock(sh);
            inject_guest_pf(v, gpa, v->control.exit_info1);
            return;
        }
        UINT64 np = sh->spare_pages[sh->spare_used++];
        UINT64 hp = sh->spare_pages[sh->spare_used++];
        npt_pml4[pml4_i]  = np | NPT_TABLE_FLAGS;
        host_pml4[pml4_i] = hp | HOST_TABLE_FLAGS;
    }
    npt_pdpt  = (UINT64 *)(npt_pml4[pml4_i] & ADDR_MASK);
    host_pdpt = (UINT64 *)(host_pml4[pml4_i] & ADDR_MASK);

    if (!(npt_pdpt[pdpt_i] & PTE_P)) {
        if (sh->spare_used + 2u > FX_SPARE_PAGES) {
            hv_unlock(sh);
            inject_guest_pf(v, gpa, v->control.exit_info1);
            return;
        }
        UINT64 npd = sh->spare_pages[sh->spare_used++];
        UINT64 hpd = sh->spare_pages[sh->spare_used++];
        UINT64 base_1g = gpa & ~0x3FFFFFFFull;
        UINT64 j;
        for (j = 0; j < 512ull; ++j) {
            ((UINT64 *)npd)[j] = (base_1g | (j << 21)) | NPT_LEAF_FLAGS  | PTE_PS;
            ((UINT64 *)hpd)[j] = (base_1g | (j << 21)) | HOST_LEAF_FLAGS | PTE_PS;
        }
        npt_pdpt[pdpt_i]  = npd | NPT_TABLE_FLAGS;
        host_pdpt[pdpt_i] = hpd | HOST_TABLE_FLAGS;
        _InterlockedIncrement64(&sh->tlb_generation);
        v->control.tlb_control = 1;
        hv_unlock(sh);
        return;
    }

    // If PDPT entry is already present (e.g. a 4 KiB leaf deliberately marked non-present via remap API),
    // do not undo the non-present protection; inject #PF into the guest.
    if (!(npt_pdpt[pdpt_i] & PTE_PS)) {
        npt_pd = (UINT64 *)(npt_pdpt[pdpt_i] & ADDR_MASK);
        if ((npt_pd[pd_i] & PTE_P) && !(npt_pd[pd_i] & PTE_PS)) {
            hv_unlock(sh);
            inject_guest_pf(v, gpa, v->control.exit_info1);
            return;
        }
    }
    v->control.tlb_control = 1;
    hv_unlock(sh);
}

static UINT32 smn_read32_locked(fx_hv_shared *sh, UINT32 smn_addr) {
    UINT32 val;
    hv_lock(sh);
    __outdword(0xCF8u, 0x800000B8u);
    __outdword(0xCFCu, smn_addr);
    __outdword(0xCF8u, 0x800000BCu);
    val = (UINT32)__indword(0xCFCu);
    hv_unlock(sh);
    return val;
}

static void smn_write32_locked(fx_hv_shared *sh, UINT32 smn_addr, UINT32 val) {
    hv_lock(sh);
    __outdword(0xCF8u, 0x800000B8u);
    __outdword(0xCFCu, smn_addr);
    __outdword(0xCF8u, 0x800000BCu);
    __outdword(0xCFCu, val);
    hv_unlock(sh);
}

typedef struct {
    EFI_GUID VendorGuid;
    VOID    *VendorTable;
} EFI_CONFIGURATION_TABLE_ENTRY;

static BOOLEAN guid_eq(const EFI_GUID *a, const EFI_GUID *b) {
    return (a->Data1 == b->Data1 && a->Data2 == b->Data2 && a->Data3 == b->Data3 &&
            *(const UINT64 *)a->Data4 == *(const UINT64 *)b->Data4) ? TRUE : FALSE;
}

static void discover_firmware_tables(EFI_SYSTEM_TABLE *st, fx_hv_shared *sh) {
    static const EFI_GUID smbios3_guid = { 0xF2FD1544, 0x9794, 0x4A2C, { 0x99,0x2E,0xE5,0xBB,0xCF,0x20,0xE3,0x94 } };
    static const EFI_GUID smbios2_guid = { 0xEB9D2D31, 0x2D88, 0x11D3, { 0x9A,0x16,0x00,0x90,0x27,0x3F,0xC1,0x4D } };
    static const EFI_GUID acpi20_guid  = { 0x8868E871, 0xE4F1, 0x11D3, { 0xBC,0x22,0x00,0x80,0xC7,0x3C,0x88,0x81 } };
    static const EFI_GUID acpi10_guid  = { 0xEB9D2D30, 0x2D88, 0x11D3, { 0x9A,0x16,0x00,0x90,0x27,0x3F,0xC1,0x4D } };
    const EFI_CONFIGURATION_TABLE_ENTRY *ct;
    UINTN i;
    if (!st || !st->ConfigurationTable) return;
    ct = (const EFI_CONFIGURATION_TABLE_ENTRY *)st->ConfigurationTable;
    for (i = 0; i < st->NumberOfTableEntries; ++i) {
        if (guid_eq(&ct[i].VendorGuid, &smbios3_guid)) sh->smbios3_pa = (UINT64)ct[i].VendorTable;
        else if (guid_eq(&ct[i].VendorGuid, &smbios2_guid)) sh->smbios2_pa = (UINT64)ct[i].VendorTable;
        else if (guid_eq(&ct[i].VendorGuid, &acpi20_guid))  sh->acpi20_pa  = (UINT64)ct[i].VendorTable;
        else if (guid_eq(&ct[i].VendorGuid, &acpi10_guid))  sh->acpi10_pa  = (UINT64)ct[i].VendorTable;
    }
}

static UINT32 port_in_effective(fx_hv_shared *sh, UINT16 port, UINT32 width) {
    UINT32 i;
    for (i = 0; i < FX_MAX_PORT_RULES; ++i) {
        if (sh->port_rules[i].active && sh->port_rules[i].port == port && (sh->port_rules[i].flags & 1u)) {
            _InterlockedIncrement64(&sh->total_spoofs);
            return sh->port_rules[i].spoof_val;
        }
    }
    if (width == 1u) return __inbyte(port);
    if (width == 2u) return __inword(port);
    return __indword(port);
}

static void port_out_effective(fx_hv_shared *sh, UINT16 port, UINT32 width, UINT32 val) {
    UINT32 i;
    for (i = 0; i < FX_MAX_PORT_RULES; ++i) {
        if (sh->port_rules[i].active && sh->port_rules[i].port == port) {
            _InterlockedIncrement64(&sh->total_spoofs);
            if (sh->port_rules[i].flags & 4u) sh->port_rules[i].spoof_val = val;
            if (sh->port_rules[i].flags & 2u) return; // swallow write
            break;
        }
    }
    if (width == 1u)      __outbyte(port, (UINT8)val);
    else if (width == 2u) __outword(port, (UINT16)val);
    else                  __outdword(port, val);
}

void svm_handle_exit(fx_core_state *core) {
    UINT64 t0 = __rdtsc();
    vmcb *v = (vmcb *)core->guest_vmcb_pa;
    fx_hv_shared *sh = core->shared;
    UINT64 code = v->control.exit_code;
    UINT64 cur_gen = (UINT64)sh->tlb_generation;

    core->exit_count++;
    _InterlockedIncrement64(&sh->total_exits);
    if (core->local_tlb_gen != cur_gen) {
        v->control.tlb_control = 1;
        core->local_tlb_gen = cur_gen;
    } else {
        v->control.tlb_control = 0;
    }

    if (code == VMEXIT_CPUID) {
        UINT32 leaf    = (UINT32)v->save.rax;
        UINT32 subleaf = (UINT32)core->regs.rcx;
        int r[4];
        BOOLEAN matched = FALSE;

        if (leaf == 0x400000F0u) {
            v->save.rax    = FX_HV_MAGIC;
            core->regs.rbx = (UINT32)sh->total_exits;
            core->regs.rcx = (UINT32)sh->total_spoofs;
            core->regs.rdx = (((UINT32)sh->vmrun_cores & 0xFFFFu) << 16) | ((UINT32)sh->total_cores & 0xFFFFu);
            v->save.rip = v->control.nrip ? v->control.nrip : (v->save.rip + 2ull);
            if (sh->stealth_tsc_active) v->control.tsc_offset -= (__rdtsc() - t0);
            return;
        }

        __cpuidex(r, (int)leaf, (int)subleaf);
        if (leaf == 0x80000001u) {
            r[2] &= ~(1 << 2);
        }

        if (sh->brand_spoof_active && leaf >= 0x80000002u && leaf <= 0x80000004u) {
            const UINT32 *chunk = (const UINT32 *)&sh->spoof_brand[(leaf - 0x80000002u) * 16u];
            r[0] = (int)chunk[0];
            r[1] = (int)chunk[1];
            r[2] = (int)chunk[2];
            r[3] = (int)chunk[3];
            matched = TRUE;
        }

        if (sh->active_cpuid_rules > 0u) {
            UINT32 i;
            for (i = 0; i < FX_MAX_CPUID_RULES; ++i) {
                const fx_cpuid_rule *rule = &sh->cpuid_rules[i];
                if (!rule->active || rule->leaf != leaf) continue;
                if (rule->match_subleaf && rule->subleaf != subleaf) continue;
                r[0] = (int)(((UINT32)r[0] & rule->and_mask[0]) | rule->or_val[0]);
                r[1] = (int)(((UINT32)r[1] & rule->and_mask[1]) | rule->or_val[1]);
                r[2] = (int)(((UINT32)r[2] & rule->and_mask[2]) | rule->or_val[2]);
                r[3] = (int)(((UINT32)r[3] & rule->and_mask[3]) | rule->or_val[3]);
                matched = TRUE;
            }
        }

        if (matched) {
            core->spoof_count++;
            _InterlockedIncrement64(&sh->total_spoofs);
        }

        v->save.rax    = (UINT32)r[0];
        core->regs.rbx = (UINT32)r[1];
        core->regs.rcx = (UINT32)r[2];
        core->regs.rdx = (UINT32)r[3];
        v->save.rip = v->control.nrip ? v->control.nrip : (v->save.rip + 2ull);
        if (sh->stealth_tsc_active) v->control.tsc_offset -= (__rdtsc() - t0);
        return;
    }

    if (code == VMEXIT_IOIO) {
        UINT64 info1   = v->control.exit_info1;
        BOOLEAN is_in  = ((info1 & 1ull) != 0) ? TRUE : FALSE;
        BOOLEAN is_str = ((info1 & 4ull) != 0) ? TRUE : FALSE;
        BOOLEAN is_rep = ((info1 & 8ull) != 0) ? TRUE : FALSE;
        UINT16 port    = (UINT16)(info1 >> 16);
        UINT32 width   = (info1 & (1ull << 4)) ? 1u : ((info1 & (1ull << 5)) ? 2u : 4u);

        if (is_str) {
            // Emulate INS/OUTS string I/O while keeping the IOPM port rule armed
            INT64 step = (v->save.rflags & (1ull << 10)) ? -(INT64)width : (INT64)width;
            if (is_rep && core->regs.rcx == 0) {
                v->save.rip = v->control.exit_info2 ? v->control.exit_info2 : (v->save.rip + 2ull);
                return;
            }
            if (is_in) {
                UINT32 val = port_in_effective(sh, port, width);
                UINT32 b;
                for (b = 0; b < width; ++b) {
                    UINT64 hpa = guest_va_to_hpa_addr(sh, v->save.cr3, core->regs.rdi + b);
                    if (hpa == ~0ull || is_hv_protected_pa(sh, hpa, 1) ||
                        !try_write_phys8_safe(hpa, (UINT8)((val >> (b * 8u)) & 0xFFu))) {
                        inject_guest_pf(v, core->regs.rdi + b, 2ull);
                        return;
                    }
                }
                core->regs.rdi = (UINT64)((INT64)core->regs.rdi + step);
            } else {
                UINT32 val = 0, b;
                for (b = 0; b < width; ++b) {
                    UINT8 byte_val = 0;
                    UINT64 hpa = guest_va_to_hpa_addr(sh, v->save.cr3, core->regs.rsi + b);
                    if (hpa == ~0ull || is_hv_protected_pa(sh, hpa, 1) ||
                        !try_read_phys8_safe(hpa, &byte_val)) {
                        inject_guest_pf(v, core->regs.rsi + b, 0ull);
                        return;
                    }
                    val |= ((UINT32)byte_val << (b * 8u));
                }
                port_out_effective(sh, port, width, val);
                core->regs.rsi = (UINT64)((INT64)core->regs.rsi + step);
            }
            if (is_rep) {
                core->regs.rcx--;
                if (core->regs.rcx > 0) return; // re-enter same RIP for next REP iteration
            }
            v->save.rip = v->control.exit_info2 ? v->control.exit_info2 : (v->save.rip + 1ull);
            if (sh->stealth_tsc_active) v->control.tsc_offset -= (__rdtsc() - t0);
            return;
        }

        if (is_in) {
            UINT32 val = port_in_effective(sh, port, width);
            if (width == 1u)      v->save.rax = (v->save.rax & ~0xFFull)   | (val & 0xFFu);
            else if (width == 2u) v->save.rax = (v->save.rax & ~0xFFFFull) | (val & 0xFFFFu);
            else                  v->save.rax = val;
        } else {
            port_out_effective(sh, port, width, (UINT32)v->save.rax);
        }
        v->save.rip = v->control.exit_info2 ? v->control.exit_info2 : (v->save.rip + 1ull);
        if (sh->stealth_tsc_active) v->control.tsc_offset -= (__rdtsc() - t0);
        return;
    }

    if (code == VMEXIT_MSR) {
        UINT32 msr = (UINT32)core->regs.rcx;
        BOOLEAN is_write = ((v->control.exit_info1 & 1ull) != 0) ? TRUE : FALSE;
        UINT64 val = ((UINT64)(UINT32)core->regs.rdx << 32) | (UINT32)v->save.rax;

        if (sh->active_msr_rules > 0u) {
            UINT32 i;
            for (i = 0; i < FX_MAX_MSR_RULES; ++i) {
                fx_msr_rule *mr = &sh->msr_rules[i];
                if (!mr->active || mr->msr != msr) continue;
                _InterlockedIncrement64(&sh->total_spoofs);
                if (is_write) {
                    if (mr->flags & 4u) mr->spoof_val = val;
                } else {
                    v->save.rax    = (UINT32)mr->spoof_val;
                    core->regs.rdx = (UINT32)(mr->spoof_val >> 32);
                }
                v->save.rip = v->control.nrip ? v->control.nrip : (v->save.rip + 2ull);
                if (sh->stealth_tsc_active) v->control.tsc_offset -= (__rdtsc() - t0);
                return;
            }
        }

        if (msr == EFER) {
            if (is_write) {
                v->save.efer = val | SVME;
            } else {
                UINT64 guest_efer = v->save.efer & ~SVME;
                v->save.rax    = (UINT32)guest_efer;
                core->regs.rdx = (UINT32)(guest_efer >> 32);
            }
        } else if (msr == VM_CR) {
            if (!is_write) {
                UINT64 cr = 0x18ull;
                try_rdmsr_safe(VM_CR, &cr);
                cr |= 0x18ull;
                v->save.rax    = (UINT32)cr;
                core->regs.rdx = (UINT32)(cr >> 32);
            }
        } else if (msr == HSAVE) {
            if (!is_write) {
                v->save.rax    = 0;
                core->regs.rdx = 0;
            }
        } else if (sh->brand_spoof_active && msr >= MSR_BRAND0 && msr <= (MSR_BRAND0 + 5u)) {
            if (!is_write) {
                const UINT32 *pair = (const UINT32 *)&sh->spoof_brand[(msr - MSR_BRAND0) * 8u];
                v->save.rax    = pair[0];
                core->regs.rdx = pair[1];
            }
        } else {
            if (is_write) {
                if (!try_wrmsr_safe(msr, val)) {
                    v->control.eventinj = (1ull << 31) | (3ull << 8) | 13ull | (1ull << 11);
                    return;
                }
            } else {
                UINT64 r = 0;
                if (!try_rdmsr_safe(msr, &r)) {
                    v->control.eventinj = (1ull << 31) | (3ull << 8) | 13ull | (1ull << 11);
                    return;
                }
                v->save.rax    = (UINT32)r;
                core->regs.rdx = (UINT32)(r >> 32);
            }
        }
        v->save.rip = v->control.nrip ? v->control.nrip : (v->save.rip + 2ull);
        if (sh->stealth_tsc_active) v->control.tsc_offset -= (__rdtsc() - t0);
        return;
    }

    if (code == VMEXIT_VMMCALL) {
        _InterlockedIncrement64(&sh->total_vmmcalls);
        if ((UINT32)v->save.rax == FX_HV_MAGIC) {
            UINT32 cmd  = (UINT32)core->regs.rcx;
            UINT64 arg1 = core->regs.rdx;
            UINT64 arg2 = core->regs.r8;
            UINT64 arg3 = core->regs.r9;

            // Authorization gate for privileged state-mutating commands
            if (cmd != FX_CMD_PING && cmd != FX_CMD_STATS && cmd != FX_CMD_GET_BRAND &&
                cmd != FX_CMD_AUTH_UNLOCK && !sh->hw_auth_unlocked) {
                v->save.rax = 0ull;
                v->save.rip = v->control.nrip ? v->control.nrip : (v->save.rip + 3ull);
                return;
            }

            switch (cmd) {
                case FX_CMD_PING:
                    v->save.rax    = FX_HV_SIG;
                    core->regs.rbx = (UINT64)sh->total_exits;
                    core->regs.rcx = (UINT64)sh->total_spoofs;
                    core->regs.rdx = ((UINT64)(UINT32)sh->msr_spoof_cores << 32) |
                                     ((UINT64)(UINT32)sh->vmrun_cores << 16) |
                                     (UINT32)sh->total_cores;
                    break;

                case FX_CMD_STATS:
                    v->save.rax    = (UINT64)sh->total_exits;
                    core->regs.rbx = sh->active_cpuid_rules;
                    core->regs.rcx = sh->active_msr_rules;
                    core->regs.rdx = sh->active_npt_shadows;
                    break;

                case FX_CMD_AUTH_UNLOCK:
                    hv_lock(sh);
                    if (arg1 == sh->auth_key) {
                        sh->hw_auth_unlocked = TRUE;
                        v->save.rax = FX_HV_SIG;
                    } else {
                        v->save.rax = 0ull;
                    }
                    hv_unlock(sh);
                    break;

                case FX_CMD_AUTH_LOCK:
                    hv_lock(sh);
                    sh->hw_auth_unlocked = FALSE;
                    if (arg1 != 0ull) sh->auth_key = arg1;
                    v->save.rax = FX_HV_SIG;
                    hv_unlock(sh);
                    break;

                case FX_CMD_SET_BRAND: {
                    char tmp[48];
                    UINT32 i;
                    memset(tmp, 0, 48);
                    if (arg1 != 0) {
                        for (i = 0; i < 47u; ++i) {
                            UINT8 ch = 0;
                            UINT64 hpa = guest_va_to_hpa_addr(sh, v->save.cr3, arg1 + i);
                            if (hpa == ~0ull || is_hv_protected_pa(sh, hpa, 1) ||
                                !try_read_phys8_safe(hpa, &ch) || !ch) break;
                            tmp[i] = (char)ch;
                        }
                    }
                    hv_lock(sh);
                    if (tmp[0]) {
                        memcpy(sh->spoof_brand, tmp, 48);
                        sh->brand_spoof_active = TRUE;
                        program_brand_msrs(sh->spoof_brand);
                        for (i = 0; i < 6u; ++i)
                            msrpm_set_intercept((UINT8 *)sh->msrpm_pa, MSR_BRAND0 + i, TRUE, TRUE);
                        v->save.rax = FX_HV_SIG;
                    } else {
                        memcpy(sh->spoof_brand, sh->real_brand, 48);
                        sh->brand_spoof_active = FALSE;
                        program_brand_msrs(sh->real_brand);
                        for (i = 0; i < 6u; ++i)
                            msrpm_set_intercept((UINT8 *)sh->msrpm_pa, MSR_BRAND0 + i, FALSE, FALSE);
                        v->save.rax = FX_HV_SIG;
                    }
                    hv_unlock(sh);
                    break;
                }

                case FX_CMD_GET_BRAND: {
                    UINT32 chunk_idx = (UINT32)(arg1 & 3u);
                    const char *src = sh->brand_spoof_active ? sh->spoof_brand : sh->real_brand;
                    if (chunk_idx < 3u) {
                        const UINT64 *q = (const UINT64 *)&src[chunk_idx * 16u];
                        v->save.rax    = q[0];
                        core->regs.rbx = q[1];
                    }
                    break;
                }

                case FX_CMD_GET_CPU_STATE:
                    if (arg1 == 0ull) {
                        v->save.rax    = v->save.cr3;
                        core->regs.rbx = v->save.lstar;
                        core->regs.rcx = v->save.kernel_gs_base ? v->save.kernel_gs_base : v->save.gs.base;
                        core->regs.rdx = v->save.idtr.base;
                    } else {
                        v->save.rax    = v->save.gdtr.base;
                        core->regs.rbx = v->save.cr0;
                        core->regs.rcx = v->save.cr4;
                        core->regs.rdx = v->save.efer & ~SVME;
                    }
                    break;

                case FX_CMD_GET_FW_TABLES:
                    v->save.rax    = sh->smbios3_pa;
                    core->regs.rbx = sh->smbios2_pa;
                    core->regs.rcx = sh->acpi20_pa;
                    core->regs.rdx = sh->acpi10_pa;
                    break;

                case FX_CMD_SET_TSC_OFFSET:
                    v->save.rax = v->control.tsc_offset;
                    v->control.tsc_offset = arg1;
                    break;

                case FX_CMD_SET_STEALTH:
                    sh->stealth_tsc_active = (arg1 != 0ull) ? TRUE : FALSE;
                    if (!sh->stealth_tsc_active) v->control.tsc_offset = 0ull;
                    v->save.rax = sh->stealth_tsc_active;
                    break;

                case FX_CMD_CPUID_SET_RULE: {
                    fx_cpuid_rule in_rule;
                    UINT8 *dst = (UINT8 *)&in_rule;
                    UINT32 b, slot = ~0u, i;
                    BOOLEAN ok = TRUE;
                    for (b = 0; b < sizeof(fx_cpuid_rule); ++b) {
                        UINT64 hpa = guest_va_to_hpa_addr(sh, v->save.cr3, arg1 + b);
                        if (hpa == ~0ull || is_hv_protected_pa(sh, hpa, 1) ||
                            !try_read_phys8_safe(hpa, &dst[b])) { ok = FALSE; break; }
                    }
                    if (!ok) { v->save.rax = ~0ull; break; }
                    in_rule.active = 1u;
                    hv_lock(sh);
                    for (i = 0; i < FX_MAX_CPUID_RULES; ++i) {
                        if (sh->cpuid_rules[i].active &&
                            sh->cpuid_rules[i].leaf == in_rule.leaf &&
                            sh->cpuid_rules[i].match_subleaf == in_rule.match_subleaf &&
                            (!in_rule.match_subleaf || sh->cpuid_rules[i].subleaf == in_rule.subleaf)) {
                            slot = i;
                            break;
                        }
                        if (!sh->cpuid_rules[i].active && slot == ~0u) slot = i;
                    }
                    if (slot < FX_MAX_CPUID_RULES) {
                        if (!sh->cpuid_rules[slot].active) sh->active_cpuid_rules++;
                        sh->cpuid_rules[slot] = in_rule;
                        v->save.rax = slot;
                    } else {
                        v->save.rax = ~0ull;
                    }
                    hv_unlock(sh);
                    break;
                }

                case FX_CMD_CPUID_CLR_RULE: {
                    UINT32 target_leaf = (UINT32)arg1;
                    UINT32 target_sub  = (UINT32)arg2;
                    UINT32 i, cleared = 0;
                    hv_lock(sh);
                    for (i = 0; i < FX_MAX_CPUID_RULES; ++i) {
                        if (sh->cpuid_rules[i].active && sh->cpuid_rules[i].leaf == target_leaf &&
                            (target_sub == 0xFFFFFFFFu || sh->cpuid_rules[i].subleaf == target_sub)) {
                            memset(&sh->cpuid_rules[i], 0, sizeof(fx_cpuid_rule));
                            if (sh->active_cpuid_rules > 0u) sh->active_cpuid_rules--;
                            cleared++;
                        }
                    }
                    hv_unlock(sh);
                    v->save.rax = cleared;
                    break;
                }

                case FX_CMD_CPUID_CLR_ALL: {
                    UINT32 i;
                    hv_lock(sh);
                    memset(sh->cpuid_rules, 0, sizeof(sh->cpuid_rules));
                    sh->active_cpuid_rules = 0;
                    sh->brand_spoof_active = FALSE;
                    memcpy(sh->spoof_brand, sh->real_brand, 48);
                    program_brand_msrs(sh->real_brand);
                    for (i = 0; i < 6u; ++i)
                        msrpm_set_intercept((UINT8 *)sh->msrpm_pa, MSR_BRAND0 + i, FALSE, FALSE);
                    hv_unlock(sh);
                    v->save.rax = FX_HV_SIG;
                    break;
                }

                case FX_CMD_MSR_SET_RULE: {
                    UINT32 msr   = (UINT32)arg1;
                    UINT64 sval  = arg2;
                    UINT32 flags = (UINT32)arg3;
                    UINT32 i, slot = ~0u;
                    if (msr == EFER || msr == VM_CR || msr == HSAVE) {
                        v->save.rax = ~0ull;
                        break;
                    }
                    hv_lock(sh);
                    for (i = 0; i < FX_MAX_MSR_RULES; ++i) {
                        if (sh->msr_rules[i].active && sh->msr_rules[i].msr == msr) { slot = i; break; }
                        if (!sh->msr_rules[i].active && slot == ~0u) slot = i;
                    }
                    if (slot < FX_MAX_MSR_RULES) {
                        if (!sh->msr_rules[slot].active) sh->active_msr_rules++;
                        sh->msr_rules[slot].active    = 1u;
                        sh->msr_rules[slot].msr       = msr;
                        sh->msr_rules[slot].spoof_val = sval;
                        sh->msr_rules[slot].flags     = flags ? flags : 3u;
                        msrpm_set_intercept((UINT8 *)sh->msrpm_pa, msr,
                                            (sh->msr_rules[slot].flags & 1u) != 0,
                                            (sh->msr_rules[slot].flags & 2u) != 0);
                        v->save.rax = slot;
                    } else {
                        v->save.rax = ~0ull;
                    }
                    hv_unlock(sh);
                    break;
                }

                case FX_CMD_MSR_CLR_RULE: {
                    UINT32 msr = (UINT32)arg1;
                    UINT32 i, cleared = 0;
                    hv_lock(sh);
                    for (i = 0; i < FX_MAX_MSR_RULES; ++i) {
                        if (sh->msr_rules[i].active && sh->msr_rules[i].msr == msr) {
                            memset(&sh->msr_rules[i], 0, sizeof(fx_msr_rule));
                            if (sh->active_msr_rules > 0u) sh->active_msr_rules--;
                            if (msr != EFER && msr != VM_CR && msr != HSAVE) {
                                msrpm_set_intercept((UINT8 *)sh->msrpm_pa, msr, FALSE, FALSE);
                            }
                            cleared++;
                        }
                    }
                    hv_unlock(sh);
                    v->save.rax = cleared;
                    break;
                }

                case FX_CMD_RDMSR: {
                    UINT32 msr = (UINT32)arg1;
                    UINT64 val = 0;
                    if (msr == HSAVE) {
                        v->save.rax = 0ull;
                    } else if (msr == EFER) {
                        v->save.rax = v->save.efer & ~SVME;
                    } else if (try_rdmsr_safe(msr, &val)) {
                        v->save.rax = val;
                    } else {
                        v->save.rax = ~0ull;
                    }
                    break;
                }

                case FX_CMD_WRMSR: {
                    UINT32 msr = (UINT32)arg1;
                    if (msr == EFER || msr == VM_CR || msr == HSAVE) {
                        v->save.rax = 0ull;
                    } else {
                        v->save.rax = try_wrmsr_safe(msr, arg2);
                    }
                    break;
                }

                case FX_CMD_PHYS_READ64:
                    if (arg1 <= MAX_PHYS - 8ull && !is_hv_protected_pa(sh, arg1, 8)) {
                        UINT64 hpa0 = npt_gpa_to_hpa(sh, arg1);
                        UINT64 hpa7 = npt_gpa_to_hpa(sh, arg1 + 7ull);
                        UINT64 val  = ~0ull;
                        if (hpa0 != ~0ull && hpa7 == hpa0 + 7ull && !is_hv_protected_pa(sh, hpa0, 8) &&
                            try_read_phys64_safe(hpa0, &val))
                            v->save.rax = val;
                        else
                            v->save.rax = ~0ull;
                    } else {
                        v->save.rax = ~0ull;
                    }
                    break;

                case FX_CMD_PHYS_WRITE64:
                    if (arg1 <= MAX_PHYS - 8ull && !is_hv_protected_pa(sh, arg1, 8)) {
                        UINT64 hpa0 = npt_gpa_to_hpa(sh, arg1);
                        UINT64 hpa7 = npt_gpa_to_hpa(sh, arg1 + 7ull);
                        if (hpa0 != ~0ull && hpa7 == hpa0 + 7ull && !is_hv_protected_pa(sh, hpa0, 8) &&
                            try_write_phys64_safe(hpa0, arg2)) {
                            v->save.rax = 1ull;
                        } else {
                            v->save.rax = 0ull;
                        }
                    } else {
                        v->save.rax = 0ull;
                    }
                    break;

                case FX_CMD_PHYS_COPY_OUT: {
                    UINT64 dst_gva = arg1, src_gpa = arg2, len = arg3, i, copied = 0;
                    if (len > PAGE) len = PAGE;
                    if (src_gpa <= MAX_PHYS - len && !is_hv_protected_pa(sh, src_gpa, len)) {
                        for (i = 0; i < len; ++i) {
                            UINT8 byte_val = 0;
                            UINT64 dst_hpa = guest_va_to_hpa_addr(sh, v->save.cr3, dst_gva + i);
                            UINT64 src_hpa = npt_gpa_to_hpa(sh, src_gpa + i);
                            if (dst_hpa == ~0ull || src_hpa == ~0ull ||
                                is_hv_protected_pa(sh, dst_hpa, 1) || is_hv_protected_pa(sh, src_hpa, 1) ||
                                !try_read_phys8_safe(src_hpa, &byte_val) ||
                                !try_write_phys8_safe(dst_hpa, byte_val)) break;
                            copied++;
                        }
                    }
                    v->save.rax = copied;
                    break;
                }

                case FX_CMD_PHYS_COPY_IN: {
                    UINT64 dst_gpa = arg1, src_gva = arg2, len = arg3, i, copied = 0;
                    if (len > PAGE) len = PAGE;
                    if (dst_gpa <= MAX_PHYS - len && !is_hv_protected_pa(sh, dst_gpa, len)) {
                        for (i = 0; i < len; ++i) {
                            UINT8 byte_val = 0;
                            UINT64 src_hpa = guest_va_to_hpa_addr(sh, v->save.cr3, src_gva + i);
                            UINT64 dst_hpa = npt_gpa_to_hpa(sh, dst_gpa + i);
                            if (src_hpa == ~0ull || dst_hpa == ~0ull ||
                                is_hv_protected_pa(sh, src_hpa, 1) || is_hv_protected_pa(sh, dst_hpa, 1) ||
                                !try_read_phys8_safe(src_hpa, &byte_val) ||
                                !try_write_phys8_safe(dst_hpa, byte_val)) break;
                            copied++;
                        }
                    }
                    v->save.rax = copied;
                    break;
                }

                case FX_CMD_GVA_TO_GPA:
                    v->save.rax = translate_gva_to_gpa(sh, arg2 ? arg2 : v->save.cr3, arg1);
                    break;

                case FX_CMD_NPT_SHADOW_4K: {
                    UINT64 target_gpa = arg1 & ADDR_MASK;
                    UINT32 i, slot = ~0u;
                    UINT64 *pte;
                    if (is_hv_protected_pa(sh, target_gpa, PAGE)) {
                        v->save.rax = 0ull;
                        break;
                    }
                    hv_lock(sh);
                    for (i = 0; i < FX_MAX_NPT_SHADOWS; ++i) {
                        if (sh->npt_shadows[i].active && sh->npt_shadows[i].target_gpa == target_gpa) {
                            v->save.rax = sh->npt_shadows[i].shadow_hpa;
                            slot = 0xFFFFFFFEu;
                            break;
                        }
                        if (!sh->npt_shadows[i].active && slot == ~0u) slot = i;
                    }
                    if (slot == 0xFFFFFFFEu) { hv_unlock(sh); break; }
                    if (slot >= FX_MAX_NPT_SHADOWS || sh->spare_used + 3u > FX_SPARE_PAGES) {
                        hv_unlock(sh);
                        v->save.rax = 0ull;
                        break;
                    }
                    pte = npt_get_or_split_4k_pte_locked(sh, target_gpa);
                    if (!pte || sh->spare_used >= FX_SPARE_PAGES) {
                        hv_unlock(sh);
                        v->save.rax = 0ull;
                        break;
                    }
                    {
                        UINT64 shadow_pa = sh->spare_pages[sh->spare_used++];
                        UINT64 b;
                        for (b = 0; b < PAGE; b += 8ull) {
                            UINT64 qv = 0;
                            try_read_phys64_safe(target_gpa + b, &qv);
                            *(UINT64 *)(shadow_pa + b) = qv;
                        }
                        *pte = (shadow_pa & ADDR_MASK) | NPT_LEAF_FLAGS;
                        sh->npt_shadows[slot].active     = 1u;
                        sh->npt_shadows[slot].target_gpa = target_gpa;
                        sh->npt_shadows[slot].shadow_hpa = shadow_pa;
                        sh->npt_shadows[slot].orig_flags = NPT_LEAF_FLAGS;
                        sh->active_npt_shadows++;
                        _InterlockedIncrement64(&sh->tlb_generation);
                        v->control.tlb_control = 1;
                        v->save.rax = shadow_pa;
                    }
                    hv_unlock(sh);
                    break;
                }

                case FX_CMD_NPT_REMAP_4K: {
                    UINT64 target_gpa = arg1 & ADDR_MASK;
                    UINT64 new_hpa    = arg2 & ADDR_MASK;
                    UINT64 flags      = arg3 ? (arg3 & 0xFFFull) : NPT_LEAF_FLAGS;
                    UINT64 *pte;
                    if (is_hv_protected_pa(sh, target_gpa, PAGE) || is_hv_protected_pa(sh, new_hpa, PAGE)) {
                        v->save.rax = 0ull;
                        break;
                    }
                    hv_lock(sh);
                    pte = npt_get_or_split_4k_pte_locked(sh, target_gpa);
                    if (pte) {
                        *pte = new_hpa | flags;
                        _InterlockedIncrement64(&sh->tlb_generation);
                        v->control.tlb_control = 1;
                        v->save.rax = 1ull;
                    } else {
                        v->save.rax = 0ull;
                    }
                    hv_unlock(sh);
                    break;
                }

                case FX_CMD_NPT_RESTORE_4K: {
                    UINT64 target_gpa = arg1 & ADDR_MASK;
                    UINT64 *pte;
                    UINT32 i;
                    if (is_hv_protected_pa(sh, target_gpa, PAGE)) {
                        v->save.rax = 0ull;
                        break;
                    }
                    hv_lock(sh);
                    pte = npt_get_or_split_4k_pte_locked(sh, target_gpa);
                    if (pte) {
                        *pte = target_gpa | NPT_LEAF_FLAGS;
                        for (i = 0; i < FX_MAX_NPT_SHADOWS; ++i) {
                            if (sh->npt_shadows[i].active && sh->npt_shadows[i].target_gpa == target_gpa) {
                                sh->npt_shadows[i].active = 0u;
                                if (sh->active_npt_shadows > 0u) sh->active_npt_shadows--;
                            }
                        }
                        _InterlockedIncrement64(&sh->tlb_generation);
                        v->control.tlb_control = 1;
                        v->save.rax = 1ull;
                    } else {
                        v->save.rax = 0ull;
                    }
                    hv_unlock(sh);
                    break;
                }

                case FX_CMD_PORT_IN: {
                    UINT16 port  = (UINT16)arg1;
                    UINT32 width = (UINT32)arg2;
                    if (width == 1u)      v->save.rax = __inbyte(port);
                    else if (width == 2u) v->save.rax = __inword(port);
                    else if (width == 4u) v->save.rax = __indword(port);
                    else                  v->save.rax = ~0ull;
                    break;
                }

                case FX_CMD_PORT_OUT: {
                    UINT16 port  = (UINT16)arg1;
                    UINT32 width = (UINT32)arg2;
                    UINT32 val   = (UINT32)arg3;
                    if (width == 1u)      __outbyte(port, (UINT8)val);
                    else if (width == 2u) __outword(port, (UINT16)val);
                    else if (width == 4u) __outdword(port, val);
                    v->save.rax = 1ull;
                    break;
                }

                case FX_CMD_SMN_READ:
                    v->save.rax = smn_read32_locked(sh, (UINT32)arg1);
                    break;

                case FX_CMD_SMN_WRITE:
                    smn_write32_locked(sh, (UINT32)arg1, (UINT32)arg2);
                    v->save.rax = 1ull;
                    break;

                case FX_CMD_PORT_SET_RULE: {
                    UINT16 port  = (UINT16)arg1;
                    UINT32 sval  = (UINT32)arg2;
                    UINT16 flags = (UINT16)(arg3 ? arg3 : 3u);
                    UINT32 i, slot = ~0u;
                    hv_lock(sh);
                    for (i = 0; i < FX_MAX_PORT_RULES; ++i) {
                        if (sh->port_rules[i].active && sh->port_rules[i].port == port) { slot = i; break; }
                        if (!sh->port_rules[i].active && slot == ~0u) slot = i;
                    }
                    if (slot < FX_MAX_PORT_RULES && sh->iopm_pa) {
                        if (!sh->port_rules[slot].active) sh->active_port_rules++;
                        sh->port_rules[slot].active    = 1u;
                        sh->port_rules[slot].port      = port;
                        sh->port_rules[slot].spoof_val = sval;
                        sh->port_rules[slot].flags     = flags;
                        iopm_refresh_all(sh);
                        v->control.intercept_vec3 |= INTERCEPT_IOIO;
                        v->save.rax = slot;
                    } else {
                        v->save.rax = ~0ull;
                    }
                    hv_unlock(sh);
                    break;
                }

                case FX_CMD_PORT_CLR_RULE: {
                    UINT16 port = (UINT16)arg1;
                    UINT32 i, cleared = 0;
                    hv_lock(sh);
                    for (i = 0; i < FX_MAX_PORT_RULES; ++i) {
                        if (sh->port_rules[i].active && sh->port_rules[i].port == port) {
                            sh->port_rules[i].active = 0u;
                            if (sh->active_port_rules > 0u) sh->active_port_rules--;
                            cleared++;
                        }
                    }
                    iopm_refresh_all(sh);
                    if (sh->active_port_rules == 0u) {
                        v->control.intercept_vec3 &= ~INTERCEPT_IOIO;
                    }
                    hv_unlock(sh);
                    v->save.rax = cleared;
                    break;
                }

                default:
                    v->save.rax = 0ull;
                    break;
            }
        }
        v->save.rip = v->control.nrip ? v->control.nrip : (v->save.rip + 3ull);
        if (sh->stealth_tsc_active) v->control.tsc_offset -= (__rdtsc() - t0);
        return;
    }

    if (code == VMEXIT_NPF) {
        handle_dynamic_npf(v, sh, v->control.exit_info2);
        if (sh->stealth_tsc_active) v->control.tsc_offset -= (__rdtsc() - t0);
        return;
    }

    v->control.eventinj = (1ull << 31) | (3ull << 8) | 6ull;
}

static BOOLEAN relocate_hv_image(EFI_HANDLE image, EFI_BOOT_SERVICES *bs, fx_hv_shared *sh, UINT64 *out_delta) {
    static EFI_GUID li_guid = EFI_LOADED_IMAGE_PROTOCOL_GUID;
    EFI_LOADED_IMAGE_PROTOCOL *li = NULL;
    UINT64 old_base, size, new_base;
    UINTN pages;
    UINT8 *b, *opt, *r, *end;
    UINT32 e_lfanew, reloc_rva, reloc_size;

    if (EFI_ERROR(bs->HandleProtocol(image, &li_guid, (VOID **)&li)) || !li)
        return FALSE;

    old_base = (UINT64)li->ImageBase;
    size     = li->ImageSize;
    pages    = (UINTN)((size + PAGE - 1ull) / PAGE);
    new_base = rt_alloc_pages(bs, sh, EfiRuntimeServicesCode, pages);
    if (!new_base) return FALSE;

    memcpy((void *)new_base, (const void *)old_base, (UINTN)size);
    *out_delta = new_base - old_base;

    b = (UINT8 *)old_base;
    e_lfanew = *(UINT32 *)(b + 0x3Cu);
    opt = b + e_lfanew + 24u;
    reloc_rva  = *(UINT32 *)(opt + 152u);
    reloc_size = *(UINT32 *)(opt + 156u);
    r   = (UINT8 *)(new_base + reloc_rva);
    end = r + reloc_size;

    while (reloc_rva && reloc_size && r < end) {
        UINT32 page_rva   = *(UINT32 *)(r + 0u);
        UINT32 block_size = *(UINT32 *)(r + 4u);
        UINT16 *entries;
        UINT32 count, i;
        if (block_size < 8u) break;
        entries = (UINT16 *)(r + 8u);
        count   = (block_size - 8u) / 2u;
        for (i = 0; i < count; ++i) {
            if ((entries[i] >> 12) == 10u) {
                *(UINT64 *)(new_base + page_rva + (entries[i] & 0xFFFu)) += *out_delta;
            }
        }
        r += block_size;
    }
    return TRUE;
}

typedef UINT64 (*svm_resident_fn)(fx_core_state *core);

static void setup_core_vmcb_and_enter(fx_core_state *core) {
    fx_hv_shared *sh = core->shared;
    fx_cpu_desc hd;
    vmcb *v = (vmcb *)core->guest_vmcb_pa;
    int r[4];

    __writemsr(EFER, __readmsr(EFER) | SVME);
    __writemsr(HSAVE, core->hsave_pa);

    __cpuid(r, 1);
    {
        UINT64 cr4 = __readcr4() | (1ull << 9) | (1ull << 10);
        if (r[2] & (1 << 26)) cr4 |= (1ull << 18);
        __writecr4(cr4);
    }

    cpu_capture_state(&hd);
    segment(&v->save.cs, hd.cs, 0x029bu);
    segment(&v->save.ss, hd.ss, 0x0093u);
    segment(&v->save.ds, hd.ds, 0x0093u);
    segment(&v->save.es, hd.es, 0x0093u);
    v->save.gdtr.base  = hd.gdt_base;  v->save.gdtr.limit = hd.gdt_limit;
    v->save.idtr.base  = hd.idt_base;  v->save.idtr.limit = hd.idt_limit;
    v->save.cr0        = __readcr0();
    v->save.cr3        = __readcr3();
    v->save.cr4        = __readcr4();
    v->save.efer       = __readmsr(EFER);
    v->save.cpl        = 0;
    v->save.g_pat      = __readmsr(IA32_PAT);
    if (!v->save.g_pat) v->save.g_pat = 0x0007040600070406ull;

    v->control.guest_asid     = core->core_id + 1u;
    v->control.tlb_control    = 1;
    v->control.iopm_base_pa   = sh->iopm_pa;
    v->control.msrpm_base_pa  = sh->msrpm_pa;
    v->control.intercept_vec3 = INTERCEPT_CPUID | INTERCEPT_MSR;
    v->control.intercept_vec4 = INTERCEPT_VMRUN | INTERCEPT_VMMCALL;
    v->control.np_enable      = 1;
    v->control.n_cr3          = sh->npt_pml4_pa;

    if (sh->host_gdt_pa) cpu_load_gdt((const void *)sh->host_gdt_pa);
    if (sh->host_idt_pa) cpu_load_idt((const void *)sh->host_idt_pa);
    __writecr3(sh->host_pml4_pa);

    _InterlockedIncrement(&sh->vmrun_cores);
    {
        svm_resident_fn entry_fn = (svm_resident_fn)((UINT64)&svm_resident_loop + sh->reloc_delta);
        entry_fn(core);
    }
}

typedef struct {
    fx_hv_shared  *shared;
    fx_core_state *cores[FX_MAX_CORES];
    volatile long  next_slot;
} fx_ap_batch;

static void EFIAPI ap_virtualize_proc(VOID *arg) {
    fx_ap_batch *batch = (fx_ap_batch *)arg;
    fx_hv_shared *sh   = batch->shared;
    UINT32 slot        = (UINT32)_InterlockedIncrement(&batch->next_slot);
    if (sh->brand_spoof_active && program_brand_msrs(sh->spoof_brand)) {
        _InterlockedIncrement(&sh->msr_spoof_cores);
    }
    if (slot < FX_MAX_CORES && batch->cores[slot]) {
        setup_core_vmcb_and_enter(batch->cores[slot]);
    }
}

static BOOLEAN vector_has_error_code(UINT32 vec) {
    return (vec == 8u || (vec >= 10u && vec <= 14u) || vec == 17u ||
            vec == 21u || vec == 29u || vec == 30u) ? TRUE : FALSE;
}

BOOLEAN svm_go_resident(EFI_HANDLE image, EFI_SYSTEM_TABLE *st, BOOLEAN enable_boot_brand_spoof) {
    EFI_BOOT_SERVICES *bs = st->BootServices;
    fx_hv_shared *sh;
    fx_core_state *bsp;
    fx_ap_batch ap_batch;
    UINT64 stack_base, gdt_page, idt_page, delta = 0, dummy_msr = 0;
    UINTN sh_pages = (sizeof(fx_hv_shared) + PAGE - 1ull) / PAGE;
    fx_cpu_desc hd;
    UINT8 *msrpm;
    UINT32 i;

    if (svm_is_resident()) {
        out(L"[RESIDENT PASS] Ring -1 hypervisor is already active.\r\n");
        return TRUE;
    }
    if (!svm_probe()) return FALSE;

    memset(&ap_batch, 0, sizeof(ap_batch));
    sh = (fx_hv_shared *)rt_alloc_pages(bs, NULL, EfiRuntimeServicesData, sh_pages);
    if (!sh) return FALSE;
    register_hv_range(sh, (UINT64)sh, sh_pages);

    bsp = (fx_core_state *)rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 1);
    if (!bsp) return FALSE;

    sh->auth_key         = FX_DEFAULT_AUTH_KEY;
    sh->hw_auth_unlocked = TRUE;
    discover_firmware_tables(st, sh);

    {
        char current_brand[49];
        svm_read_cpu_brand(current_brand);
        memcpy(sh->real_brand, current_brand, 48);
        memcpy(sh->spoof_brand, current_brand, 48);
    }
    sh->brand_spoof_active = enable_boot_brand_spoof;
    sh->total_cores = 1;
    if (enable_boot_brand_spoof) {
        copy_brand_str(sh->spoof_brand, svm_get_brand_preset());
        if (program_brand_msrs(sh->spoof_brand)) _InterlockedIncrement(&sh->msr_spoof_cores);
    }

    sh->npt_pml4_pa  = build_identity_tables(bs, sh, TRUE);
    sh->host_pml4_pa = build_identity_tables(bs, sh, FALSE);
    sh->msrpm_pa     = rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 2);
    sh->iopm_pa      = rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 3);
    gdt_page         = rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 1);
    idt_page         = rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 2);
    if (!sh->npt_pml4_pa || !sh->host_pml4_pa || !sh->msrpm_pa || !sh->iopm_pa || !gdt_page || !idt_page)
        return FALSE;

    // Spare pages are for guest NPT splits and guest 4K shadows, so do not mark them hv-private
    for (i = 0; i < FX_SPARE_PAGES; ++i) {
        sh->spare_pages[i] = rt_alloc_pages(bs, NULL, EfiRuntimeServicesData, 1);
        if (!sh->spare_pages[i]) return FALSE;
    }

    msrpm = (UINT8 *)sh->msrpm_pa;
    msrpm_set_intercept(msrpm, EFER,  TRUE, TRUE);
    msrpm_set_intercept(msrpm, VM_CR, TRUE, TRUE);
    msrpm_set_intercept(msrpm, HSAVE, TRUE, TRUE);
    if (enable_boot_brand_spoof) {
        for (i = 0; i < 6u; ++i) {
            msrpm_set_intercept(msrpm, MSR_BRAND0 + i, TRUE, TRUE);
        }
    }

    if (!relocate_hv_image(image, bs, sh, &delta)) {
        out(L"[FAIL] Could not relocate hypervisor into runtime code memory.\r\n");
        return FALSE;
    }
    sh->reloc_delta = delta;

    // Build persistent Host GDT and error-code-accurate 256-entry Host IDT
    cpu_capture_state(&hd);
    if (hd.gdt_limit < 4000u) {
        #pragma pack(push, 1)
        struct { UINT16 limit; UINT64 base; } *gdtr_hdr = (void *)gdt_page;
        #pragma pack(pop)
        memcpy((void *)(gdt_page + 16ull), (const void *)hd.gdt_base, (UINTN)hd.gdt_limit + 1u);
        gdtr_hdr->limit = hd.gdt_limit;
        gdtr_hdr->base  = gdt_page + 16ull;
        sh->host_gdt_pa = gdt_page;
    }
    {
        #pragma pack(push, 1)
        struct { UINT16 limit; UINT64 base; } *idtr_hdr = (void *)idt_page;
        #pragma pack(pop)
        UINT8 *idt_entries = (UINT8 *)(idt_page + 16ull);
        UINT64 isr_no_err  = (UINT64)&host_isr_no_err   + delta;
        UINT64 isr_err     = (UINT64)&host_isr_with_err + delta;
        UINT32 vec;
        for (vec = 0; vec < 256u; ++vec) {
            UINT64 target = vector_has_error_code(vec) ? isr_err : isr_no_err;
            UINT8 *g = idt_entries + vec * 16u;
            *(UINT16 *)(g + 0) = (UINT16)(target & 0xFFFFu);
            *(UINT16 *)(g + 2) = hd.cs;
            g[4] = 0;
            g[5] = 0x8Eu;
            *(UINT16 *)(g + 6) = (UINT16)((target >> 16) & 0xFFFFu);
            *(UINT32 *)(g + 8) = (UINT32)(target >> 32);
            *(UINT32 *)(g + 12) = 0;
        }
        idtr_hdr->limit = 256u * 16u - 1u;
        idtr_hdr->base  = idt_page + 16ull;
        sh->host_idt_pa = idt_page;
    }

    // Self-test the persistent Host IDT for both #UD (no error code) and #GP (with error code)
    cpu_load_idt((const void *)sh->host_idt_pa);
    {
        typedef UINT32 (*ud2_test_fn)(void);
        typedef UINT32 (*r64_test_fn)(UINT64, UINT64 *);
        ud2_test_fn fn_ud2 = (ud2_test_fn)((UINT64)&test_host_ud2_recovery + delta);
        r64_test_fn fn_r64 = (r64_test_fn)((UINT64)&try_read_phys64_safe + delta);
        if (!fn_ud2() || fn_r64(0x8000000000000000ull, &dummy_msr) != 0u) {
            cpu_load_idt(&hd.idt_limit);
            out(L"[FAIL] Persistent Host IDT exception self-test failed.\r\n");
            return FALSE;
        }
    }
    cpu_load_idt(&hd.idt_limit);
    out(L"[IDT PASS] Persistent 256-entry Host IDT verified (#UD + #GP recovery ok).\r\n");

    bsp->guest_vmcb_pa = rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 1);
    bsp->host_vmcb_pa  = rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 1);
    bsp->hsave_pa      = rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 1);
    stack_base         = rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 8);
    if (!bsp->guest_vmcb_pa || !bsp->host_vmcb_pa || !bsp->hsave_pa || !stack_base)
        return FALSE;
    bsp->host_stack_top = stack_base + 8ull * PAGE;
    bsp->shared         = sh;
    bsp->core_id        = 0;

    {
        static EFI_GUID mp_guid = EFI_MP_SERVICES_PROTOCOL_GUID;
        EFI_HANDLE mp_handles[8];
        UINTN mp_sz = sizeof(mp_handles);
        EFI_MP_SERVICES_PROTOCOL *mp = NULL;
        if (!EFI_ERROR(bs->LocateHandle(ByProtocol, &mp_guid, NULL, &mp_sz, mp_handles)) &&
            mp_sz >= sizeof(EFI_HANDLE) &&
            !EFI_ERROR(bs->HandleProtocol(mp_handles[0], &mp_guid, (VOID **)&mp)) && mp) {
            UINTN total = 1, enabled = 1;
            if (!EFI_ERROR(mp->GetNumberOfProcessors(mp, &total, &enabled)) && total > 1) {
                UINT32 c;
                sh->total_cores = (long)total;
                ap_batch.shared = sh;
                for (c = 1u; c < (UINT32)total && c < FX_MAX_CORES; ++c) {
                    fx_core_state *ap = (fx_core_state *)rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 1);
                    UINT64 ap_stk     = rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 8);
                    if (!ap || !ap_stk) break;
                    ap->guest_vmcb_pa  = rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 1);
                    ap->host_vmcb_pa   = rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 1);
                    ap->hsave_pa       = rt_alloc_pages(bs, sh, EfiRuntimeServicesData, 1);
                    if (!ap->guest_vmcb_pa || !ap->host_vmcb_pa || !ap->hsave_pa) break;
                    ap->host_stack_top = ap_stk + 8ull * PAGE;
                    ap->shared         = sh;
                    ap->core_id        = c;
                    ap_batch.cores[c]  = ap;
                }
                mp->StartupAllAPs(mp, ap_virtualize_proc, TRUE, NULL, 0, &ap_batch, NULL);
            }
        }
    }

    setup_core_vmcb_and_enter(bsp);
    return svm_is_resident();
}
