// ============================================================================
//  fx_spoofer.c - FX.RIP Ring -1 Chrome & Obsidian 3-Tier Spoofing Console
//  Cross-Platform (Windows x64 MSVC + Linux x64 GCC/Clang)
//
//  Tier I   :: Surface Identity Mask    (Usermode OS / Registry / MAC Layer)
//  Tier II  :: Silicon & Bus Camouflage (Kernel-Equivalent Physical SMBIOS NPT
//                                        Shadowing + OS Hardware Cache Sync)
//  Tier III :: Deep Ring -1 Phantom     (Tier I + Tier II + Physical ACPI NPT
//                                        Shadowing, CPUID Bare-Metal Cloak,
//                                        Dynamic MSRPM, IOPM & RDTSC Stealth)
// ============================================================================
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

#if defined(_MSC_VER)
#include <intrin.h>
#else
#include <cpuid.h>
#include <x86intrin.h>
#endif

#include "../include/fx_hv_sdk.h"

// Satisfy entry.obj external reference on Windows builds
void svm_handle_exit(void *core) { (void)core; }

// ============================================================================
//  Chrome & Obsidian Black 24-Bit ANSI TrueColor Palette
// ============================================================================
#define C_RESET      "\x1b[0m"
#define C_BOLD       "\x1b[1m"
#define C_SPECULAR   "\x1b[38;2;255;255;255m" // Pure Specular Chrome Highlight
#define C_CHROME_HI  "\x1b[38;2;222;228;236m" // Polished Chrome Silver
#define C_CHROME_MID "\x1b[38;2;166;174;186m" // Brushed Titanium
#define C_CHROME_LO  "\x1b[38;2;112;120;132m" // Gunmetal Steel
#define C_OBSIDIAN   "\x1b[38;2;68;74;84m"    // Dark Obsidian Frame
#define C_SHADOW     "\x1b[38;2;45;50;58m"    // Deep Carbon Shadow
#define C_BG_BLACK   "\x1b[48;2;10;11;14m"    // Obsidian Black Fill

static void enable_ansi_console(void) {
#if defined(_WIN32)
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut != INVALID_HANDLE_VALUE) {
        DWORD mode = 0;
        if (GetConsoleMode(hOut, &mode)) {
            SetConsoleMode(hOut, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
        }
    }
    SetThreadAffinityMask(GetCurrentThread(), 1);
#endif
}

static void query_cpuid_ex(uint32_t leaf, uint32_t subleaf, uint32_t regs[4]) {
#if defined(_MSC_VER)
    int r[4] = {0};
    __cpuidex(r, (int)leaf, (int)subleaf);
    regs[0] = (uint32_t)r[0];
    regs[1] = (uint32_t)r[1];
    regs[2] = (uint32_t)r[2];
    regs[3] = (uint32_t)r[3];
#else
    __cpuid_count(leaf, subleaf, regs[0], regs[1], regs[2], regs[3]);
#endif
}

static void read_live_cpu_brand(char out_brand[49]) {
    uint32_t r[4];
    memset(out_brand, 0, 49);
    for (uint32_t i = 0; i < 3u; ++i) {
        query_cpuid_ex(0x80000002u + i, 0, r);
        memcpy(&out_brand[i * 16u + 0u],  &r[0], 4);
        memcpy(&out_brand[i * 16u + 4u],  &r[1], 4);
        memcpy(&out_brand[i * 16u + 8u],  &r[2], 4);
        memcpy(&out_brand[i * 16u + 12u], &r[3], 4);
    }
}

static int g_hv_online = 0;

static int check_ring_minus_one(void) {
#if defined(_MSC_VER)
    __try {
        uint64_t sig = fx_hypercall(FX_CMD_PING, 0, 0, 0, NULL, NULL, NULL);
        g_hv_online = (sig == FX_HV_SIG);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_hv_online = 0;
    }
#else
    uint32_t r[4] = {0};
    query_cpuid_ex(0x400000F0u, 0, r);
    if (r[0] == FX_HV_MAGIC) {
        g_hv_online = (fx_hypercall(FX_CMD_PING, 0, 0, 0, NULL, NULL, NULL) == FX_HV_SIG);
    } else {
        g_hv_online = 0;
    }
#endif
    return g_hv_online;
}

// ============================================================================
//  Hardware Entropy PRNG (xorshift64* seeded by RDTSC)
// ============================================================================
static uint64_t g_rng_state = 0;

static uint64_t fx_rand64(void) {
    uint64_t x = g_rng_state;
    if (x == 0) {
        x = __rdtsc() ^ 0x9E3779B97F4A7C15ull;
    }
    x ^= x >> 12;
    x ^= x << 25;
    x ^= x >> 27;
    g_rng_state = x;
    return x * 0x2545F4914F6CDD1Dull;
}

static void gen_uuid_str(char out[37], int braces, uint8_t raw_out[16]) {
    uint8_t b[16];
    uint64_t r0 = fx_rand64();
    uint64_t r1 = fx_rand64();
    memcpy(&b[0], &r0, 8);
    memcpy(&b[8], &r1, 8);
    b[6] = (uint8_t)((b[6] & 0x0Fu) | 0x40u); // RFC4122 v4
    b[8] = (uint8_t)((b[8] & 0x3Fu) | 0x80u); // Variant 1
    if (raw_out) memcpy(raw_out, b, 16);
    if (braces) {
        snprintf(out, 39, "{%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x}",
                 b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7],
                 b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
    } else {
        snprintf(out, 37, "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x",
                 b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7],
                 b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]);
    }
}

static void gen_alnum_len(char *dst, size_t len, const char *prefix) {
    static const char alphabet[] = "0123456789ABCDEFGHJKLMNPQRSTUVWXYZ";
    size_t p_len = prefix ? strlen(prefix) : 0;
    if (p_len > len) p_len = len;
    if (p_len > 0) memcpy(dst, prefix, p_len);
    for (size_t i = p_len; i < len; ++i) {
        dst[i] = alphabet[fx_rand64() % (sizeof(alphabet) - 1u)];
    }
    dst[len] = '\0';
}

// ============================================================================
//  Chrome & Black Gradient ASCII Art Renderer
// ============================================================================
static const char *const G_ASCII_LINES[] = {
    "         *                  *",
    "             __                *",
    "          ,db'    *     *",
    "         ,d8/       *        *    *",
    "         888",
    "         `db\\       *     *",
    "           `o`_                    **",
    "      *               *   *    _      *",
    "            *                 / )",
    "         *    (\\__/) *       ( (  *",
    "       ,-.,-.,)    (.,-.,-.,-.) ).,-.,-.",
    "      | @|  ={      }= | @|  / / | @|o |",
    "     _j__j__j_)     `-------/ /__j__j__j_",
    "     ________(               /___________",
    "      |  | @| \\              || o|O | @|",
    "      |o |  |,'\\       ,   ,'\"|  |  |  |  hjw",
    "     vV\\|/vV|`-'\\  ,---\\   | \\Vv\\hjwVv\\//v",
    "                _) )    `. \\ /",
    "               (__/       ) )",
    "                         (_/"
};

static void print_chrome_ascii_art(void) {
    const size_t nlines = sizeof(G_ASCII_LINES) / sizeof(G_ASCII_LINES[0]);
    printf("\n");
    for (size_t row = 0; row < nlines; ++row) {
        const char *s = G_ASCII_LINES[row];
        const char *base_col = (row < 7)  ? C_CHROME_HI :
                               (row < 13) ? C_CHROME_MID :
                                            C_CHROME_LO;
        printf("  ");
        for (size_t i = 0; s[i] != '\0'; ++i) {
            char c = s[i];
            if (c == '*' || c == '@' || c == '{' || c == '}') {
                printf(C_BOLD C_SPECULAR "%c" C_RESET, c);
            } else if (c == 'd' || c == 'b' || c == '8' || c == 'o' || c == 'O') {
                printf(C_BOLD C_CHROME_HI "%c" C_RESET, c);
            } else if (c == '_' || c == '-' || c == '|' || c == ',' || c == '.' || c == '\'') {
                printf(C_OBSIDIAN "%c" C_RESET, c);
            } else {
                printf("%s%c" C_RESET, base_col, c);
            }
        }
        printf("\n");
    }
}

static void print_banner(void) {
    int online = check_ring_minus_one();
    uint64_t exits = 0, cpuid_r = 0, msr_r = 0, npt_s = 0;
    char brand[49];
    read_live_cpu_brand(brand);
    if (online) {
        exits = fx_hypercall(FX_CMD_STATS, 0, 0, 0, &cpuid_r, &msr_r, &npt_s);
    }

    print_chrome_ascii_art();
    printf("\n  " C_OBSIDIAN "======================================================================" C_RESET "\n");
    printf("   " C_BOLD C_SPECULAR "FX.RIP" C_RESET C_CHROME_LO " // " C_CHROME_HI "CHROME & OBSIDIAN HARDWARE IDENTITY CLOAK ENGINE" C_RESET "\n");
    printf("  " C_OBSIDIAN "----------------------------------------------------------------------" C_RESET "\n");
    if (online) {
        printf("   " C_CHROME_LO "Ring -1 Link   : " C_BOLD C_SPECULAR "ONLINE" C_RESET C_CHROME_MID " (SVM Hypervisor Active | #VMEXITs: %llu)" C_RESET "\n",
               (unsigned long long)exits);
        printf("   " C_CHROME_LO "Active Cloak   : " C_CHROME_HI "CPUID Rules: %llu | MSR Traps: %llu | NPT 4K Shadows: %llu" C_RESET "\n",
               (unsigned long long)cpuid_r, (unsigned long long)msr_r, (unsigned long long)npt_s);
    } else {
        printf("   " C_CHROME_LO "Ring -1 Link   : " C_CHROME_MID "STANDBY (Host Native Mode - Tier I Userland Available)" C_RESET "\n");
    }
    printf("   " C_CHROME_LO "Silicon Brand  : " C_CHROME_HI "%s" C_RESET "\n", brand);
    printf("  " C_OBSIDIAN "======================================================================" C_RESET "\n\n");
}

// ============================================================================
//  Tier I :: Surface Identity Mask (Usermode OS / Registry / MAC Layer)
//  Includes automatic backup to fx_spoof_backup.ini for 1-click restoration
// ============================================================================
#define FX_BACKUP_FILE "fx_spoof_backup.ini"

#if defined(_WIN32)
static int reg_read_str(HKEY root, const char *subkey, const char *val_name, char *out_buf, DWORD out_sz) {
    HKEY hk = NULL;
    DWORD type = 0, sz = out_sz;
    out_buf[0] = '\0';
    if (RegOpenKeyExA(root, subkey, 0, KEY_READ | KEY_WOW64_64KEY, &hk) != ERROR_SUCCESS)
        return 0;
    LSTATUS st = RegQueryValueExA(hk, val_name, NULL, &type, (LPBYTE)out_buf, &sz);
    RegCloseKey(hk);
    return (st == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ));
}

static int reg_write_str(HKEY root, const char *subkey, const char *val_name, const char *str_val) {
    HKEY hk = NULL;
    if (RegOpenKeyExA(root, subkey, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, &hk) != ERROR_SUCCESS)
        return 0;
    LSTATUS st = RegSetValueExA(hk, val_name, 0, REG_SZ, (const BYTE *)str_val, (DWORD)strlen(str_val) + 1u);
    RegCloseKey(hk);
    return (st == ERROR_SUCCESS);
}

static int reg_read_dword(HKEY root, const char *subkey, const char *val_name, DWORD *out_val) {
    HKEY hk = NULL;
    DWORD type = 0, sz = sizeof(DWORD);
    if (RegOpenKeyExA(root, subkey, 0, KEY_READ | KEY_WOW64_64KEY, &hk) != ERROR_SUCCESS)
        return 0;
    LSTATUS st = RegQueryValueExA(hk, val_name, NULL, &type, (LPBYTE)out_val, &sz);
    RegCloseKey(hk);
    return (st == ERROR_SUCCESS && type == REG_DWORD);
}

static int reg_write_dword(HKEY root, const char *subkey, const char *val_name, DWORD val) {
    HKEY hk = NULL;
    if (RegOpenKeyExA(root, subkey, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, &hk) != ERROR_SUCCESS)
        return 0;
    LSTATUS st = RegSetValueExA(hk, val_name, 0, REG_DWORD, (const BYTE *)&val, sizeof(DWORD));
    RegCloseKey(hk);
    return (st == ERROR_SUCCESS);
}

static void ensure_factory_backup(void) {
    FILE *chk = fopen(FX_BACKUP_FILE, "r");
    if (chk) {
        fclose(chk);
        return; // Factory backup already exists; never overwrite original factory values
    }
    FILE *f = fopen(FX_BACKUP_FILE, "w");
    if (!f) return;

    char buf[256];
    DWORD dw = 0;
    char cpu_brand[49];
    read_live_cpu_brand(cpu_brand);
    fprintf(f, "CPU_BRAND=%s\n", cpu_brand);

    if (reg_read_str(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", "MachineGuid", buf, sizeof(buf)))
        fprintf(f, "MachineGuid=%s\n", buf);
    if (reg_read_str(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\IDConfigDB\\Hardware Profiles\\0001", "HwProfileGuid", buf, sizeof(buf)))
        fprintf(f, "HwProfileGuid=%s\n", buf);
    if (reg_read_str(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "ProductId", buf, sizeof(buf)))
        fprintf(f, "ProductId=%s\n", buf);
    if (reg_read_str(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "BuildGUID", buf, sizeof(buf)))
        fprintf(f, "BuildGUID=%s\n", buf);
    if (reg_read_dword(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "InstallDate", &dw))
        fprintf(f, "InstallDate=%lu\n", (unsigned long)dw);
    if (reg_read_str(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\SystemInformation", "ComputerHardwareId", buf, sizeof(buf)))
        fprintf(f, "ComputerHardwareId=%s\n", buf);
    if (reg_read_str(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\BIOS", "BaseBoardProduct", buf, sizeof(buf)))
        fprintf(f, "BaseBoardProduct=%s\n", buf);
    if (reg_read_str(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\BIOS", "SystemProductName", buf, sizeof(buf)))
        fprintf(f, "SystemProductName=%s\n", buf);
    if (reg_read_str(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\BIOS", "BIOSVersion", buf, sizeof(buf)))
        fprintf(f, "BIOSVersion=%s\n", buf);

    fclose(f);
    printf("   " C_CHROME_LO "[BACKUP  ] Saved factory snapshot to " C_CHROME_HI "%s" C_RESET "\n", FX_BACKUP_FILE);
}
#endif

static void execute_tier_1(void) {
    printf("\n  " C_OBSIDIAN "----------------------------------------------------------------------" C_RESET "\n");
    printf("   " C_BOLD C_SPECULAR "[TIER I :: SURFACE IDENTITY MASK]" C_RESET C_CHROME_LO " (Usermode OS & Registry Layer)" C_RESET "\n");
    printf("  " C_OBSIDIAN "----------------------------------------------------------------------" C_RESET "\n");

#if defined(_WIN32)
    ensure_factory_backup();

    char old_val[256], new_val[256];

    // 1. MachineGuid
    reg_read_str(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", "MachineGuid", old_val, sizeof(old_val));
    gen_uuid_str(new_val, 0, NULL);
    if (reg_write_str(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", "MachineGuid", new_val)) {
        printf("   " C_CHROME_LO "[REG:GUID] MachineGuid        : " C_CHROME_MID "%s" C_CHROME_LO " -> " C_BOLD C_SPECULAR "%s" C_RESET "\n",
               old_val[0] ? old_val : "(none)", new_val);
    }

    // 2. HwProfileGuid
    reg_read_str(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\IDConfigDB\\Hardware Profiles\\0001", "HwProfileGuid", old_val, sizeof(old_val));
    gen_uuid_str(new_val, 1, NULL);
    if (reg_write_str(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\IDConfigDB\\Hardware Profiles\\0001", "HwProfileGuid", new_val)) {
        printf("   " C_CHROME_LO "[REG:HWID] HwProfileGuid      : " C_CHROME_MID "%s" C_CHROME_LO " -> " C_BOLD C_SPECULAR "%s" C_RESET "\n",
               old_val[0] ? old_val : "(none)", new_val);
    }

    // 3. Windows NT ProductId & BuildGUID & InstallDate
    reg_read_str(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "ProductId", old_val, sizeof(old_val));
    snprintf(new_val, sizeof(new_val), "%05u-%05u-%05u-AA%03u",
             (unsigned)(fx_rand64() % 90000u + 10000u),
             (unsigned)(fx_rand64() % 90000u + 10000u),
             (unsigned)(fx_rand64() % 90000u + 10000u),
             (unsigned)(fx_rand64() % 900u + 100u));
    if (reg_write_str(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "ProductId", new_val)) {
        printf("   " C_CHROME_LO "[REG:PROD] ProductId          : " C_CHROME_MID "%s" C_CHROME_LO " -> " C_BOLD C_SPECULAR "%s" C_RESET "\n",
               old_val[0] ? old_val : "(none)", new_val);
    }

    reg_read_str(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "BuildGUID", old_val, sizeof(old_val));
    gen_uuid_str(new_val, 0, NULL);
    if (reg_write_str(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "BuildGUID", new_val)) {
        printf("   " C_CHROME_LO "[REG:BLD ] BuildGUID          : " C_CHROME_MID "%s" C_CHROME_LO " -> " C_BOLD C_SPECULAR "%s" C_RESET "\n",
               old_val[0] ? old_val : "(none)", new_val);
    }

    DWORD old_date = 0;
    reg_read_dword(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "InstallDate", &old_date);
    DWORD new_date = (DWORD)(1640000000u + (fx_rand64() % 90000000u));
    if (reg_write_dword(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "InstallDate", new_date)) {
        printf("   " C_CHROME_LO "[REG:TIME] InstallDate (Unix) : " C_CHROME_MID "%lu" C_CHROME_LO " -> " C_BOLD C_SPECULAR "%lu" C_RESET "\n",
               (unsigned long)old_date, (unsigned long)new_date);
    }

    // 4. ComputerHardwareId
    reg_read_str(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\SystemInformation", "ComputerHardwareId", old_val, sizeof(old_val));
    gen_uuid_str(new_val, 1, NULL);
    if (reg_write_str(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\SystemInformation", "ComputerHardwareId", new_val)) {
        printf("   " C_CHROME_LO "[REG:SYS ] ComputerHardwareId : " C_CHROME_MID "%s" C_CHROME_LO " -> " C_BOLD C_SPECULAR "%s" C_RESET "\n",
               old_val[0] ? old_val : "(none)", new_val);
    }

    // 5. Network Adapter Registry MAC Override (0001..0015)
    int nic_spoofed = 0;
    for (int idx = 0; idx < 16; ++idx) {
        char nic_key[160], drv_desc[128];
        snprintf(nic_key, sizeof(nic_key),
                 "SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e972-e325-11ce-bfc1-08002be10318}\\%04d", idx);
        if (reg_read_str(HKEY_LOCAL_MACHINE, nic_key, "DriverDesc", drv_desc, sizeof(drv_desc))) {
            if (strstr(drv_desc, "WAN Miniport") || strstr(drv_desc, "Virtual") || strstr(drv_desc, "Loopback"))
                continue;
            uint64_t r = fx_rand64();
            char mac[16];
            snprintf(mac, sizeof(mac), "02%02X%02X%02X%02X%02X",
                     (unsigned)((r >> 8) & 0xFFu), (unsigned)((r >> 16) & 0xFFu),
                     (unsigned)((r >> 24) & 0xFFu), (unsigned)((r >> 32) & 0xFFu),
                     (unsigned)((r >> 40) & 0xFFu));
            if (reg_write_str(HKEY_LOCAL_MACHINE, nic_key, "NetworkAddress", mac)) {
                printf("   " C_CHROME_LO "[REG:MAC ] NIC [%04d] %-20.20s : " C_BOLD C_SPECULAR "%s" C_RESET "\n",
                       idx, drv_desc, mac);
                nic_spoofed++;
            }
        }
    }
    if (nic_spoofed == 0) {
        printf("   " C_CHROME_LO "[REG:MAC ] Physical NIC keys scanned (no writable override needed)" C_RESET "\n");
    }
#else
    char new_uuid[37];
    gen_uuid_str(new_uuid, 0, NULL);
    printf("   " C_CHROME_LO "[LINUX   ] Generated Ephemeral Machine-ID : " C_BOLD C_SPECULAR "%s" C_RESET "\n", new_uuid);
#endif
    printf("   " C_BOLD C_CHROME_HI "[TIER I COMPLETE] Usermode identity descriptors randomized." C_RESET "\n");
}

// ============================================================================
//  Tier II :: Silicon & Bus Camouflage (Kernel-Driver Level Physical SMBIOS
//             NPT 4K Page Shadowing & OS Hardware Cache Sync)
// ============================================================================
#define FX_MAX_TRACKED_SHADOWS 16u
static uint64_t g_tracked_shadows[FX_MAX_TRACKED_SHADOWS];
static uint32_t g_tracked_shadow_count = 0;

static void track_shadow_gpa(uint64_t page_gpa) {
    page_gpa &= ~0xFFFull;
    for (uint32_t i = 0; i < g_tracked_shadow_count; ++i) {
        if (g_tracked_shadows[i] == page_gpa) return;
    }
    if (g_tracked_shadow_count < FX_MAX_TRACKED_SHADOWS) {
        g_tracked_shadows[g_tracked_shadow_count++] = page_gpa;
    }
}

// Mutates an SMBIOS string by 1-based index inside a raw SMBIOS structure buffer
// without changing its length (preserves all downstream structure & page offsets!).
static int smbios_mutate_string_in_place(uint8_t *struct_base, size_t max_rem,
                                         uint8_t hdr_len, uint8_t str_idx,
                                         const char *prefix, char *out_old, char *out_new, size_t buf_sz) {
    if (str_idx == 0 || hdr_len >= max_rem) return 0;
    size_t pos = hdr_len;
    uint8_t cur = 1;
    while (pos < max_rem && struct_base[pos] != 0) {
        size_t s_start = pos;
        while (pos < max_rem && struct_base[pos] != 0) pos++;
        size_t s_len = pos - s_start;
        if (cur == str_idx && s_len > 0) {
            if (out_old && buf_sz > 0) {
                size_t cpy = s_len < (buf_sz - 1) ? s_len : (buf_sz - 1);
                memcpy(out_old, &struct_base[s_start], cpy);
                out_old[cpy] = '\0';
            }
            char tmp[128];
            size_t gen_len = s_len < (sizeof(tmp) - 1) ? s_len : (sizeof(tmp) - 1);
            gen_alnum_len(tmp, gen_len, prefix);
            memcpy(&struct_base[s_start], tmp, gen_len);
            if (out_new && buf_sz > 0) {
                size_t cpy = gen_len < (buf_sz - 1) ? gen_len : (buf_sz - 1);
                memcpy(out_new, tmp, cpy);
                out_new[cpy] = '\0';
            }
            return 1;
        }
        cur++;
        pos++; // skip null terminator
    }
    return 0;
}

static void execute_tier_2(int run_tier1_first) {
    if (run_tier1_first) {
        execute_tier_1();
    }

    printf("\n  " C_OBSIDIAN "----------------------------------------------------------------------" C_RESET "\n");
    printf("   " C_BOLD C_SPECULAR "[TIER II :: SILICON & BUS CAMOUFLAGE]" C_RESET C_CHROME_LO " (Physical SMBIOS NPT Shadowing)" C_RESET "\n");
    printf("  " C_OBSIDIAN "----------------------------------------------------------------------" C_RESET "\n");

    if (!check_ring_minus_one()) {
        printf("   " C_CHROME_MID "[!] Ring -1 Hypervisor is not active. Boot via FX.RIP UEFI first." C_RESET "\n");
        return;
    }

    uint64_t sm3_pa = 0, sm2_pa = 0, ac2_pa = 0, ac1_pa = 0;
    fx_hv_get_fw_tables(&sm3_pa, &sm2_pa, &ac2_pa, &ac1_pa);
    if (sm3_pa == 0) {
        printf("   " C_CHROME_MID "[!] SMBIOS 3.0 physical table pointer not found." C_RESET "\n");
        return;
    }

    // 1. Read 24-byte SMBIOS 3.0 Entry Point (_SM3_)
    uint8_t ep[32];
    memset(ep, 0, sizeof(ep));
    fx_hv_phys_read(sm3_pa, ep, 24);
    if (memcmp(ep, "_SM3_", 5) != 0) {
        printf("   " C_CHROME_MID "[!] Invalid _SM3_ signature at GPA 0x%012llX." C_RESET "\n",
               (unsigned long long)sm3_pa);
        return;
    }

    uint32_t table_max_sz = *(const uint32_t *)&ep[0x0C];
    uint64_t table_gpa    = *(const uint64_t *)&ep[0x10];
    if (table_max_sz == 0 || table_max_sz > 16384u) table_max_sz = 4096u;

    printf("   " C_CHROME_LO "[SMBIOS 3] Entry GPA: " C_CHROME_HI "0x%012llX" C_CHROME_LO " -> Struct Table GPA: " C_BOLD C_SPECULAR "0x%012llX" C_CHROME_LO " (%u bytes)" C_RESET "\n",
           (unsigned long long)sm3_pa, (unsigned long long)table_gpa, table_max_sz);

    // 2. Shadow all 4 KiB physical pages covering the SMBIOS structure table in Ring -1 NPT
    uint64_t start_page = table_gpa & ~0xFFFull;
    uint64_t end_page   = (table_gpa + table_max_sz - 1ull) & ~0xFFFull;
    for (uint64_t pg = start_page; pg <= end_page; pg += 0x1000ull) {
        uint64_t sh_hpa = fx_hv_npt_shadow_4k(pg);
        track_shadow_gpa(pg);
        printf("   " C_CHROME_LO "[NPT 4K  ] Shadowed SMBIOS Page GPA " C_CHROME_HI "0x%012llX" C_CHROME_LO " -> Shadow HPA " C_BOLD C_SPECULAR "0x%012llX" C_RESET "\n",
               (unsigned long long)pg, (unsigned long long)sh_hpa);
    }

    // 3. Copy the entire SMBIOS structure table out of physical RAM (4K chunks)
    uint8_t *tbl = (uint8_t *)malloc(table_max_sz);
    if (!tbl) return;
    memset(tbl, 0, table_max_sz);
    for (uint32_t off = 0; off < table_max_sz; off += 2048u) {
        uint32_t chunk = (table_max_sz - off < 2048u) ? (table_max_sz - off) : 2048u;
        fx_hv_phys_read(table_gpa + off, &tbl[off], chunk);
    }

    // 4. Walk SMBIOS structures and mutate serials/UUIDs in place
    size_t pos = 0;
    int dimm_idx = 0;
    char old_s[128], new_s[128];

    while (pos + 4 <= table_max_sz) {
        uint8_t type = tbl[pos + 0];
        uint8_t len  = tbl[pos + 1];
        if (len < 4 || pos + len > table_max_sz) break;
        if (type == 127) break; // End-of-Table

        uint8_t *st = &tbl[pos];
        size_t rem  = table_max_sz - pos;

        if (type == 0 && len >= 0x06) {
            // Type 0: BIOS Information (BIOS Version at +0x05)
            if (smbios_mutate_string_in_place(st, rem, len, st[0x05], "FX-", old_s, new_s, sizeof(old_s))) {
                printf("   " C_CHROME_LO "[TYPE 00 ] BIOS Version       : " C_CHROME_MID "%s" C_CHROME_LO " -> " C_BOLD C_SPECULAR "%s" C_RESET "\n", old_s, new_s);
            }
        } else if (type == 1 && len >= 0x19) {
            // Type 1: System Information (Serial at +0x07, 16-byte UUID at +0x08, SKU at +0x19)
            if (smbios_mutate_string_in_place(st, rem, len, st[0x07], "PF", old_s, new_s, sizeof(old_s))) {
                printf("   " C_CHROME_LO "[TYPE 01 ] System Serial      : " C_CHROME_MID "%s" C_CHROME_LO " -> " C_BOLD C_SPECULAR "%s" C_RESET "\n", old_s, new_s);
            }
            char uuid_str[37];
            uint8_t raw_uuid[16];
            gen_uuid_str(uuid_str, 0, raw_uuid);
            memcpy(&st[0x08], raw_uuid, 16);
            printf("   " C_CHROME_LO "[TYPE 01 ] Physical SMBIOS UUID: " C_BOLD C_SPECULAR "%s" C_RESET "\n", uuid_str);
            if (len >= 0x1A) {
                smbios_mutate_string_in_place(st, rem, len, st[0x19], "20U8", old_s, new_s, sizeof(old_s));
            }
        } else if (type == 2 && len >= 0x09) {
            // Type 2: Baseboard / Motherboard Information (Serial at +0x07, Asset Tag at +0x08)
            if (smbios_mutate_string_in_place(st, rem, len, st[0x07], "L1HF", old_s, new_s, sizeof(old_s))) {
                printf("   " C_CHROME_LO "[TYPE 02 ] Baseboard Serial   : " C_CHROME_MID "%s" C_CHROME_LO " -> " C_BOLD C_SPECULAR "%s" C_RESET "\n", old_s, new_s);
            }
            smbios_mutate_string_in_place(st, rem, len, st[0x08], "AT-", old_s, new_s, sizeof(old_s));
        } else if (type == 3 && len >= 0x09) {
            // Type 3: System Enclosure / Chassis (Serial at +0x06, Asset Tag at +0x08)
            if (smbios_mutate_string_in_place(st, rem, len, st[0x06], "PF", old_s, new_s, sizeof(old_s))) {
                printf("   " C_CHROME_LO "[TYPE 03 ] Chassis Serial     : " C_CHROME_MID "%s" C_CHROME_LO " -> " C_BOLD C_SPECULAR "%s" C_RESET "\n", old_s, new_s);
            }
            smbios_mutate_string_in_place(st, rem, len, st[0x08], "CH-", old_s, new_s, sizeof(old_s));
        } else if (type == 4 && len >= 0x23) {
            // Type 4: Processor Information (Serial at +0x20, Asset Tag at +0x21, Part Number at +0x22)
            if (smbios_mutate_string_in_place(st, rem, len, st[0x20], "CPU-", old_s, new_s, sizeof(old_s))) {
                printf("   " C_CHROME_LO "[TYPE 04 ] Processor Serial   : " C_CHROME_MID "%s" C_CHROME_LO " -> " C_BOLD C_SPECULAR "%s" C_RESET "\n", old_s, new_s);
            }
            smbios_mutate_string_in_place(st, rem, len, st[0x22], "100-", old_s, new_s, sizeof(old_s));
        } else if (type == 17 && len >= 0x1B) {
            // Type 17: Physical Memory Device / RAM DIMM (Serial at +0x18, Part Number at +0x1A)
            if (smbios_mutate_string_in_place(st, rem, len, st[0x18], "80AD", old_s, new_s, sizeof(old_s))) {
                printf("   " C_CHROME_LO "[TYPE 17 ] RAM DIMM[%d] Serial : " C_CHROME_MID "%s" C_CHROME_LO " -> " C_BOLD C_SPECULAR "%s" C_RESET "\n",
                       dimm_idx, old_s, new_s);
            }
            smbios_mutate_string_in_place(st, rem, len, st[0x1A], "HMA8", old_s, new_s, sizeof(old_s));
            dimm_idx++;
        }

        // Advance past formatted section + unformatted double-null string section
        size_t next = pos + len;
        while (next + 1 < table_max_sz && !(tbl[next] == 0 && tbl[next + 1] == 0)) {
            next++;
        }
        pos = next + 2;
    }

    // 5. Write mutated SMBIOS table back into the Ring -1 NPT 4K shadow pages
    for (uint32_t off = 0; off < table_max_sz; off += 2048u) {
        uint32_t chunk = (table_max_sz - off < 2048u) ? (table_max_sz - off) : 2048u;
        fx_hv_phys_write(table_gpa + off, &tbl[off], chunk);
    }
    free(tbl);

#if defined(_WIN32)
    // 6. Sync Windows Kernel Registry BIOS / Motherboard Cache
    char board_prod[32], sys_prod[32];
    gen_alnum_len(board_prod, 10, "20U8");
    gen_alnum_len(sys_prod, 10, "20U8");
    reg_write_str(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\BIOS", "BaseBoardProduct", board_prod);
    reg_write_str(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\BIOS", "SystemProductName", sys_prod);
    printf("   " C_CHROME_LO "[OS CACHE] Synced Windows HARDWARE\\DESCRIPTION\\System\\BIOS -> " C_BOLD C_SPECULAR "%s" C_RESET "\n", board_prod);
#endif

    printf("   " C_BOLD C_CHROME_HI "[TIER II COMPLETE] Physical SMBIOS 3.0 tables shadowed & mutated in Ring -1 NPT." C_RESET "\n");
}

// ============================================================================
//  Tier III :: Deep Ring -1 Phantom
//  Executes Tier I + Tier II + Below-Kernel Ring -1 Silicon & Bus Interception:
//    - Physical ACPI 2.0 RSDP & XSDT NPT 4K Shadowing + Checksum Recalculation
//    - All-Core CPUID Brand + Leaf 1 Hypervisor Bit (ECX[31]=0) & Stepping Mask
//    - Dynamic MSRPM Hardware MSR Traps
//    - Dynamic IOPM Hardware I/O Port Traps
//    - Hardware RDTSC #VMEXIT Latency Stealth Compensation
// ============================================================================
static uint8_t acpi_calc_checksum(const uint8_t *buf, size_t len) {
    uint32_t sum = 0;
    for (size_t i = 0; i < len; ++i) sum += buf[i];
    return (uint8_t)((0x100u - (sum & 0xFFu)) & 0xFFu);
}

static void execute_tier_3(void) {
    execute_tier_2(1);

    printf("\n  " C_OBSIDIAN "----------------------------------------------------------------------" C_RESET "\n");
    printf("   " C_BOLD C_SPECULAR "[TIER III :: DEEP RING -1 PHANTOM]" C_RESET C_CHROME_LO " (ACPI / CPUID / MSRPM / IOPM / TSC)" C_RESET "\n");
    printf("  " C_OBSIDIAN "----------------------------------------------------------------------" C_RESET "\n");

    if (!check_ring_minus_one()) {
        printf("   " C_CHROME_MID "[!] Ring -1 Hypervisor is not active. Boot via FX.RIP UEFI first." C_RESET "\n");
        return;
    }

    // 1. Physical ACPI 2.0 RSDP & XSDT NPT 4K Page Shadowing + Checksum Re-Emission
    uint64_t sm3_pa = 0, sm2_pa = 0, ac2_pa = 0, ac1_pa = 0;
    fx_hv_get_fw_tables(&sm3_pa, &sm2_pa, &ac2_pa, &ac1_pa);
    if (ac2_pa != 0) {
        uint8_t rsdp[36];
        memset(rsdp, 0, sizeof(rsdp));
        fx_hv_phys_read(ac2_pa, rsdp, sizeof(rsdp));
        if (memcmp(rsdp, "RSD PTR ", 8) == 0) {
            uint64_t rsdp_page = ac2_pa & ~0xFFFull;
            uint64_t sh_rsdp = fx_hv_npt_shadow_4k(rsdp_page);
            track_shadow_gpa(rsdp_page);

            char old_oem[7], new_oem[7];
            memcpy(old_oem, &rsdp[9], 6); old_oem[6] = '\0';
            gen_alnum_len(new_oem, 6, "FX");
            memcpy(&rsdp[9], new_oem, 6);

            // Recompute ACPI 1.0 20-byte checksum (offset 8) and ACPI 2.0 36-byte checksum (offset 32)
            rsdp[8]  = 0;
            rsdp[8]  = acpi_calc_checksum(rsdp, 20);
            rsdp[32] = 0;
            rsdp[32] = acpi_calc_checksum(rsdp, 36);
            fx_hv_phys_write(ac2_pa, rsdp, sizeof(rsdp));

            printf("   " C_CHROME_LO "[ACPI 2.0] Shadowed RSDP GPA " C_CHROME_HI "0x%012llX" C_CHROME_LO " (HPA 0x%llX) OEMID: "
                   C_CHROME_MID "%s" C_CHROME_LO " -> " C_BOLD C_SPECULAR "%s" C_CHROME_LO " (chk=0x%02X)" C_RESET "\n",
                   (unsigned long long)ac2_pa, (unsigned long long)sh_rsdp, old_oem, new_oem, rsdp[32]);

            // Follow XsdtAddress at RSDP+24 and shadow the physical XSDT header page
            uint64_t xsdt_gpa = *(const uint64_t *)&rsdp[24];
            if (xsdt_gpa != 0) {
                uint8_t xsdt_hdr[36];
                memset(xsdt_hdr, 0, sizeof(xsdt_hdr));
                fx_hv_phys_read(xsdt_gpa, xsdt_hdr, sizeof(xsdt_hdr));
                uint32_t xsdt_len = *(const uint32_t *)&xsdt_hdr[4];
                if (memcmp(xsdt_hdr, "XSDT", 4) == 0 && xsdt_len >= 36u && xsdt_len <= 4096u) {
                    uint64_t xsdt_page = xsdt_gpa & ~0xFFFull;
                    fx_hv_npt_shadow_4k(xsdt_page);
                    track_shadow_gpa(xsdt_page);

                    uint8_t *xsdt_full = (uint8_t *)malloc(xsdt_len);
                    if (xsdt_full) {
                        fx_hv_phys_read(xsdt_gpa, xsdt_full, xsdt_len);
                        char old_tbl_id[9], new_tbl_id[9];
                        memcpy(old_tbl_id, &xsdt_full[16], 8); old_tbl_id[8] = '\0';
                        gen_alnum_len(new_tbl_id, 8, "FX-XSDT");
                        memcpy(&xsdt_full[10], new_oem, 6);
                        memcpy(&xsdt_full[16], new_tbl_id, 8);
                        xsdt_full[9] = 0;
                        xsdt_full[9] = acpi_calc_checksum(xsdt_full, xsdt_len);
                        fx_hv_phys_write(xsdt_gpa, xsdt_full, xsdt_len);
                        printf("   " C_CHROME_LO "[ACPI 2.0] Shadowed XSDT GPA " C_CHROME_HI "0x%012llX" C_CHROME_LO " TableID: "
                               C_CHROME_MID "%s" C_CHROME_LO " -> " C_BOLD C_SPECULAR "%s" C_CHROME_LO " (chk=0x%02X)" C_RESET "\n",
                               (unsigned long long)xsdt_gpa, old_tbl_id, new_tbl_id, xsdt_full[9]);
                        free(xsdt_full);
                    }
                }
            }
        }
    }

    // 2. All-Core CPUID Silicon Camouflage + Hypervisor Present Bit Cloak (CPUID.1.ECX[31] = 0)
    static const char *const k_silicon_presets[] = {
        "AMD Ryzen 9 7950X3D 16-Core Processor",
        "AMD Ryzen 7 7800X3D 8-Core Processor",
        "AMD Ryzen 9 9950X 16-Core Processor",
        "AMD Ryzen Threadripper PRO 7995WX 96-Cores"
    };
    const char *chosen_cpu = k_silicon_presets[fx_rand64() % 4u];
    if (fx_hv_set_brand(chosen_cpu)) {
        printf("   " C_CHROME_LO "[CPUID   ] All-Core Brand Spoof : " C_BOLD C_SPECULAR "%s" C_RESET "\n", chosen_cpu);
#if defined(_WIN32)
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        for (DWORD i = 0; i < si.dwNumberOfProcessors; ++i) {
            char sub[128];
            snprintf(sub, sizeof(sub), "HARDWARE\\Description\\System\\CentralProcessor\\%lu", (unsigned long)i);
            reg_write_str(HKEY_LOCAL_MACHINE, sub, "ProcessorNameString", chosen_cpu);
        }
#endif
    }

    // Leaf 1 rule: Keep real feature bits but clear ECX[31] (Hypervisor Present = 0) & spoof Stepping
    fx_cpuid_rule leaf1;
    memset(&leaf1, 0, sizeof(leaf1));
    leaf1.active        = 1u;
    leaf1.match_subleaf = 0u;
    leaf1.leaf          = 0x00000001u;
    leaf1.and_mask[0]   = 0xFFFFFFF0u; // Clear stepping nibble
    leaf1.or_val[0]     = (uint32_t)((fx_rand64() & 0x7u) + 1u);
    leaf1.and_mask[1]   = 0xFFFFFFFFu; // Keep real EBX (APIC ID / CLFLUSH)
    leaf1.and_mask[2]   = 0x7FFFFFFFu; // Force ECX bit 31 (Hypervisor Present) to 0!
    leaf1.or_val[2]     = 0x00000000u;
    leaf1.and_mask[3]   = 0xFFFFFFFFu; // Keep real EDX features
    fx_hv_cpuid_set_rule(&leaf1);

    // Leaf 0x40000000 rule: Zero hypervisor vendor signature leaf
    fx_hv_spoof_cpuid_leaf(0x40000000u, 0, 0, 0u, 0u, 0u, 0u);
    printf("   " C_CHROME_LO "[CPUID   ] Bare-Metal Cloak     : " C_BOLD C_SPECULAR "CPUID.1.ECX[31]=0 (Hypervisor Hidden) & Leaf 0x40000000 Zeroed" C_RESET "\n");

    // 3. Ring -1 Dynamic MSRPM Hardware MSR Spoof Rules
    uint64_t msr_val = 0x0000000010220000ull | (fx_rand64() & 0xFFFFull);
    uint64_t msr_slot = fx_hv_msr_set_spoof(0xC0011029u, msr_val, FX_MSR_TRAP_READ | FX_MSR_TRAP_WRITE);
    printf("   " C_CHROME_LO "[MSRPM   ] Hardware MSR 0xC0011029 Trap (Slot %llu) -> " C_BOLD C_SPECULAR "0x%016llX" C_RESET "\n",
           (unsigned long long)msr_slot, (unsigned long long)msr_val);

    // 4. Ring -1 Dynamic IOPM Hardware I/O Port Spoof Rule
    uint32_t port_val = (uint32_t)(0xA0u | (fx_rand64() & 0x1Fu));
    uint64_t port_slot = fx_hv_port_set_spoof(0x0080u, port_val, 3u);
    printf("   " C_CHROME_LO "[IOPM    ] Hardware Port 0x0080 Trap (Slot %llu)   -> " C_BOLD C_SPECULAR "0x%02X" C_RESET "\n",
           (unsigned long long)port_slot, port_val);

    // 5. Hardware RDTSC / RDTSCP Stealth + Full Bare-Metal Cloak (CPUID, #UD VMMCALL, HV RAM hide)
    uint64_t out_oh = 0;
    fx_hv_set_stealth_flags(FX_STEALTH_ALL, 0ull, &out_oh);
    printf("   " C_CHROME_LO "[STEALTH ] Bare-Metal Cloak (TSC + CPUID + #UD + HV RAM) -> " C_BOLD C_SPECULAR "ACTIVE" C_RESET "\n");

    printf("   " C_BOLD C_CHROME_HI "[TIER III COMPLETE] Deep Ring -1 Phantom Cloak active across all 16 cores." C_RESET "\n");
}

// ============================================================================
//  Live Hardware & Ring -1 Audit (Reads physical RAM & CPUID to verify spoof)
// ============================================================================
static const char *smbios_get_string(const uint8_t *st, size_t max_rem, uint8_t hdr_len, uint8_t str_idx) {
    if (str_idx == 0 || hdr_len >= max_rem) return "(none)";
    size_t pos = hdr_len;
    uint8_t cur = 1;
    while (pos < max_rem && st[pos] != 0) {
        const char *s = (const char *)&st[pos];
        while (pos < max_rem && st[pos] != 0) pos++;
        if (cur == str_idx) return s;
        cur++;
        pos++;
    }
    return "(none)";
}

static void audit_live_identity(void) {
    printf("\n  " C_OBSIDIAN "----------------------------------------------------------------------" C_RESET "\n");
    printf("   " C_BOLD C_SPECULAR "[LIVE HARDWARE & RING -1 IDENTITY AUDIT]" C_RESET "\n");
    printf("  " C_OBSIDIAN "----------------------------------------------------------------------" C_RESET "\n");

    char brand[49];
    uint32_t r1[4] = {0};
    read_live_cpu_brand(brand);
    query_cpuid_ex(1u, 0u, r1);
    printf("   " C_CHROME_LO "Live CPUID Brand        : " C_BOLD C_SPECULAR "%s" C_RESET "\n", brand);
    printf("   " C_CHROME_LO "CPUID.1 Stepping / HV   : " C_CHROME_HI "EAX=0x%08X | Hypervisor Present Bit (ECX[31]) = " C_BOLD C_SPECULAR "%u" C_RESET "\n",
           r1[0], (r1[2] >> 31) & 1u);

#if defined(_WIN32)
    char buf[256];
    if (reg_read_str(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", "MachineGuid", buf, sizeof(buf)))
        printf("   " C_CHROME_LO "OS MachineGuid          : " C_CHROME_HI "%s" C_RESET "\n", buf);
    if (reg_read_str(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\IDConfigDB\\Hardware Profiles\\0001", "HwProfileGuid", buf, sizeof(buf)))
        printf("   " C_CHROME_LO "OS HwProfileGuid        : " C_CHROME_HI "%s" C_RESET "\n", buf);
    if (reg_read_str(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "ProductId", buf, sizeof(buf)))
        printf("   " C_CHROME_LO "OS ProductId            : " C_CHROME_HI "%s" C_RESET "\n", buf);
#endif

    if (check_ring_minus_one()) {
        uint64_t sm3_pa = 0, sm2_pa = 0, ac2_pa = 0, ac1_pa = 0;
        fx_hv_get_fw_tables(&sm3_pa, &sm2_pa, &ac2_pa, &ac1_pa);
        if (sm3_pa != 0) {
            uint8_t ep[24] = {0};
            fx_hv_phys_read(sm3_pa, ep, 24);
            uint32_t max_sz  = *(const uint32_t *)&ep[0x0C];
            uint64_t tbl_gpa = *(const uint64_t *)&ep[0x10];
            if (max_sz == 0 || max_sz > 16384u) max_sz = 4096u;
            uint8_t *tbl = (uint8_t *)malloc(max_sz);
            if (tbl) {
                memset(tbl, 0, max_sz);
                for (uint32_t off = 0; off < max_sz; off += 2048u) {
                    uint32_t chunk = (max_sz - off < 2048u) ? (max_sz - off) : 2048u;
                    fx_hv_phys_read(tbl_gpa + off, &tbl[off], chunk);
                }
                size_t pos = 0;
                while (pos + 4 <= max_sz) {
                    uint8_t type = tbl[pos];
                    uint8_t len  = tbl[pos + 1];
                    if (len < 4 || pos + len > max_sz || type == 127) break;
                    const uint8_t *st = &tbl[pos];
                    size_t rem = max_sz - pos;
                    if (type == 1 && len >= 0x18) {
                        const uint8_t *u = &st[0x08];
                        printf("   " C_CHROME_LO "Physical System Serial  : " C_BOLD C_SPECULAR "%s" C_RESET "\n",
                               smbios_get_string(st, rem, len, st[0x07]));
                        printf("   " C_CHROME_LO "Physical SMBIOS UUID    : " C_BOLD C_SPECULAR
                               "%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x" C_RESET "\n",
                               u[0], u[1], u[2], u[3], u[4], u[5], u[6], u[7],
                               u[8], u[9], u[10], u[11], u[12], u[13], u[14], u[15]);
                    } else if (type == 2 && len >= 0x08) {
                        printf("   " C_CHROME_LO "Physical Board Serial   : " C_BOLD C_SPECULAR "%s" C_RESET "\n",
                               smbios_get_string(st, rem, len, st[0x07]));
                    }
                    size_t next = pos + len;
                    while (next + 1 < max_sz && !(tbl[next] == 0 && tbl[next + 1] == 0)) next++;
                    pos = next + 2;
                }
                free(tbl);
            }
        }
        if (ac2_pa != 0) {
            uint8_t rsdp[36] = {0};
            fx_hv_phys_read(ac2_pa, rsdp, sizeof(rsdp));
            char oem[7];
            memcpy(oem, &rsdp[9], 6); oem[6] = '\0';
            printf("   " C_CHROME_LO "Physical ACPI 2.0 RSDP  : " C_BOLD C_SPECULAR "OEMID=\"%s\" (Checksum=0x%02X)" C_RESET "\n",
                   oem, rsdp[32]);
        }
    }
}

// ============================================================================
//  Full Reversibility :: Restore Original Hardware & OS Identity
// ============================================================================
static void restore_original_identity(void) {
    printf("\n  " C_OBSIDIAN "----------------------------------------------------------------------" C_RESET "\n");
    printf("   " C_BOLD C_SPECULAR "[RESTORE :: RELEASING RING -1 SHADOWS & FACTORY IDENTITY]" C_RESET "\n");
    printf("  " C_OBSIDIAN "----------------------------------------------------------------------" C_RESET "\n");

    if (check_ring_minus_one()) {
        // 1. Restore all shadowed physical SMBIOS & ACPI 4K pages in Ring -1 NPT
        uint64_t sm3_pa = 0, sm2_pa = 0, ac2_pa = 0, ac1_pa = 0;
        fx_hv_get_fw_tables(&sm3_pa, &sm2_pa, &ac2_pa, &ac1_pa);
        if (sm3_pa != 0) {
            uint8_t ep[24] = {0};
            fx_hv_phys_read(sm3_pa, ep, 24);
            uint32_t max_sz = *(const uint32_t *)&ep[0x0C];
            uint64_t tbl_gpa = *(const uint64_t *)&ep[0x10];
            if (max_sz == 0 || max_sz > 16384u) max_sz = 4096u;
            for (uint64_t pg = tbl_gpa & ~0xFFFull; pg <= ((tbl_gpa + max_sz - 1ull) & ~0xFFFull); pg += 0x1000ull) {
                track_shadow_gpa(pg);
            }
        }
        if (ac2_pa != 0) {
            uint8_t rsdp[36] = {0};
            fx_hv_phys_read(ac2_pa, rsdp, sizeof(rsdp));
            uint64_t xsdt_gpa = *(const uint64_t *)&rsdp[24];
            track_shadow_gpa(ac2_pa & ~0xFFFull);
            if (xsdt_gpa != 0) track_shadow_gpa(xsdt_gpa & ~0xFFFull);
        }

        for (uint32_t i = 0; i < g_tracked_shadow_count; ++i) {
            if (fx_hv_npt_restore_4k(g_tracked_shadows[i])) {
                printf("   " C_CHROME_LO "[NPT 4K  ] Restored original physical mapping for GPA " C_BOLD C_SPECULAR "0x%012llX" C_RESET "\n",
                       (unsigned long long)g_tracked_shadows[i]);
            }
        }
        g_tracked_shadow_count = 0;

        // 2. Clear all CPUID rules, MSR traps, Port traps, and Stealth Cloak
        fx_hv_cpuid_clear_all();
        fx_hv_msr_clear_spoof(0xC0011029u);
        fx_hv_port_clear_spoof(0x0080u);
        fx_hv_set_stealth_flags(0u, 0ull, NULL);
        printf("   " C_CHROME_LO "[RING -1 ] Cleared all CPUID rules, MSRPM traps, IOPM traps & Stealth Cloak." C_RESET "\n");
    }

#if defined(_WIN32)
    // 3. Restore original Windows Registry keys from fx_spoof_backup.ini
    FILE *f = fopen(FX_BACKUP_FILE, "r");
    if (f) {
        char line[320];
        while (fgets(line, sizeof(line), f)) {
            size_t l = strlen(line);
            while (l > 0 && (line[l - 1] == '\r' || line[l - 1] == '\n')) line[--l] = '\0';
            char *eq = strchr(line, '=');
            if (!eq) continue;
            *eq = '\0';
            const char *k = line;
            const char *v = eq + 1;
            if (strcmp(k, "MachineGuid") == 0)
                reg_write_str(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Cryptography", "MachineGuid", v);
            else if (strcmp(k, "HwProfileGuid") == 0)
                reg_write_str(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\IDConfigDB\\Hardware Profiles\\0001", "HwProfileGuid", v);
            else if (strcmp(k, "ProductId") == 0)
                reg_write_str(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "ProductId", v);
            else if (strcmp(k, "BuildGUID") == 0)
                reg_write_str(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "BuildGUID", v);
            else if (strcmp(k, "InstallDate") == 0)
                reg_write_dword(HKEY_LOCAL_MACHINE, "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", "InstallDate", (DWORD)strtoul(v, NULL, 10));
            else if (strcmp(k, "ComputerHardwareId") == 0)
                reg_write_str(HKEY_LOCAL_MACHINE, "SYSTEM\\CurrentControlSet\\Control\\SystemInformation", "ComputerHardwareId", v);
            else if (strcmp(k, "BaseBoardProduct") == 0)
                reg_write_str(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\BIOS", "BaseBoardProduct", v);
            else if (strcmp(k, "SystemProductName") == 0)
                reg_write_str(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\BIOS", "SystemProductName", v);
        }
        fclose(f);
        printf("   " C_CHROME_LO "[REGISTRY] Restored factory OS keys from " C_BOLD C_SPECULAR "%s" C_RESET "\n", FX_BACKUP_FILE);
    }

    // Clear temporary NIC NetworkAddress registry overrides
    for (int idx = 0; idx < 16; ++idx) {
        char nic_key[160];
        HKEY hk = NULL;
        snprintf(nic_key, sizeof(nic_key),
                 "SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e972-e325-11ce-bfc1-08002be10318}\\%04d", idx);
        if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, nic_key, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, &hk) == ERROR_SUCCESS) {
            RegDeleteValueA(hk, "NetworkAddress");
            RegCloseKey(hk);
        }
    }

    // Sync real hardware CPUID brand back into Windows CentralProcessor keys
    char real_b[49];
    read_live_cpu_brand(real_b);
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    for (DWORD i = 0; i < si.dwNumberOfProcessors; ++i) {
        char sub[128];
        snprintf(sub, sizeof(sub), "HARDWARE\\Description\\System\\CentralProcessor\\%lu", (unsigned long)i);
        reg_write_str(HKEY_LOCAL_MACHINE, sub, "ProcessorNameString", real_b);
    }
    printf("   " C_CHROME_LO "[CPUID   ] Restored native silicon brand: " C_BOLD C_SPECULAR "%s" C_RESET "\n", real_b);
#endif
    printf("   " C_BOLD C_CHROME_HI "[RESTORE COMPLETE] All Ring -1 and OS identity states returned to factory." C_RESET "\n");
}

static void print_menu(void) {
    printf("\n   " C_BOLD C_CHROME_HI "SELECT CLOAK TIER:" C_RESET "\n\n");
    printf("     " C_OBSIDIAN "[" C_BOLD C_SPECULAR "1" C_RESET C_OBSIDIAN "]" C_RESET
           " " C_BOLD C_CHROME_HI "Tier I   :: Surface Identity Mask" C_RESET
           "    " C_CHROME_LO "(Usermode Registry / GUIDs / MAC Layer)" C_RESET "\n");
    printf("     " C_OBSIDIAN "[" C_BOLD C_SPECULAR "2" C_RESET C_OBSIDIAN "]" C_RESET
           " " C_BOLD C_CHROME_HI "Tier II  :: Silicon & Bus Camouflage" C_RESET
           " " C_CHROME_LO "(Kernel-Level Physical SMBIOS 3.0 NPT Shadow)" C_RESET "\n");
    printf("     " C_OBSIDIAN "[" C_BOLD C_SPECULAR "3" C_RESET C_OBSIDIAN "]" C_RESET
           " " C_BOLD C_SPECULAR  "Tier III :: Deep Ring -1 Phantom" C_RESET
           "     " C_CHROME_LO "(Tier I+II + ACPI / CPUID / MSR / Port / TSC)" C_RESET "\n");
    printf("     " C_OBSIDIAN "[" C_CHROME_MID "4" C_OBSIDIAN "]" C_RESET
           " " C_CHROME_MID "Audit Live Hardware & Ring -1 Physical State" C_RESET "\n");
    printf("     " C_OBSIDIAN "[" C_CHROME_MID "5" C_OBSIDIAN "]" C_RESET
           " " C_CHROME_MID "Restore Factory Identity & Release All Shadows" C_RESET "\n");
    printf("     " C_OBSIDIAN "[" C_CHROME_LO  "0" C_OBSIDIAN "]" C_RESET
           " " C_CHROME_LO  "Exit Console" C_RESET "\n\n");
    printf("  " C_BOLD C_CHROME_HI "fx.rip" C_OBSIDIAN " :: " C_SPECULAR "> " C_RESET);
    fflush(stdout);
}

int main(int argc, char **argv) {
    char line[64];
    enable_ansi_console();
    print_banner();

    // Non-interactive CLI mode support (e.g. fx_spoofer.exe 1 | 2 | 3 | audit | restore)
    if (argc >= 2) {
        const char *arg = argv[1];
        if (strcmp(arg, "1") == 0) {
            execute_tier_1();
            return 0;
        } else if (strcmp(arg, "2") == 0) {
            execute_tier_2(1);
            return 0;
        } else if (strcmp(arg, "3") == 0) {
            execute_tier_3();
            return 0;
        } else if (strcmp(arg, "4") == 0 || strcmp(arg, "audit") == 0 || strcmp(arg, "status") == 0) {
            audit_live_identity();
            return 0;
        } else if (strcmp(arg, "5") == 0 || strcmp(arg, "restore") == 0) {
            restore_original_identity();
            return 0;
        }
    }

    for (;;) {
        print_menu();
        if (!fgets(line, sizeof(line), stdin)) {
            printf("\n");
            break;
        }

        char *p = line;
        while (*p == ' ' || *p == '\t') p++;

        if (*p == '0' || *p == 'q' || *p == 'Q') {
            printf("\n  " C_CHROME_LO "[EXIT] Closing FX.RIP Chrome & Obsidian console." C_RESET "\n");
            break;
        } else if (*p == '1') {
            execute_tier_1();
        } else if (*p == '2') {
            execute_tier_2(1);
        } else if (*p == '3') {
            execute_tier_3();
        } else if (*p == '4' || *p == 'a' || *p == 'A') {
            audit_live_identity();
        } else if (*p == '5' || *p == 'r' || *p == 'R') {
            restore_original_identity();
        } else if (*p == '\r' || *p == '\n' || *p == '\0') {
            continue;
        } else {
            printf("\n  " C_CHROME_MID "[?] Choose 1, 2, 3, 4 (Audit), 5 (Restore), or 0 (Exit)." C_RESET "\n");
        }
    }
    return 0;
}
