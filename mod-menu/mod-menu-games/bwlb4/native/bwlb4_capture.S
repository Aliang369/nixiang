// bwlb4_capture.S — 保留全部 AAPCS64 参数寄存器的捕获转发桩。
// Dobby 进入本桩后：读 [x0+0x28] 的 Lua 状态句柄，调用 C 助手登记，
// 恢复 x0..x8、q0..q7、x18、x29/x30 后尾跳原函数 trampoline。
    .text
    .align 2
    .global bwlb4_capture_lua
    .type bwlb4_capture_lua, %function
bwlb4_capture_lua:
    sub sp, sp, #0xe0
    stp x0, x1, [sp, #0x00]
    stp x2, x3, [sp, #0x10]
    stp x4, x5, [sp, #0x20]
    stp x6, x7, [sp, #0x30]
    str x8, [sp, #0x40]
    stp x29, x30, [sp, #0x48]
    str x18, [sp, #0x58]
    stp q0, q1, [sp, #0x60]
    stp q2, q3, [sp, #0x70]
    stp q4, q5, [sp, #0x80]
    stp q6, q7, [sp, #0x90]
    ldr x0, [sp, #0x00]
    cbz x0, .Lbwlb4_capture_skip
    ldr x0, [x0, #0x28]
    cbz x0, .Lbwlb4_capture_skip
    bl bwlb4_on_capture
.Lbwlb4_capture_skip:
    ldp q6, q7, [sp, #0x90]
    ldp q4, q5, [sp, #0x80]
    ldp q2, q3, [sp, #0x70]
    ldp q0, q1, [sp, #0x60]
    ldr x18, [sp, #0x58]
    ldp x29, x30, [sp, #0x48]
    ldr x8, [sp, #0x40]
    ldp x6, x7, [sp, #0x30]
    ldp x4, x5, [sp, #0x20]
    ldp x2, x3, [sp, #0x10]
    ldp x0, x1, [sp, #0x00]
    add sp, sp, #0xe0
    adrp x16, g_bwlb4_orig_capture
    ldr x16, [x16, :lo12:g_bwlb4_orig_capture]
    br x16
    .size bwlb4_capture_lua, .-bwlb4_capture_lua
    .section .note.GNU-stack,"",%progbits
