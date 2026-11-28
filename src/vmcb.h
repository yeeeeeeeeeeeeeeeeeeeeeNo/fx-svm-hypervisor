// Adapted from miniSVM (MIT); see licenses/miniSVM-MIT.txt.
#pragma once
#include "efi.h"
#pragma pack(push, 1)

// One segment register as stored in the VMCB save area.
typedef struct {
    UINT16 selector;
    UINT16 attrib;    // packed descriptor attributes (12 bits used)
    UINT32 limit;
    UINT64 base;
} vmcb_seg;

typedef struct {
    UINT16 intercept_cr_read;      // 0x000
    UINT16 intercept_cr_write;     // 0x002
    UINT16 intercept_dr_read;      // 0x004
    UINT16 intercept_dr_write;     // 0x006
    UINT32 intercept_exceptions;   // 0x008
    UINT32 intercept_vec3;         // 0x00C  (INTR, CPUID, HLT, ...)
    UINT32 intercept_vec4;         // 0x010  (VMRUN=bit0, VMMCALL=bit1, ...)
    UINT32 intercept_vec5;         // 0x014
    UINT8  reserved1[0x03C - 0x018];
    UINT16 pause_filter_thresh;    // 0x03C
    UINT16 pause_filter_count;     // 0x03E
    UINT64 iopm_base_pa;           // 0x040
    UINT64 msrpm_base_pa;          // 0x048
    UINT64 tsc_offset;             // 0x050
    UINT32 guest_asid;             // 0x058
    UINT8  tlb_control;            // 0x05C
    UINT8  reserved2[3];
    UINT64 v_intr;                 // 0x060
    UINT64 int_shadow;             // 0x068
    UINT64 exit_code;              // 0x070
    UINT64 exit_info1;             // 0x078
    UINT64 exit_info2;             // 0x080
    UINT64 exit_int_info;          // 0x088
    UINT64 np_enable;              // 0x090
    UINT64 reserved3;              // 0x098
    UINT64 reserved4;              // 0x0A0
    UINT64 eventinj;               // 0x0A8
    UINT64 n_cr3;                  // 0x0B0
    UINT64 lbr_virt;               // 0x0B8
    UINT32 clean_bits;             // 0x0C0
    UINT32 reserved5;              // 0x0C4
    UINT64 nrip;                   // 0x0C8
    UINT8  reserved6[0x400 - 0x0D0];
} vmcb_control;

typedef struct {
    vmcb_seg es;    // 0x400
    vmcb_seg cs;    // 0x410
    vmcb_seg ss;    // 0x420
    vmcb_seg ds;    // 0x430
    vmcb_seg fs;    // 0x440
    vmcb_seg gs;    // 0x450
    vmcb_seg gdtr;  // 0x460
    vmcb_seg ldtr;  // 0x470
    vmcb_seg idtr;  // 0x480
    vmcb_seg tr;    // 0x490
    UINT8  reserved1[0x0CB - 0x0A0];
    UINT8  cpl;                     // 0x4CB
    UINT8  reserved2[4];
    UINT64 efer;                    // 0x4D0
    UINT8  reserved3[0x148 - 0x0D8];
    UINT64 cr4;                     // 0x548
    UINT64 cr3;                     // 0x550
    UINT64 cr0;                     // 0x558
    UINT64 dr7;                     // 0x560
    UINT64 dr6;                     // 0x568
    UINT64 rflags;                  // 0x570
    UINT64 rip;                     // 0x578
    UINT8  reserved4[0x1D8 - 0x180];
    UINT64 rsp;                     // 0x5D8
    UINT8  reserved5[0x1F8 - 0x1E0];
    UINT64 rax;                     // 0x5F8
    UINT64 star;                    // 0x600
    UINT64 lstar;                   // 0x608
    UINT64 cstar;                   // 0x610
    UINT64 sfmask;                  // 0x618
    UINT64 kernel_gs_base;          // 0x620
    UINT64 sysenter_cs;             // 0x628
    UINT64 sysenter_esp;            // 0x630
    UINT64 sysenter_eip;            // 0x638
    UINT64 cr2;                     // 0x640
    UINT8  reserved6[0x268 - 0x248];
    UINT64 g_pat;                   // 0x668
    UINT8  reserved7[0xC00 - 0x270];
} vmcb_save;

typedef struct {
    vmcb_control control;   // 0x000 .. 0x3FF
    vmcb_save    save;      // 0x400 .. 0xFFF
} vmcb;

#pragma pack(pop)

// Compile-time guardrail: any offset mistake almost always changes this size.
typedef char vmcb_is_one_page[(sizeof(vmcb) == 0x1000) ? 1 : -1];


