; SPDX-License-Identifier: GPL-3.0-only
; ============================================================
; x86-64 kernel entry (1.1-alpha-15-w). The UEFI loader (src/boot/uefi/loader.c + src/arch/x86_64/boot/handoff.c) copied the kernel to MW_KERNEL_BASE (0x900000), switched to an
; identity map of the first 4 GB and jumped to the first byte: this stub, in 64-bit long mode, interrupts off, RDI = the boot information.
; Its job: install a GDT of our own (the firmware's may be overwritten any moment), put the stack where the kernel expects it, clear .bss, call kmain().
; ============================================================
BITS 64
DEFAULT REL
[extern kmain]
[extern _bss_start]
[extern _bss_end]
[extern cpu_fault]

section .text
global _start
_start:
    cli
    lgdt [gdt64_ptr]
    push 0x08                       ; reload CS with the kernel's 64-bit code selector: a far return
    lea rax, [rel .cs_ok]
    push rax
    retfq
.cs_ok:
    mov ax, 0x10
    mov ds, ax
    mov es, ax
    mov ss, ax
    xor eax, eax
    mov fs, ax
    mov gs, ax
    mov esp, 0x180000               ; MW_STACK_TOP (src/arch/i386/mm/memmap.h): a hand-kept copy, an assembler cannot read a C header
    xor ebp, ebp
    lea rdi, [rel _bss_start]
    lea rcx, [rel _bss_end]
    sub rcx, rdi
    xor eax, eax
    cld
    rep stosb
    call kmain
.hang:
    cli
    hlt
    jmp .hang

; ---- CPU exception entry points. The CPU pushes an error code for vectors 8, 10-14, 17, 21 and 30; the other stubs push a 0, so every exception leaves the same frame:
; vector, error, rip, cs, rflags, rsp, ss. isr_common saves what cpu_fault() reports and hands it the SAME 13-word frame the i386 kernel builds with pushad
; (edi esi ebp esp ebx edx ecx eax, vector, error, eip, cs, eflags -- 32 bits each), so cpu_fault(), the program-fault hook and the error screen are the same code on both.
%macro ISR_NOERR 1
isr%1:
    push qword 0
    push qword %1
    jmp isr_common
%endmacro
%macro ISR_ERR 1
isr%1:
    push qword %1
    jmp isr_common
%endmacro
%assign i 0
%rep 32
  %if i = 8 || (i >= 10 && i <= 14) || i = 17 || i = 21 || i = 30
    ISR_ERR i
  %else
    ISR_NOERR i
  %endif
  %assign i i+1
%endrep
isr_common:
    push rax
    push rcx
    push rdx
    push rbx
    push rbp
    push rsi
    push rdi                        ; rsp -> rdi rsi rbp rbx rdx rcx rax | vector error rip cs rflags rsp ss
    cld
    sub rsp, 64                     ; the 13-word frame at rsp
    mov eax, [rsp + 64 + 0]   ; edi
    mov [rsp + 0], eax
    mov eax, [rsp + 64 + 8]   ; esi
    mov [rsp + 4], eax
    mov eax, [rsp + 64 + 16]  ; ebp
    mov [rsp + 8], eax
    lea rax, [rsp + 64 + 56 + 16 + 40]
    mov [rsp + 12], eax       ; esp (where the interrupted stack pointer was, close enough for a report)
    mov eax, [rsp + 64 + 24]  ; ebx
    mov [rsp + 16], eax
    mov eax, [rsp + 64 + 32]  ; edx
    mov [rsp + 20], eax
    mov eax, [rsp + 64 + 40]  ; ecx
    mov [rsp + 24], eax
    mov eax, [rsp + 64 + 48]  ; eax
    mov [rsp + 28], eax
    mov eax, [rsp + 64 + 56]  ; vector
    mov [rsp + 32], eax
    mov eax, [rsp + 64 + 64]  ; error
    mov [rsp + 36], eax
    mov eax, [rsp + 64 + 72]  ; eip
    mov [rsp + 40], eax
    mov eax, [rsp + 64 + 80]  ; cs
    mov [rsp + 44], eax
    mov eax, [rsp + 64 + 88]  ; eflags
    mov [rsp + 48], eax
    mov rdi, rsp
    and rsp, -16
    call cpu_fault
.stop:
    cli
    hlt
    jmp .stop

section .data
align 8
global isr_stub_table
isr_stub_table:
%assign i 0
%rep 32
    dq isr %+ i
  %assign i i+1
%endrep

; The GDT. null | 0x08 kernel code (64-bit) | 0x10 kernel data | 0x18 TSS (two slots, filled in by paging.c) | 0x2B user code (32-bit: ring-3 programs run in compatibility mode) | 0x33 user data.
global gdt64
align 16
gdt64:
    dq 0
    dq 0x00209A0000000000           ; present, DPL 0, code, execute/read, L = 1
    dq 0x0000920000000000           ; present, DPL 0, data, read/write
    dq 0, 0                         ; the TSS descriptor (16 bytes in long mode)
    dq 0x00CFFA000000FFFF           ; user code: present, DPL 3, execute/read, 32-bit, 4 GB
    dq 0x00CFF2000000FFFF           ; user data: present, DPL 3, read/write, 4 GB
gdt64_end:
gdt64_ptr:
    dw gdt64_end - gdt64 - 1
    dq gdt64
