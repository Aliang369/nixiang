// yujian_capture.S — 保留全部 AAPCS64 参数寄存器，供 C 助手按抓点修改 HurtInfo 的五个 double。
// Dobby 进入本桩后保存 x0..x8/q0..q7；C 助手只改保存的 q0..q4，随后恢复并尾跳原函数 trampoline。
    .text
    .align 2
    .global yujian_hurtinfo_hook
    .type yujian_hurtinfo_hook, %function
yujian_hurtinfo_hook:
    sub sp, sp, #0xe0
    stp x0, x1, [sp, #0x00]
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    str x8, [sp, #0x40]
    stp x29, x30, [sp, #0x48]
    str x18, [sp, #0x58]
    stp q0, q1, [sp, #0x60]
    stp q2, q3, [sp, #0x80]
    stp q4, q5, [sp, #0xa0]
    stp q6, q7, [sp, #0xc0]
    mov x0, sp
    bl yujian_on_hurtinfo
    ldp q6, q7, [sp, #0xc0]
    ldp q4, q5, [sp, #0xa0]
    ldp q2, q3, [sp, #0x80]
    ldp q0, q1, [sp, #0x60]
    ldr x18, [sp, #0x58]
    ldp x29, x30, [sp, #0x48]
    ldr x8, [sp, #0x40]
    ldp x6, x7, [sp, #0x30]
    ldp x4, x5, [sp, #0x20]
    ldp x2, x3, [sp, #0x10]
    ldp x0, x1, [sp, #0x00]
    add sp, sp, #0xe0
    adrp x16, g_yujian_orig_hurtinfo
    ldr x16, [x16, :lo12:g_yujian_orig_hurtinfo]
    br x16
    .size yujian_hurtinfo_hook, .-yujian_hurtinfo_hook
    .section .note.GNU-stack,"",%progbits
