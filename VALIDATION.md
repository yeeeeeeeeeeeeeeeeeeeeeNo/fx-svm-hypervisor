# Validation — 2026-11-28 (v2.0)

Final EFI SHA256:
`06EDAC34CD8F14F362A9A538E8B6C38B87439C8EAE4E4046B3A6469410B3C718`

Companion CLI:
`build\fx_ctl.exe`

Compiler: MSVC 14.51.36231 toolset. MASM x64 assembly (`ml64.exe`).
Both `BOOTX64.EFI` and `fx_ctl.exe` compile cleanly with `/W4 /WX` and linker `/WX`.

## Physical Hardware Validation (ThinkPad — AMD Ryzen 7 PRO 4750U, 16 Threads, 16 GB RAM)

- Booted directly from Lenovo UEFI firmware (`\EFI\fx_svm_boot\fx_svm_boot.efi`) on physical Ryzen 7 PRO 4750U hardware.
- Verified 3-phase bounded SVM + NPT hardware test (`[PASS 1/3]`, `[PASS 2/3]`, `[PASS 3/3]`, `[SVM PASS]`, `[NPT PASS]`, `[RESTORED]`).
- Verified resident Ring -1 transition, survival across `ExitBootServices`, and live chainloading of Windows 10 (`\EFI\Microsoft\Boot\bootmgfw.efi`) all the way to the desktop.
- Verified `fx_ctl.exe` userland-to-Ring -1 `VMMCALL` communication inside live Windows 10 (19,203+ `#VMEXIT`s serviced, 16/16 hardware threads reporting the programmed CPUID brand string in both `fx_ctl.exe` per-core checks and Windows Task Manager).

## Automated QEMU TCG / OVMF Integration Suite (`tools/test_boot.py`)

| Check | Observed result |
|---|---|
| EFI startup via USB fallback path | `BOOT PASS`; keyboard menu displayed |
| T (x3): 3-phase bounded SVM + NPT test | All 3 passes completed (`0x72`, `0x81`, `0x400`) |
| R: Resident Ring -1 transition + VMMCALL | `RESIDENT PASS`, signature `0x4658485632303030` verified |
| R: Dynamic 48-bit NPT `#NPF` handler | Mapped OVMF 768 GiB (`0xC000000000`) xHCI PCIe BAR on demand |
| T after R: Post-resident guard | Printed `[SKIP]` without false `[SVM PASS]` or `[RESTORED]` |
| Q after R: Return to firmware | Returned to OVMF `BdsDxe` with Ring -1 hypervisor active |
| CPU with SVM removed (`qemu64,-svm`) | `BLOCKED`; no guest entry; `Q` exited cleanly |
