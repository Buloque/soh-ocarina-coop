; Entry of the Audio_ProcessNotes hook. The host is built with whole-program optimisation, so its caller may keep
; values in volatile registers across the call: preserve all of them around the C++ detour (the function is void).

EXTERN Coop_AudioProcessNotesDetour:PROC

.code

Coop_AudioProcessNotesThunk PROC FRAME
    push rax
    .pushreg rax
    push rcx
    .pushreg rcx
    push rdx
    .pushreg rdx
    push r8
    .pushreg r8
    push r9
    .pushreg r9
    push r10
    .pushreg r10
    push r11
    .pushreg r11
    sub rsp, 80h                    ; 20h shadow space + six XMM registers; rsp is 16-byte aligned here
    .allocstack 80h
    .endprolog

    movups xmmword ptr [rsp+20h], xmm0
    movups xmmword ptr [rsp+30h], xmm1
    movups xmmword ptr [rsp+40h], xmm2
    movups xmmword ptr [rsp+50h], xmm3
    movups xmmword ptr [rsp+60h], xmm4
    movups xmmword ptr [rsp+70h], xmm5

    call Coop_AudioProcessNotesDetour

    movups xmm0, xmmword ptr [rsp+20h]
    movups xmm1, xmmword ptr [rsp+30h]
    movups xmm2, xmmword ptr [rsp+40h]
    movups xmm3, xmmword ptr [rsp+50h]
    movups xmm4, xmmword ptr [rsp+60h]
    movups xmm5, xmmword ptr [rsp+70h]

    add rsp, 80h
    pop r11
    pop r10
    pop r9
    pop r8
    pop rdx
    pop rcx
    pop rax
    ret
Coop_AudioProcessNotesThunk ENDP

END
