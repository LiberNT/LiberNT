; SPDX-License-Identifier: GPL-2.0-or-later
; Build with nasm -f bin smp32.asm -o smp32.img and pad to 1440 KiB.
; Boot as a floppy with BIOS and two vCPUs. Capture both markers on COM1.
; The BSP's second marker requires the AP to enter paged protected mode
; and publish its result in shared RAM after receiving INIT/SIPI.
bits 16
org 0x7c00
    cli
    cld
    xor ax,ax
    mov ds,ax
    mov es,ax
    mov ss,ax
    mov sp,0x7c00
    mov si,ap_start
    mov di,0x8000
    mov cx,ap_end-ap_start
    rep movsb
    lgdt [gdtr]
    mov eax,cr0
    or eax,1
    mov cr0,eax
    jmp dword 8:bsp_pm
align 8
gdt:
    dq 0, 0x00cf9a000000ffff, 0x00cf92000000ffff
gdtr: dw $-gdt-1
      dd gdt
bits 32
bsp_pm:
    mov ax,16
    mov ds,ax
    mov es,ax
    mov ss,ax
    mov esp,0x7000
    xor eax,eax
    mov edi,0x9000
    mov ecx,1024
    rep stosd
    mov dword [0x9000],0x83
    mov dword [0x9000+0x3fb*4],0xfec00093
    call page_on
    mov esi,bsp_ok
    call print
    mov dword [0xfee000f0],0x1ff
    mov dword [0xfee00310],0x01000000
    mov eax,0xc500
    call ipi
    mov eax,0x8500
    call ipi
    mov eax,0x4608
    call ipi
.wait:
    cmp dword [0x6000],0x53504d32
    jne .wait
    mov esi,smp_ok
    call print
    hlt
    jmp $
ipi:
    mov [0xfee00300],eax
.wait:
    test dword [0xfee00300],0x1000
    jnz .wait
    ret
page_on:
    ; Exercise the CR0 transition and cache instruction used by Linux startup.
    mov eax,cr0
    or eax,0x50022
    mov cr0,eax
    wbinvd
    mov eax,cr4
    or eax,0x10
    mov cr4,eax
    mov eax,0x9000
    mov cr3,eax
    mov eax,cr0
    or eax,0x80000000
    mov cr0,eax
    ret
print:
    mov dx,0x3fd
    in al,dx
    test al,0x20
    jz print
    lodsb
    test al,al
    jz .done
    mov dx,0x3f8
    out dx,al
    jmp print
.done:
    ret
bits 16
ap_start:
    cli
    xor ax,ax
    mov ds,ax
    lgdt [gdtr]
    mov eax,cr0
    or eax,1
    mov cr0,eax
    jmp dword 8:(0x8000+ap_pm-ap_start)
bits 32
ap_pm:
    mov ax,16
    mov ds,ax
    mov ss,ax
    mov esp,0x6800
    mov eax,page_on
    call eax
    mov dword [0x6000],0x53504d32
    hlt
    jmp $
ap_end:
bsp_ok: db 'LIBERNT_VBOX_GUEST_32BIT_PAGING_OK',13,10,0
smp_ok: db 'LIBERNT_VBOX_GUEST_SMP32_OK',13,10,0
times 510-($-$$) db 0
dw 0xaa55
