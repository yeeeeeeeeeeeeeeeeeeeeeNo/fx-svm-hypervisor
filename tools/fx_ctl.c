// fx_ctl.c - Reference CLI & Hardware/Spoof Controller built on fx_hv_sdk.h
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <intrin.h>
#include "../include/fx_hv_sdk.h"

void svm_handle_exit(void *core) { (void)core; }

static void read_cpuid_brand(char out_brand[49]) {
    int r[4];
    memset(out_brand, 0, 49);
    for (int i = 0; i < 3; ++i) {
        __cpuid(r, 0x80000002 + i);
        memcpy(&out_brand[i * 16 + 0],  &r[0], 4);
        memcpy(&out_brand[i * 16 + 4],  &r[1], 4);
        memcpy(&out_brand[i * 16 + 8],  &r[2], 4);
        memcpy(&out_brand[i * 16 + 12], &r[3], 4);
    }
}

static int sync_windows_registry_brand(const char *brand) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    int updated = 0;
    for (DWORD i = 0; i < si.dwNumberOfProcessors; ++i) {
        char subkey[128];
        snprintf(subkey, sizeof(subkey), "HARDWARE\\Description\\System\\CentralProcessor\\%lu", (unsigned long)i);
        HKEY hk = NULL;
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, subkey, 0, KEY_SET_VALUE, &hk) == ERROR_SUCCESS) {
            if (RegSetValueExA(hk, "ProcessorNameString", 0, REG_SZ,
                               (const BYTE *)brand, (DWORD)strlen(brand) + 1) == ERROR_SUCCESS) {
                updated++;
            }
            RegCloseKey(hk);
        }
    }
    return updated;
}

static void print_usage(void) {
    printf("\nUsage (all commands execute in Ring -1 via VMMCALL):\n");
    printf("  fx_ctl status                          Show Ring -1 telemetry & per-core CPUID\n");
    printf("  fx_ctl set-brand \"<47-char string>\"    Program CPUID brand spoof + sync OS\n");
    printf("  fx_ctl clear-spoofs                    Clear all CPUID rules & restore real brand\n");
    printf("  fx_ctl spoof-cpuid <leaf> <eax> <ebx> <ecx> <edx>   Spoof any CPUID leaf\n");
    printf("  fx_ctl spoof-msr <msr_hex> <val_hex>   Spoof reads/writes to any MSR in Ring -1\n");
    printf("  fx_ctl rdmsr <msr_hex>                 Read any hardware MSR from Ring -1\n");
    printf("  fx_ctl wrmsr <msr_hex> <val_hex>       Write any hardware MSR from Ring -1\n");
    printf("  fx_ctl smn <addr_hex> [write_val_hex]  Read/write internal AMD SMN bus\n");
    printf("  fx_ctl phys <gpa_hex> [qword_count]    Dump physical RAM / MMIO BAR from Ring -1\n");
    printf("  fx_ctl shadow-4k <gpa_hex>             Shadow a 4K physical page in NPT\n");
    printf("  fx_ctl spoof-port <port_hex> <val_hex> Spoof hardware I/O port reads in Ring -1\n");
    printf("  fx_ctl kaslr                           Dump live guest CR3, LSTAR, KPCR, IDTR, SMBIOS & ACPI PAs\n");
    printf("  fx_ctl stealth <on|off>                Toggle hardware RDTSC #VMEXIT latency compensation\n");
    printf("  fx_ctl stealth-cloak <on|off|mask> [oh] Set stealth flags (1=TSC 2=CPUID 4=UD 8=HVRAM)\n");
    printf("  fx_ctl stealth-status                  Show active stealth flags, TSC overhead & hidden pages\n");
    printf("  fx_ctl pte <gva_hex> [cr3_hex]         Query 4-level page table GPA, leaf PTE & effective prot\n");
    printf("  fx_ctl vread <cr3_hex> <gva_hex> [len] Dump virtual memory across arbitrary CR3\n");
    printf("  fx_ctl cr3-watch <on|off|poll>         Observe live hardware CR3 switches\n");
    printf("  fx_ctl bp-poll | bp-clr [slot]         Poll or clear Ring -1 DR0..DR3 breakpoint hits\n");
    printf("  fx_ctl auth-lock <hex_key>             Lock Ring -1 hypercalls behind auth key\n");
    printf("  fx_ctl auth-unlock <hex_key>           Unlock Ring -1 hypercalls with auth key\n");
    printf("  fx_ctl sync                            Sync VMCB/MSR/DR state across all logical CPU cores\n");
    printf("  fx_ctl fan <status|auto|full|off|1..7> Direct ThinkPad EC fan & thermal control\n");
    printf("  fx_ctl hwinfo                          Dump hidden Ryzen silicon & EC telemetry\n");
}

static uint32_t sync_all_cores(void) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    uint32_t synced = 0;
    DWORD_PTR orig_mask = SetThreadAffinityMask(GetCurrentThread(), 1);
    for (DWORD i = 0; i < si.dwNumberOfProcessors && i < 64; ++i) {
        if (SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)1ull << i)) {
            __try {
                fx_hv_sync_core(NULL, NULL, NULL);
                synced++;
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                // Core not virtualized (e.g. AP reset by OS INIT-SIPI-SIPI)
            }
        }
    }
    if (orig_mask) SetThreadAffinityMask(GetCurrentThread(), orig_mask);
    else           SetThreadAffinityMask(GetCurrentThread(), 1);
    return synced;
}

// Discover AMD PSP / CCP (Vendor 0x1022, Class 0x1080) MMIO BAR2 over PCI config ports
static uint64_t discover_amd_psp_bar(uint32_t *out_bdf, uint32_t *out_did) {
    for (uint32_t bus = 0; bus < 8; ++bus) {
        for (uint32_t dev = 0; dev < 32; ++dev) {
            for (uint32_t fn = 0; fn < 8; ++fn) {
                uint32_t addr = 0x80000000u | (bus << 16) | (dev << 11) | (fn << 8);
                fx_hv_port_out(0xCF8, 4, addr);
                uint32_t vd = fx_hv_port_in(0xCFC, 4);
                if (vd == 0xFFFFFFFFu || (vd & 0xFFFFu) != 0x1022u) {
                    if (fn == 0 && vd == 0xFFFFFFFFu) break;
                    continue;
                }
                fx_hv_port_out(0xCF8, 4, addr | 0x08u);
                uint32_t class_rev = fx_hv_port_in(0xCFC, 4);
                if ((class_rev >> 16) == 0x1080u) {
                    fx_hv_port_out(0xCF8, 4, addr | 0x18u); // BAR2
                    uint32_t bar2_lo = fx_hv_port_in(0xCFC, 4);
                    if (bar2_lo == 0 || bar2_lo == 0xFFFFFFFFu || (bar2_lo & 1u) != 0)
                        continue; // must be valid memory BAR, not I/O BAR
                    uint64_t bar_pa = (uint64_t)(bar2_lo & ~0xFu);
                    if (((bar2_lo >> 1) & 3u) == 2u) {
                        // 64-bit MMIO BAR: read upper 32 bits from BAR3 (offset 0x1C)
                        fx_hv_port_out(0xCF8, 4, addr | 0x1Cu);
                        uint32_t bar2_hi = fx_hv_port_in(0xCFC, 4);
                        bar_pa |= ((uint64_t)bar2_hi << 32);
                    }
                    if (out_bdf) *out_bdf = (bus << 8) | (dev << 3) | fn;
                    if (out_did) *out_did = (vd >> 16);
                    return bar_pa;
                }
            }
        }
    }
    return 0;
}

int main(int argc, char **argv) {
    if (!SetThreadAffinityMask(GetCurrentThread(), 1)) {
        fprintf(stderr, "[WARN] SetThreadAffinityMask(CPU 0) failed (err=%lu)\n", GetLastError());
    }

    int r[4] = {0};
    __cpuid(r, 0x400000F0);
    int hv_active = 0;
    __try {
        hv_active = fx_hv_is_active();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        hv_active = 0;
    }

    printf("================================================================\n");
    printf(" FX.RIP Ring -1 Programmable Spoofing & Hardware SDK (fx_ctl)\n");
    printf("================================================================\n");

    if (!hv_active) {
        char brand[49];
        read_cpuid_brand(brand);
        printf("[STATUS] Ring -1 Hypervisor : NOT ACTIVE (Boot via FX.RIP UEFI first)\n");
        printf("[CPUID ] Current CPU Brand  : %s\n", brand);
        print_usage();
        return 1;
    }

    if (argc >= 2) {
        const char *cmd = argv[1];

        if ((_stricmp(cmd, "set") == 0 || _stricmp(cmd, "set-brand") == 0) && argc >= 3) {
            if (fx_hv_set_brand(argv[2])) {
                printf("[RING -1] Programmed CPUID Brand -> \"%s\"\n", argv[2]);
                int s = sync_windows_registry_brand(argv[2]);
                printf("[OS SYNC] Updated %d/16 Windows CentralProcessor registry keys.\n", s);
            }
            return 0;
        }

        if (_stricmp(cmd, "clear-spoofs") == 0) {
            fx_hv_cpuid_clear_all();
            char real_b[49];
            read_cpuid_brand(real_b);
            int s = sync_windows_registry_brand(real_b);
            printf("[RING -1] All CPUID spoof rules cleared. Restored real brand: \"%s\" (%d keys synced)\n", real_b, s);
            return 0;
        }

        if (_stricmp(cmd, "spoof-cpuid") == 0 && argc >= 7) {
            uint32_t leaf = (uint32_t)strtoul(argv[2], NULL, 0);
            uint32_t eax  = (uint32_t)strtoul(argv[3], NULL, 0);
            uint32_t ebx  = (uint32_t)strtoul(argv[4], NULL, 0);
            uint32_t ecx  = (uint32_t)strtoul(argv[5], NULL, 0);
            uint32_t edx  = (uint32_t)strtoul(argv[6], NULL, 0);
            uint64_t slot = fx_hv_spoof_cpuid_leaf(leaf, 0, 0, eax, ebx, ecx, edx);
            printf("[RING -1] Programmed CPUID leaf 0x%08X in rule slot %llu -> EAX=0x%08X EBX=0x%08X ECX=0x%08X EDX=0x%08X\n",
                   leaf, (unsigned long long)slot, eax, ebx, ecx, edx);
            return 0;
        }

        if (_stricmp(cmd, "spoof-msr") == 0 && argc >= 4) {
            uint32_t msr = (uint32_t)strtoul(argv[2], NULL, 0);
            uint64_t val = strtoull(argv[3], NULL, 0);
            uint64_t slot = fx_hv_msr_set_spoof(msr, val, FX_MSR_TRAP_READ | FX_MSR_TRAP_WRITE);
            printf("[RING -1] Programmed MSR 0x%08X spoof in slot %llu -> 0x%016llX\n",
                   msr, (unsigned long long)slot, (unsigned long long)val);
            return 0;
        }

        if (_stricmp(cmd, "rdmsr") == 0 && argc >= 3) {
            uint32_t msr = (uint32_t)strtoul(argv[2], NULL, 0);
            uint64_t val = fx_hv_rdmsr(msr);
            printf("[RING -1] RDMSR(0x%08X) = 0x%016llX\n", msr, (unsigned long long)val);
            return 0;
        }

        if (_stricmp(cmd, "wrmsr") == 0 && argc >= 4) {
            uint32_t msr = (uint32_t)strtoul(argv[2], NULL, 0);
            uint64_t val = strtoull(argv[3], NULL, 0);
            int ok = fx_hv_wrmsr(msr, val);
            printf("[RING -1] WRMSR(0x%08X, 0x%016llX) -> %s\n",
                   msr, (unsigned long long)val, ok ? "OK" : "#GP CAUGHT (LOCKED)");
            return 0;
        }

        if (_stricmp(cmd, "smn") == 0 && argc >= 3) {
            uint32_t addr = (uint32_t)strtoul(argv[2], NULL, 0);
            if (argc >= 4) {
                uint32_t val = (uint32_t)strtoul(argv[3], NULL, 0);
                fx_hv_smn_write(addr, val);
                printf("[RING -1] SMN_WRITE(0x%08X) <= 0x%08X\n", addr, val);
            } else {
                uint32_t val = fx_hv_smn_read(addr);
                printf("[RING -1] SMN_READ(0x%08X)  => 0x%08X\n", addr, val);
            }
            return 0;
        }

        if (_stricmp(cmd, "phys") == 0 && argc >= 3) {
            uint64_t gpa = strtoull(argv[2], NULL, 0);
            uint32_t count = (argc >= 4) ? (uint32_t)strtoul(argv[3], NULL, 0) : 8u;
            if (count > 64u) count = 64u;
            for (uint32_t i = 0; i < count; ++i) {
                uint64_t v = fx_hv_phys_read64(gpa + i * 8ull);
                printf("  GPA 0x%012llX : 0x%016llX\n",
                       (unsigned long long)(gpa + i * 8ull), (unsigned long long)v);
            }
            return 0;
        }

        if (_stricmp(cmd, "shadow-4k") == 0 && argc >= 3) {
            uint64_t gpa = strtoull(argv[2], NULL, 0) & ~0xFFFull;
            uint64_t hpa = fx_hv_npt_shadow_4k(gpa);
            printf("[RING -1] NPT 4K Shadow for GPA 0x%012llX -> Shadow HPA 0x%012llX\n",
                   (unsigned long long)gpa, (unsigned long long)hpa);
            return 0;
        }

        if (_stricmp(cmd, "spoof-port") == 0 && argc >= 4) {
            uint16_t port = (uint16_t)strtoul(argv[2], NULL, 0);
            uint32_t val  = (uint32_t)strtoul(argv[3], NULL, 0);
            uint64_t slot = fx_hv_port_set_spoof(port, val, 3u);
            printf("[RING -1] Programmed I/O Port 0x%04X spoof in IOPM slot %llu -> 0x%08X\n",
                   port, (unsigned long long)slot, val);
            return 0;
        }

        if (_stricmp(cmd, "stealth") == 0 && argc >= 3) {
            int en = (_stricmp(argv[2], "on") == 0 || _stricmp(argv[2], "1") == 0);
            fx_hv_set_stealth_tsc(en);
            uint32_t synced = sync_all_cores();
            printf("[RING -1] Hardware RDTSC Stealth Timing Compensation : %s (%u cores synced)\n",
                   en ? "ENABLED" : "DISABLED", synced);
            return 0;
        }

        if (_stricmp(cmd, "stealth-cloak") == 0 && argc >= 3) {
            uint32_t mask = 0;
            uint64_t oh = (argc >= 4) ? strtoull(argv[3], NULL, 0) : 0ull;
            if (_stricmp(argv[2], "on") == 0 || _stricmp(argv[2], "all") == 0) mask = FX_STEALTH_ALL;
            else if (_stricmp(argv[2], "off") == 0) mask = 0u;
            else mask = (uint32_t)strtoul(argv[2], NULL, 0);
            uint64_t out_oh = 0;
            uint32_t applied = fx_hv_set_stealth_flags(mask, oh, &out_oh);
            uint32_t synced = sync_all_cores();
            printf("[RING -1] Stealth Cloak Flags=0x%02X (TSC overhead=%llu cycles, %u cores synced)\n",
                   applied, (unsigned long long)out_oh, synced);
            return 0;
        }

        if (_stricmp(cmd, "stealth-status") == 0) {
            uint64_t oh = 0, sgen = 0, hpages = 0;
            uint32_t fl = fx_hv_get_stealth_flags(&oh, &sgen, &hpages);
            printf("[STEALTH  ] Flags=0x%02X (TSC=%d CPUID=%d UD_VMMCALL=%d HIDE_HV_RAM=%d)\n",
                   fl, (fl & FX_STEALTH_TSC) ? 1 : 0, (fl & FX_STEALTH_HIDE_CPUID) ? 1 : 0,
                   (fl & FX_STEALTH_UD_BAD_VMMCALL) ? 1 : 0, (fl & FX_STEALTH_HIDE_HV_RAM) ? 1 : 0);
            printf("[STEALTH  ] TSC Overhead=%llu | StateGen=%llu | Hidden HV Pages=%llu\n",
                   (unsigned long long)oh, (unsigned long long)sgen, (unsigned long long)hpages);
            return 0;
        }

        if (_stricmp(cmd, "pte") == 0 && argc >= 3) {
            uint64_t gva = strtoull(argv[2], NULL, 0);
            uint64_t cr3 = (argc >= 4) ? strtoull(argv[3], NULL, 0) : 0ull;
            uint64_t pte = 0, pgsz = 0, eff = 0;
            uint64_t gpa = fx_hv_virt_query_pte(cr3, (const void *)(uintptr_t)gva, &pte, &pgsz, &eff);
            printf("[PTE      ] CR3=0x%012llX GVA=0x%016llX -> GPA=0x%012llX\n",
                   (unsigned long long)cr3, (unsigned long long)gva, (unsigned long long)gpa);
            printf("[PTE      ] LeafPTE=0x%016llX | PageSize=%llu | EffFlags=0x%016llX (P=%d W=%d U=%d NX=%d)\n",
                   (unsigned long long)pte, (unsigned long long)pgsz, (unsigned long long)eff,
                   (int)(eff & 1ull), (int)((eff >> 1) & 1ull), (int)((eff >> 2) & 1ull), (int)((eff >> 63) & 1ull));
            return 0;
        }

        if (_stricmp(cmd, "vread") == 0 && argc >= 4) {
            uint64_t cr3  = strtoull(argv[2], NULL, 0);
            uint64_t gva  = strtoull(argv[3], NULL, 0);
            uint64_t len  = (argc >= 5) ? strtoull(argv[4], NULL, 0) : 64ull;
            if (len > 4096ull) len = 4096ull;
            uint8_t buf[4096];
            memset(buf, 0, sizeof(buf));
            uint64_t got = fx_hv_virt_read(cr3, gva, buf, len);
            printf("[VREAD    ] CR3=0x%012llX GVA=0x%016llX -> read %llu/%llu bytes:\n",
                   (unsigned long long)cr3, (unsigned long long)gva, (unsigned long long)got, (unsigned long long)len);
            for (uint64_t off = 0; off < got; off += 16ull) {
                printf("  %016llX: ", (unsigned long long)(gva + off));
                for (uint64_t j = 0; j < 16ull && (off + j) < got; ++j) {
                    printf("%02X ", buf[off + j]);
                }
                printf("\n");
            }
            return 0;
        }

        if (_stricmp(cmd, "cr3-watch") == 0 && argc >= 3) {
            if (_stricmp(argv[2], "poll") == 0) {
                fx_cr3_entry entries[64];
                uint64_t total_u = 0;
                uint32_t n = fx_hv_cr3_poll(entries, 64u, &total_u);
                printf("[CR3 LOG  ] %u entries (total unique=%llu):\n", n, (unsigned long long)total_u);
                for (uint32_t i = 0; i < n; ++i) {
                    printf("  [%02u] CR3=0x%012llX | LastRIP=0x%016llX | Seen=%llu | Core=%u\n",
                           i, (unsigned long long)entries[i].cr3, (unsigned long long)entries[i].last_rip,
                           (unsigned long long)entries[i].seen_count, entries[i].last_core);
                }
            } else {
                int en = (_stricmp(argv[2], "on") == 0 || _stricmp(argv[2], "1") == 0);
                fx_hv_cr3_watch(en);
                uint32_t synced = sync_all_cores();
                printf("[CR3 LOG  ] Watch %s (%u cores synced)\n", en ? "ENABLED" : "DISABLED", synced);
            }
            return 0;
        }

        if (_stricmp(cmd, "bp-poll") == 0) {
            fx_bp_event evs[64];
            uint64_t hits = 0, dropped = 0, mask = 0;
            uint32_t n = fx_hv_bp_poll(evs, 64u, &hits, &dropped, &mask);
            printf("[BP LOG   ] Popped=%u | TotalHits=%llu | Dropped=%llu | ActiveMask=0x%llX\n",
                   n, (unsigned long long)hits, (unsigned long long)dropped, (unsigned long long)mask);
            for (uint32_t i = 0; i < n; ++i) {
                printf("  #%u slot=%u core=%u CR3=0x%012llX RIP=0x%016llX RAX=0x%016llX RCX=0x%016llX\n",
                       evs[i].hit_seq, evs[i].slot, evs[i].core_id,
                       (unsigned long long)evs[i].cr3, (unsigned long long)evs[i].rip,
                       (unsigned long long)evs[i].rax, (unsigned long long)evs[i].rcx);
            }
            return 0;
        }

        if (_stricmp(cmd, "bp-clr") == 0) {
            uint32_t slot = (argc >= 3) ? (uint32_t)strtoul(argv[2], NULL, 0) : 0xFFFFFFFFu;
            uint32_t c = fx_hv_bp_clear(slot);
            uint32_t synced = sync_all_cores();
            printf("[BP CLR   ] Cleared %u slot(s) (%u cores synced)\n", c, synced);
            return 0;
        }

        if (_stricmp(cmd, "auth-lock") == 0 && argc >= 3) {
            uint64_t k = strtoull(argv[2], NULL, 0);
            printf("[AUTH     ] Lock -> %s\n", fx_hv_auth_lock(k) ? "LOCKED" : "FAILED");
            return 0;
        }

        if (_stricmp(cmd, "auth-unlock") == 0 && argc >= 3) {
            uint64_t k = strtoull(argv[2], NULL, 0);
            printf("[AUTH     ] Unlock -> %s\n", fx_hv_auth_unlock(k) ? "UNLOCKED" : "DENIED");
            return 0;
        }

        if (_stricmp(cmd, "sync") == 0) {
            uint32_t synced = sync_all_cores();
            printf("[SYNC     ] Synchronized %u logical core(s)\n", synced);
            return 0;
        }

        if (_stricmp(cmd, "kaslr") == 0 || _stricmp(cmd, "fw-tables") == 0) {
            uint64_t cr3 = 0, lstar = 0, kpcr = 0, idtr = 0;
            uint64_t sm3 = 0, sm2 = 0, ac2 = 0, ac1 = 0;
            fx_hv_get_kernel_state(&cr3, &lstar, &kpcr, &idtr);
            fx_hv_get_fw_tables(&sm3, &sm2, &ac2, &ac1);
            printf("[KASLR    ] Guest Kernel CR3      : 0x%016llX\n", (unsigned long long)cr3);
            printf("[KASLR    ] Guest LSTAR (Syscall) : 0x%016llX (GPA: 0x%012llX)\n",
                   (unsigned long long)lstar, (unsigned long long)fx_hv_gva_to_gpa((const void *)(uintptr_t)lstar));
            printf("[KASLR    ] Guest KPCR (GsBase)   : 0x%016llX\n", (unsigned long long)kpcr);
            printf("[KASLR    ] Guest IDTR Base       : 0x%016llX\n", (unsigned long long)idtr);
            printf("[FIRMWARE ] SMBIOS 3.0 Table GPA  : 0x%016llX\n", (unsigned long long)sm3);
            printf("[FIRMWARE ] SMBIOS 2.x Table GPA  : 0x%016llX\n", (unsigned long long)sm2);
            printf("[FIRMWARE ] ACPI 2.0 RSDP GPA     : 0x%016llX\n", (unsigned long long)ac2);
            printf("[FIRMWARE ] ACPI 1.0 RSDP GPA     : 0x%016llX\n", (unsigned long long)ac1);
            return 0;
        }

        if (_stricmp(cmd, "fan") == 0) {
            const char *mode = (argc >= 3) ? argv[2] : "status";
            int write_ok = 1;
            if (_stricmp(mode, "auto") == 0) {
                write_ok = fx_hv_ec_write(0x2F, 0x80u);
                if (write_ok) printf("[RING -1 EC] ThinkPad Fan set to AUTO (0x80 - BIOS Thermal Control)\n");
            } else if (_stricmp(mode, "full") == 0 || _stricmp(mode, "max") == 0) {
                write_ok = fx_hv_ec_write(0x2F, 0x40u);
                if (write_ok) printf("[RING -1 EC] ThinkPad Fan set to DISENGAGED FULL-BLAST MAX RPM (0x40)\n");
            } else if (_stricmp(mode, "off") == 0) {
                write_ok = fx_hv_ec_write(0x2F, 0x00u);
                if (write_ok) printf("[RING -1 EC] ThinkPad Fan set to OFF (0x00)\n");
            } else if (mode[0] >= '1' && mode[0] <= '7' && mode[1] == '\0') {
                uint8_t lvl = (uint8_t)(mode[0] - '0');
                write_ok = fx_hv_ec_write(0x2F, lvl);
                if (write_ok) printf("[RING -1 EC] ThinkPad Fan set to Manual Level %u (0x%02X)\n", lvl, lvl);
            }
            if (!write_ok) {
                printf("[EC ERROR  ] Embedded Controller write timed out waiting for IBF/OBF.\n");
                return 1;
            }
            uint8_t hfsp = 0xFFu, rpm_lo = 0, rpm_hi = 0, t0 = 0;
            if (fx_hv_ec_read_safe(0x2F, &hfsp) &&
                fx_hv_ec_read_safe(0x84, &rpm_lo) &&
                fx_hv_ec_read_safe(0x85, &rpm_hi) &&
                fx_hv_ec_read_safe(0x78, &t0)) {
                uint16_t rpm = (uint16_t)rpm_lo | ((uint16_t)rpm_hi << 8);
                printf("[RING -1 EC] Reg 0x2F (HFSP) = 0x%02X | Tachometer = %u RPM | EC Temp0 = %u C\n",
                       hfsp, rpm, t0);
            } else {
                printf("[EC ERROR  ] Embedded Controller read timed out waiting for IBF/OBF.\n");
                return 1;
            }
            return 0;
        }

        if (_stricmp(cmd, "hwinfo") == 0) {
            uint32_t thm = fx_hv_smn_read(0x00059800u);
            double tdie  = ((thm >> 21) & 0x7FFu) * 0.125;
            uint64_t hwcr = fx_hv_rdmsr(0xC0010015u);
            uint64_t p0   = fx_hv_rdmsr(0xC0010064u);
            uint32_t fid  = (uint32_t)(p0 & 0xFFu);
            uint32_t did  = (uint32_t)((p0 >> 8) & 0x3Fu);
            uint32_t vid  = (uint32_t)((p0 >> 14) & 0xFFu);
            double mhz    = did ? (200.0 * fid / did) : 0.0;
            double mv     = 1550.0 - (vid * 6.25);
            uint8_t hfsp  = 0xFFu;
            int ec_ok     = fx_hv_ec_read_safe(0x2F, &hfsp);
            uint16_t rpm  = (uint16_t)fx_hv_ec_read(0x84) | ((uint16_t)fx_hv_ec_read(0x85) << 8);
            uint32_t psp_bdf = 0, psp_did = 0;
            uint64_t psp_bar = discover_amd_psp_bar(&psp_bdf, &psp_did);

            printf("[AMD SMN  ] THM_TCON_CUR_TMP (0x59800) : 0x%08X (Silicon Tdie = %.2f C)\n", thm, tdie);
            printf("[AMD MSR  ] MSR_HWCR (0xC0010015)      : 0x%016llX (Turbo Boost: %s)\n",
                   (unsigned long long)hwcr, (hwcr & (1ull << 25)) ? "DISABLED" : "ENABLED");
            printf("[AMD P0   ] MSR_PSTATE0 (0xC0010064)   : 0x%016llX (%.0f MHz @ %.1f mV)\n",
                   (unsigned long long)p0, mhz, mv);
            if (psp_bar) {
                printf("[AMD PSP  ] PCI %02X:%02X.%X (1022:%04X) BAR2 : 0x%012llX (MMIO[0]=0x%016llX)\n",
                       (psp_bdf >> 8), (psp_bdf >> 3) & 0x1Fu, psp_bdf & 7u, psp_did,
                       (unsigned long long)psp_bar, (unsigned long long)fx_hv_phys_read64(psp_bar));
            } else {
                printf("[AMD PSP  ] PCI Class 0x1080 CCP/PSP   : Not enumerated on PCI Bus 0..7\n");
            }
            if (ec_ok) {
                printf("[THINKPAD ] EC Fan Control (0x2F)      : 0x%02X | Fan Speed = %u RPM\n", hfsp, rpm);
            } else {
                printf("[THINKPAD ] EC Ports 0x62/0x66         : Timeout waiting for IBF/OBF\n");
            }
            return 0;
        }
    }

    uint64_t exits = 0, spoofs = 0, info = 0;
    uint64_t sig = fx_hypercall(FX_CMD_PING, 0, 0, 0, &exits, &spoofs, &info);
    uint64_t cpuid_rules = 0, msr_rules = 0, npt_shadows = 0;
    fx_hypercall(FX_CMD_STATS, 0, 0, 0, &cpuid_rules, &msr_rules, &npt_shadows);

    char core0_brand[49];
    read_cpuid_brand(core0_brand);

    printf("[STATUS   ] Ring -1 Hypervisor  : ACTIVE (Magic=0x%08X, Sig=0x%016llX)\n",
           (uint32_t)r[0], (unsigned long long)sig);
    printf("[TELEMETRY] Total #VMEXITs      : %llu (Spoofs served: %llu)\n",
           (unsigned long long)exits, (unsigned long long)spoofs);
    printf("[RULES    ] Active CPUID Rules  : %llu / 64 | MSR Rules: %llu / 32 | NPT 4K Shadows: %llu / 128\n",
           (unsigned long long)cpuid_rules, (unsigned long long)msr_rules, (unsigned long long)npt_shadows);
    printf("[CPUID    ] Live Core 0 Brand   : %s\n", core0_brand);
    print_usage();
    return 0;
}
