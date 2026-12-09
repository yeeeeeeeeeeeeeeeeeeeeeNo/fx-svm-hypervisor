; Microsoft x64 ABI.
; Implements:
; - Error-code-accurate persistent Host IDT handlers (host_isr_no_err, host_isr_with_err)
;   with exact fault-landing-pad table lookup (never guesses instruction size or clobbers registers)
; - Fault-safe MSR and physical memory accessors (try_rdmsr_safe, try_wrmsr_safe,
;   try_read_phys64_safe, try_write_phys64_safe, try_read_phys8_safe, try_write_phys8_safe)
; - Controlled #UD (ud2) host exception recovery self-test (test_host_ud2_recovery)
; - Persistent Ring -1 resident world-switch (svm_resident_loop) with XMM0..XMM5 preservation
; - Bounded 3-phase hardware self-test world-switch (svm_enter)
OPTION CASEMAP:NONE
EXTERN svm_handle_exit:PROC

.code

; -----------------------------------------------------------------------------
; void cpu_capture_state(fx_cpu_desc *d)
; -----------------------------------------------------------------------------
cpu_capture_state PROC
    mov word ptr [rcx+0], cs
    mov word ptr [rcx+2], ss
    mov word ptr [rcx+4], ds
    mov word ptr [rcx+6], es
    mov word ptr [rcx+8], fs
    mov word ptr [rcx+10], gs
    str word ptr [rcx+12]
    sldt word ptr [rcx+14]
    sgdt fword ptr [rcx+16]
    sidt fword ptr [rcx+26]
    ret
cpu_capture_state ENDP

; -----------------------------------------------------------------------------
; void cpu_load_gdt(const void *gdtr_ptr)
; -----------------------------------------------------------------------------
cpu_load_gdt PROC
    lgdt fword ptr [rcx]
    ret
cpu_load_gdt ENDP

; -----------------------------------------------------------------------------
; void cpu_load_idt(const void *idtr_ptr)
; -----------------------------------------------------------------------------
cpu_load_idt PROC
    lidt fword ptr [rcx]
    ret
cpu_load_idt ENDP

; -----------------------------------------------------------------------------
; Exact Fault-Recovery Helper:
; Checks if faulting RIP in RAX matches one of our known faultable instruction
; labels; if so, replaces RAX with its exact recovery landing pad. Also handles
; a 2-byte UD2 (0F 0B) by advancing past it cleanly without clobbering state.
; -----------------------------------------------------------------------------
resolve_fault_rip PROC
    push rcx

    lea rcx, fault_rdmsr_op
    cmp rax, rcx
    jne check_wrmsr_op
    lea rax, fault_rdmsr_recover
    pop rcx
    ret

check_wrmsr_op:
    lea rcx, fault_wrmsr_op
    cmp rax, rcx
    jne check_r64_op
    lea rax, fault_wrmsr_recover
    pop rcx
    ret

check_r64_op:
    lea rcx, fault_r64_op
    cmp rax, rcx
    jne check_w64_op
    lea rax, fault_r64_recover
    pop rcx
    ret

check_w64_op:
    lea rcx, fault_w64_op
    cmp rax, rcx
    jne check_r8_op
    lea rax, fault_w64_recover
    pop rcx
    ret

check_r8_op:
    lea rcx, fault_r8_op
    cmp rax, rcx
    jne check_w8_op
    lea rax, fault_r8_recover
    pop rcx
    ret

check_w8_op:
    lea rcx, fault_w8_op
    cmp rax, rcx
    jne check_ud2_test
    lea rax, fault_w8_recover
    pop rcx
    ret

check_ud2_test:
    lea rcx, fault_ud2_op
    cmp rax, rcx
    jne check_arbitrary_ud2
    lea rax, fault_ud2_recover
    pop rcx
    ret

check_arbitrary_ud2:
    ; If a controlled test injects a 2-byte UD2 (0F 0B) in host context, skip it cleanly
    cmp word ptr [rax], 0B0Fh
    jne unhandled_fault_rip
    add rax, 2
unhandled_fault_rip:
    pop rcx
    ret
resolve_fault_rip ENDP

; -----------------------------------------------------------------------------
; Persistent Host ISR for exceptions WITHOUT a hardware error code
; (Vectors 0..7, 9, 15, 16, 18..20, 22..28, 31..255)
; Stack on entry: [rsp+0] = RIP, [rsp+8] = CS, [rsp+16] = RFLAGS, [rsp+24] = RSP, [rsp+32] = SS
; Preserves all registers; redirects RIP to exact landing pad.
; -----------------------------------------------------------------------------
host_isr_no_err PROC
    push rax
    mov rax, [rsp+8]              ; faulting RIP
    call resolve_fault_rip
    mov [rsp+8], rax              ; updated RIP
    pop rax
    iretq
host_isr_no_err ENDP

; -----------------------------------------------------------------------------
; Persistent Host ISR for exceptions WITH a hardware error code
; (Vectors 8, 10, 11, 12, 13 (#GP), 14 (#PF), 17, 21, 29, 30)
; Stack on entry: [rsp+0] = ErrorCode, [rsp+8] = RIP, [rsp+16] = CS, [rsp+24] = RFLAGS...
; Preserves all registers; redirects RIP to exact landing pad and pops ErrorCode.
; -----------------------------------------------------------------------------
host_isr_with_err PROC
    push rax
    mov rax, [rsp+16]             ; faulting RIP
    call resolve_fault_rip
    mov [rsp+16], rax             ; updated RIP
    pop rax
    add rsp, 8                    ; discard hardware ErrorCode
    iretq
host_isr_with_err ENDP

; -----------------------------------------------------------------------------
; UINT32 test_host_ud2_recovery(void)
; Executes a deliberate UD2 instruction under the persistent Host IDT to verify
; no-error-code exception frame integrity. Returns 1 if recovered cleanly.
; -----------------------------------------------------------------------------
test_host_ud2_recovery PROC
    xor eax, eax
fault_ud2_op::
    db 0fh, 0bh                   ; ud2 (raises Vector 6 #UD, no error code)
    xor eax, eax
    ret
fault_ud2_recover::
    mov eax, 1
    ret
test_host_ud2_recovery ENDP

; -----------------------------------------------------------------------------
; UINT32 try_rdmsr_safe(UINT32 msr, UINT64 *out_value)
; Works both before and after persistent Host IDT installation.
; -----------------------------------------------------------------------------
try_rdmsr_safe PROC
    push rbp
    mov rbp, rsp
    push rbx
    pushfq
    cli
    mov rbx, rdx
    sub rsp, 304
    and rsp, -16

    sidt fword ptr [rsp+256]

    xor eax, eax
    mov r8, rsp
    mov r9d, 32
zero_rd_idt_loop:
    mov qword ptr [r8], rax
    add r8, 8
    dec r9d
    jnz zero_rd_idt_loop

    lea rax, host_isr_with_err
    mov word ptr [rsp+208], ax
    mov r8w, cs
    mov word ptr [rsp+210], r8w
    mov byte ptr [rsp+212], 0
    mov byte ptr [rsp+213], 8Eh
    shr rax, 16
    mov word ptr [rsp+214], ax
    shr rax, 16
    mov dword ptr [rsp+216], eax
    mov dword ptr [rsp+220], 0

    mov word ptr [rsp+272], 255
    mov qword ptr [rsp+274], rsp
    lidt fword ptr [rsp+272]

    xor eax, eax
    xor edx, edx
fault_rdmsr_op::
    db 0fh, 32h                   ; rdmsr
    mov r8d, 1
    jmp rdmsr_done

fault_rdmsr_recover::
    xor r8d, r8d
    xor eax, eax
    xor edx, edx

rdmsr_done:
    lidt fword ptr [rsp+256]
    test r8d, r8d
    jz skip_rd_store
    test rbx, rbx
    jz skip_rd_store
    shl rdx, 32
    or rax, rdx
    mov [rbx], rax
skip_rd_store:
    lea rsp, [rbp-16]
    popfq
    pop rbx
    pop rbp
    mov eax, r8d
    ret
try_rdmsr_safe ENDP

; -----------------------------------------------------------------------------
; UINT32 try_wrmsr_safe(UINT32 msr, UINT64 value)
; -----------------------------------------------------------------------------
try_wrmsr_safe PROC
    push rbp
    mov rbp, rsp
    pushfq
    cli
    sub rsp, 304
    and rsp, -16

    sidt fword ptr [rsp+256]

    xor eax, eax
    mov r8, rsp
    mov r9d, 32
zero_idt_loop:
    mov qword ptr [r8], rax
    add r8, 8
    dec r9d
    jnz zero_idt_loop

    lea rax, host_isr_with_err
    mov word ptr [rsp+208], ax
    mov r8w, cs
    mov word ptr [rsp+210], r8w
    mov byte ptr [rsp+212], 0
    mov byte ptr [rsp+213], 8Eh
    shr rax, 16
    mov word ptr [rsp+214], ax
    shr rax, 16
    mov dword ptr [rsp+216], eax
    mov dword ptr [rsp+220], 0

    mov word ptr [rsp+272], 255
    mov qword ptr [rsp+274], rsp
    lidt fword ptr [rsp+272]

    mov eax, edx
    shr rdx, 32
fault_wrmsr_op::
    db 0fh, 30h                   ; wrmsr
    mov r8d, 1
    jmp wrmsr_done

fault_wrmsr_recover::
    xor r8d, r8d

wrmsr_done:
    lidt fword ptr [rsp+256]
    lea rsp, [rbp-8]
    popfq
    pop rbp
    mov eax, r8d
    ret
try_wrmsr_safe ENDP

; -----------------------------------------------------------------------------
; Fault-safe physical memory accessors (guarded by persistent Host IDT #GP/#PF)
; -----------------------------------------------------------------------------
try_read_phys64_safe PROC
    xor eax, eax
fault_r64_op::
    mov r8, qword ptr [rcx]
    mov qword ptr [rdx], r8
    mov eax, 1
    ret
fault_r64_recover::
    xor eax, eax
    ret
try_read_phys64_safe ENDP

try_write_phys64_safe PROC
    xor eax, eax
fault_w64_op::
    mov qword ptr [rcx], rdx
    mov eax, 1
    ret
fault_w64_recover::
    xor eax, eax
    ret
try_write_phys64_safe ENDP

try_read_phys8_safe PROC
    xor eax, eax
fault_r8_op::
    mov r8b, byte ptr [rcx]
    mov byte ptr [rdx], r8b
    mov eax, 1
    ret
fault_r8_recover::
    xor eax, eax
    ret
try_read_phys8_safe ENDP

try_write_phys8_safe PROC
    xor eax, eax
fault_w8_op::
    mov byte ptr [rcx], dl
    mov eax, 1
    ret
fault_w8_recover::
    xor eax, eax
    ret
try_write_phys8_safe ENDP

; -----------------------------------------------------------------------------
; UINT64 fx_hypercall(UINT64 cmd, UINT64 arg1, UINT64 arg2, UINT64 arg3,
;                     UINT64 *out_rbx, UINT64 *out_rcx, UINT64 *out_rdx)
; Uses FRAME + .pushreg/.endprolog so Windows x64 SEH (__try/__except) unwinds
; cleanly if VMMCALL raises #UD when Ring -1 hypervisor is inactive or locked.
; -----------------------------------------------------------------------------
fx_hypercall PROC FRAME
    push rbx
    .pushreg rbx
    push rsi
    .pushreg rsi
    push rdi
    .pushreg rdi
    .endprolog
    mov eax, 46585250h            ; 'FXRP'
    db 0fh, 01h, 0d9h             ; vmmcall
    mov rsi, [rsp+64]
    test rsi, rsi
    jz skip_rbx
    mov [rsi], rbx
skip_rbx:
    mov rsi, [rsp+72]
    test rsi, rsi
    jz skip_rcx
    mov [rsi], rcx
skip_rcx:
    mov rsi, [rsp+80]
    test rsi, rsi
    jz skip_rdx
    mov [rsi], rdx
skip_rdx:
    pop rdi
    pop rsi
    pop rbx
    ret
fx_hypercall ENDP

; -----------------------------------------------------------------------------
; UINT64 svm_resident_loop(fx_core_state *core)
; -----------------------------------------------------------------------------
svm_resident_loop PROC
    mov [rcx+32],  rbx
    mov [rcx+40],  rcx
    mov [rcx+48],  rdx
    mov [rcx+56],  rsi
    mov [rcx+64],  rdi
    mov [rcx+72],  rbp
    mov [rcx+80],  r8
    mov [rcx+88],  r9
    mov [rcx+96],  r10
    mov [rcx+104], r11
    mov [rcx+112], r12
    mov [rcx+120], r13
    mov [rcx+128], r14
    mov [rcx+136], r15

    mov rdx, [rcx+0]
    mov rax, [rsp]
    mov [rdx+578h], rax
    lea rax, [rsp+8]
    mov [rdx+5D8h], rax
    pushfq
    pop rax
    mov [rdx+570h], rax
    mov qword ptr [rdx+5F8h], 1

    mov rax, rdx
    db 0fh, 01h, 0dbh             ; vmsave guest_vmcb

    mov rsp, [rcx+24]
    sub rsp, 160
    mov [rsp+32], rcx

resident_vmrun_loop:
    db 0fh, 01h, 0ddh             ; clgi
    mov rcx, [rsp+32]
    mov rax, [rcx+8]
    db 0fh, 01h, 0dbh             ; vmsave host_vmcb
    mov rax, [rcx+0]
    db 0fh, 01h, 0dah             ; vmload guest_vmcb

    mov rbx, [rcx+32]
    mov rdx, [rcx+48]
    mov rsi, [rcx+56]
    mov rdi, [rcx+64]
    mov rbp, [rcx+72]
    mov r8,  [rcx+80]
    mov r9,  [rcx+88]
    mov r10, [rcx+96]
    mov r11, [rcx+104]
    mov r12, [rcx+112]
    mov r13, [rcx+120]
    mov r14, [rcx+128]
    mov r15, [rcx+136]
    mov rax, [rcx+0]
    mov rcx, [rcx+40]

    db 0fh, 01h, 0d8h             ; vmrun

    mov rax, [rsp+32]
    mov [rax+32],  rbx
    mov [rax+40],  rcx
    mov [rax+48],  rdx
    mov [rax+56],  rsi
    mov [rax+64],  rdi
    mov [rax+72],  rbp
    mov [rax+80],  r8
    mov [rax+88],  r9
    mov [rax+96],  r10
    mov [rax+104], r11
    mov [rax+112], r12
    mov [rax+120], r13
    mov [rax+128], r14
    mov [rax+136], r15

    mov rcx, rax
    mov rax, [rcx+0]
    db 0fh, 01h, 0dbh             ; vmsave guest_vmcb
    mov rax, [rcx+8]
    db 0fh, 01h, 0dah             ; vmload host_vmcb

    movdqa xmmword ptr [rsp+48],  xmm0
    movdqa xmmword ptr [rsp+64],  xmm1
    movdqa xmmword ptr [rsp+80],  xmm2
    movdqa xmmword ptr [rsp+96],  xmm3
    movdqa xmmword ptr [rsp+112], xmm4
    movdqa xmmword ptr [rsp+128], xmm5

    mov rcx, [rsp+32]
    call svm_handle_exit

    movdqa xmm0, xmmword ptr [rsp+48]
    movdqa xmm1, xmmword ptr [rsp+64]
    movdqa xmm2, xmmword ptr [rsp+80]
    movdqa xmm3, xmmword ptr [rsp+96]
    movdqa xmm4, xmmword ptr [rsp+112]
    movdqa xmm5, xmmword ptr [rsp+128]
    jmp resident_vmrun_loop
svm_resident_loop ENDP

; -----------------------------------------------------------------------------
; Bounded 3-phase isolated self-test entry (used by 'T' option)
; -----------------------------------------------------------------------------
svm_enter PROC
    pushfq
    cli
    push rbx
    push rbp
    push rsi
    push rdi
    push r12
    push r13
    push r14
    push r15
    push r9
    push r8
    push rdx
    push rcx
    mov rax, cr2
    push rax
    mov rax, dr6
    push rax
    mov rax, dr7
    push rax
    mov ecx, 0C0000080h
    rdmsr
    shl rdx, 32
    or rax, rdx
    push rax
    mov ecx, 0C0010117h
    rdmsr
    shl rdx, 32
    or rax, rdx
    push rax

    mov rax, [rsp+8]
    or rax, 1000h
    mov rdx, rax
    shr rdx, 32
    mov ecx, 0C0000080h
    wrmsr
    mov rax, [rsp+56]
    mov rdx, rax
    shr rdx, 32
    mov ecx, 0C0010117h
    wrmsr
    db 0fh,01h,0ddh
    mov rax, [rsp+48]
    db 0fh,01h,0dbh
    mov rax, [rsp+40]
    db 0fh,01h,0dbh
    mov rax, [rsp+64]
    mov rbx, [rax]
    mov rcx, [rax+8]
    mov rdx, [rax+16]
    mov rsi, [rax+24]
    mov rdi, [rax+32]
    mov rbp, [rax+40]
    mov r8, [rax+48]
    mov r9, [rax+56]
    mov r10, [rax+64]
    mov r11, [rax+72]
    mov r12, [rax+80]
    mov r13, [rax+88]
    mov r14, [rax+96]
    mov r15, [rax+104]
    mov rax, [rsp+40]
    db 0fh,01h,0dah
    db 0fh,01h,0d8h
    mov rax, [rsp+64]
    mov [rax], rbx
    mov [rax+8], rcx
    mov [rax+16], rdx
    mov [rax+24], rsi
    mov [rax+32], rdi
    mov [rax+40], rbp
    mov [rax+48], r8
    mov [rax+56], r9
    mov [rax+64], r10
    mov [rax+72], r11
    mov [rax+80], r12
    mov [rax+88], r13
    mov [rax+96], r14
    mov [rax+104], r15
    mov rax, [rsp+48]
    db 0fh,01h,0dah
    mov rax, [rsp+32]
    mov cr2, rax
    mov rax, [rsp+24]
    mov dr6, rax
    mov rax, [rsp+16]
    mov dr7, rax
    mov rax, [rsp]
    mov rdx, rax
    shr rdx, 32
    mov ecx, 0C0010117h
    wrmsr
    db 0fh,01h,0dch
    mov rax, [rsp+8]
    mov rdx, rax
    shr rdx, 32
    mov ecx, 0C0000080h
    wrmsr
    add rsp, 72
    pop r15
    pop r14
    pop r13
    pop r12
    pop rdi
    pop rsi
    pop rbp
    pop rbx
    popfq
    ret
svm_enter ENDP

; -----------------------------------------------------------------------------
; UINT64 cpu_read_dr(UINT32 idx) / void cpu_write_dr(UINT32 idx, UINT64 val)
; Accesses hardware DR0..DR3, DR6, DR7 from Ring -1 (DR4/DR5 ignored to avoid #UD).
; -----------------------------------------------------------------------------
cpu_read_dr PROC
    cmp ecx, 0
    jne chk_rdr1
    mov rax, dr0
    ret
chk_rdr1:
    cmp ecx, 1
    jne chk_rdr2
    mov rax, dr1
    ret
chk_rdr2:
    cmp ecx, 2
    jne chk_rdr3
    mov rax, dr2
    ret
chk_rdr3:
    cmp ecx, 3
    jne chk_rdr6
    mov rax, dr3
    ret
chk_rdr6:
    cmp ecx, 6
    jne chk_rdr7
    mov rax, dr6
    ret
chk_rdr7:
    cmp ecx, 7
    jne rdr_zero
    mov rax, dr7
    ret
rdr_zero:
    xor eax, eax
    ret
cpu_read_dr ENDP

cpu_write_dr PROC
    cmp ecx, 0
    jne chk_wdr1
    mov dr0, rdx
    ret
chk_wdr1:
    cmp ecx, 1
    jne chk_wdr2
    mov dr1, rdx
    ret
chk_wdr2:
    cmp ecx, 2
    jne chk_wdr3
    mov dr2, rdx
    ret
chk_wdr3:
    cmp ecx, 3
    jne chk_wdr6
    mov dr3, rdx
    ret
chk_wdr6:
    cmp ecx, 6
    jne chk_wdr7
    mov dr6, rdx
    ret
chk_wdr7:
    cmp ecx, 7
    jne wdr_done
    mov dr7, rdx
wdr_done:
    ret
cpu_write_dr ENDP

cpu_pause PROC
    pause
    ret
cpu_pause ENDP

consume_pending_nmi PROC
    pushfq
    cli
    db 0fh, 01h, 0dch             ; stgi (deliver & consume pending NMI via Host IDT vector 2)
    nop
    db 0fh, 01h, 0ddh             ; clgi
    popfq
    ret
consume_pending_nmi ENDP

__chkstk PROC
    ret
__chkstk ENDP

END
