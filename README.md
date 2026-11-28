# FX.RIP // SVM HYPERVISOR 2.0

```text
         *                  *
             __                *
          ,db'    *     *
         ,d8/       *        *    *
         888
         `db\       *     *
           `o`_                    **
      *               *   *    _      *
            *                 / )
         *    (\__/) *       ( (  *
       ,-.,-.,)    (.,-.,-.,-.) ).,-.,-.
      | @|  ={      }= | @|  / / | @|o |
     _j__j__j_)     `-------/ /__j__j__j_
     ________(               /___________
      |  | @| \              || o|O | @|
      |o |  |,'\       ,   ,'"|  |  |  |  hjw
     vV\|/vV|`-'\  ,---\   | \Vv\hjwVv\//v
                _) )    `. \ /
               (__/       ) )
                         (_/
```

**FX.RIP / SVM HYPERVISOR 2.0** is a freestanding, zero-dependency Type-1 AMD-V (`SVM`) + Nested Paging (`NPT`) UEFI hypervisor written in C11 and x64 MASM, paired with a native `1920×1080` UEFI Graphics Output Protocol (`GOP`) boot manager, a Ring -1 C/ASM hypercall SDK (`include/fx_hv_sdk.h`), and the Chrome & Obsidian 3-Tier Identity Cloak Console (`tools/fx_spoofer.c`).

---

## Architecture & Capabilities

### 1. Native `1920×1080` UEFI GOP Graphical Bootloader (`src/main.c`)
- **Automatic Native Resolution Switching**: Queries all hardware `EFI_GRAPHICS_OUTPUT_PROTOCOL` modes and switches the display to native `1920×1080`.
- **Full-Color RLE Wallpapers + Monochrome Cards**: Renders a random `1920×1080` 24-bit RGB wallpaper on each boot (`7jmooo`, `yqwmod`, `mlrdwk`) with subpixel anti-aliased **Windows** and **Arch Linux** cards (`←` / `→` / `Tab` to select, `Enter` to go resident in Ring -1 and boot, `B` to cycle backgrounds live).
- **Direct OS Chainloader**: Virtualizes all logical CPU cores via `EFI_MP_SERVICES_PROTOCOL` and chainloads Windows (`\EFI\Microsoft\Boot\bootmgfw.efi`), Arch Linux UKI (`\EFI\Linux\arch-linux.efi`), or GRUB (`\EFI\GRUB\grubx64.efi`).

### 2. Ring -1 AMD-V (`SVM`) + Nested Paging (`NPT`) Engine (`src/svm.c`, `src/entry.asm`)
- **48-Bit (`256 TiB`) Dynamic NPT**: Identity-maps physical address space with on-demand `#NPF` dynamic page splitting (`1 GiB → 2 MiB → 4 KiB`) for high 64-bit PCIe MMIO BARs.
- **Persistent 256-Vector Host IDT & Fault Recovery**: Error-code-accurate host exception handlers (`host_isr_no_err` / `host_isr_with_err`) with deterministic landing-pad recovery for `RDMSR`, `WRMSR`, and physical RAM reads/writes (`try_rdmsr_safe`, `try_wrmsr_safe`, `try_read_phys64_safe`, `try_write_phys64_safe`).
- **Hypervisor Memory Self-Protection (`is_hv_protected_pa`)**: Prevents guest Ring 0 code from reading, writing, or shadowing the hypervisor's runtime pages, VMCBs, NPT tables, or host stacks.
- **Multicore Synchronization & TLB Coherency**: Spinlock-protected shared state (`hv_lock` / `hv_unlock`) and cross-core NPT TLB shootdown generation tracking (`tlb_generation`).
- **Hardware Stealth**: Traps `MSR_EFER` (`SVME` bit hidden from guest reads), `MSR_VM_CR`, and `MSR_VM_HSAVE_PA` in `MSRPM`, plus cycle-accurate `RDTSC` `#VMEXIT` latency compensation via `VMCB.TSC_OFFSET`.

### 3. Programmable Ring -1 Hypercall SDK (`include/fx_hv_sdk.h`)
- **Dynamic `CPUID` Rule Engine (`64` slots)**: Per-leaf/subleaf `AND`/`OR` bitmask spoofing + 48-byte Processor Brand String spoofing (`0x80000002..0x80000004` and AMD `MSR 0xC0010030..0xC0010035`).
- **Dynamic `MSRPM` MSR Spoofer (`32` slots)**: Trap and spoof reads/writes to arbitrary MSRs in Ring -1.
- **Dynamic `IOPM` I/O Port Spoofer (`32` slots)**: Trap and spoof hardware I/O ports (`IN`/`OUT` + `INS`/`OUTS` string I/O emulation).
- **4 KiB NPT Physical Page Shadowing (`32` slots)**: `fx_hv_npt_shadow_4k()` clones any 4 KiB physical page into hidden Ring -1 RAM and remaps the NPT leaf so the guest OS sees mutated physical tables (`SMBIOS`, `ACPI`, etc.) while `fx_hv_npt_restore_4k()` restores the original physical mapping.
- **Guest Page Table Walker (`GVA → GPA`) & KASLR Inspector**: Walks 4-level guest `CR3` page tables and reports `CR3`, `LSTAR`, `KPCR`, `IDTR`, physical `SMBIOS 3.0`, and `ACPI 2.0 RSDP`.
- **Direct Silicon Bus & Thermal Control**: Driverless AMD `SMN` (`0xB8`/`0xBC`) access, live Ryzen die temperature, hardware P-States, and ThinkPad EC (`0x62`/`0x66`) fan control.

### 4. Chrome & Obsidian 3-Tier Spoofer Console (`tools/fx_spoofer.c`)
- **Tier I :: Surface Identity Mask**: Usermode OS registry identifiers (`MachineGuid`, `HwProfileGuid`, `ProductId`, `BuildGUID`, `InstallDate`, `ComputerHardwareId`) and physical NIC `NetworkAddress` MAC overrides with automatic non-destructive factory backup (`fx_spoof_backup.ini`).
- **Tier II :: Silicon & Bus Camouflage**: Driverless kernel-equivalent physical `SMBIOS 3.0` structure table parsing and Ring -1 4 KiB NPT page shadowing (`Type 0` BIOS, `Type 1` System Serial & 16-byte UUID, `Type 2` Baseboard Serial, `Type 3` Chassis Serial, `Type 4` Processor Serial, `Type 17` RAM DIMM Serials).
- **Tier III :: Deep Ring -1 Phantom**: Tier I + Tier II + physical `ACPI 2.0` (`RSDP` & `XSDT`) NPT 4 KiB page shadowing with checksum recalculation, all-core `CPUID` silicon brand & bare-metal cloak (`CPUID.1.ECX[31] = 0`), dynamic `MSRPM` & `IOPM` traps, and hardware `RDTSC` `#VMEXIT` stealth compensation.
- **1-Click Factory Restore (`fx_spoofer.exe restore`)**: Releases all Ring -1 NPT 4K shadow pages, clears all `CPUID`/`MSR`/`IOPM` rules, removes NIC overrides, and restores the factory registry snapshot.

---

## Building & Testing

### Prerequisites
- Visual Studio 2022 C++ x64 build tools (`cl.exe`, `ml64.exe`, `link.exe`)
- Python 3.10+ with Pillow (`pip install Pillow`) for regenerating GOP wallpaper/vector assets
- QEMU for Windows (`qemu-system-x86_64.exe`) for automated headless OVMF verification

### Build Everything
```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\build.ps1
```
Produces:
- `usb\EFI\BOOT\BOOTX64.EFI` — Freestanding UEFI Type-1 SVM Hypervisor & 1080p GOP Bootloader
- `build\fx_ctl.exe` — Ring -1 Telemetry, KASLR, NPT & Hardware Control CLI
- `build\fx_spoofer.exe` — Chrome & Obsidian 3-Tier Hardware Identity Cloak Console

### Run Automated QEMU OVMF Verification Suite
```powershell
python .\tools\test_boot.py
```
