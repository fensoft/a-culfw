/* ARM7 fault recorder: no stack access, calls, peripheral IO or auto reset.
 * Record words: r0-r12, exception LR, SPSR, CPSR, interrupted SP/LR, kind, seal.
 * ABT/UND bank SP is scratch; original registers are saved before clobbering.
 * Same-bank nested exception SP/LR cannot be recovered: export FFFFFFFF.
 * r8-r12 are the exception-visible (non-FIQ) bank, not interrupted FIQ registers.
 */
        .section .text
        .align 2
        .global cube_diag_arm_ready
cube_diag_arm_ready:
        bx      lr

cube_diag_undef:
        ldr     sp, =cube_diag_crash
        stmia   sp, {r0-r12}
        mov     r2, #1
        b       cube_diag_fault
cube_diag_prefetch:
        ldr     sp, =cube_diag_crash
        stmia   sp, {r0-r12}
        mov     r2, #2
        b       cube_diag_fault
cube_diag_data:
        ldr     sp, =cube_diag_crash
        stmia   sp, {r0-r12}
        mov     r2, #3
cube_diag_fault:
        str     lr, [sp, #52]
        mrs     r0, SPSR
        str     r0, [sp, #56]
        mrs     r1, CPSR
        str     r1, [sp, #60]
        str     r2, [sp, #72]
        mov     r3, sp
        orr     r2, r1, #0xc0
        msr     CPSR_c, r2
        mov     r2, #0
        str     r2, [r3, #76]    /* invalidate until complete */

        and     r2, r0, #31      /* interrupted processor mode */
        and     r0, r1, #31
        cmp     r2, r0
        beq     cube_diag_bank_unknown
        cmp     r2, #0x10        /* USER shares bank with privileged SYSTEM */
        moveq   r2, #0x1f
        cmp     r2, #0x1f
        beq     cube_diag_bank_read
        cmp     r2, #0x13
        beq     cube_diag_bank_read
        cmp     r2, #0x12
        beq     cube_diag_bank_read
        cmp     r2, #0x11
        beq     cube_diag_bank_read
        cmp     r2, #0x17
        beq     cube_diag_bank_read
        cmp     r2, #0x1b
        bne     cube_diag_bank_unknown
cube_diag_bank_read:
        orr     r2, r2, #0xc0    /* mask IRQ/FIQ in the temporary bank */
        msr     CPSR_c, r2
        mov     r4, sp
        mov     r5, lr
        orr     r2, r1, #0xc0
        msr     CPSR_c, r2
        b       cube_diag_bank_store
cube_diag_bank_unknown:
        mvn     r4, #0
        mvn     r5, #0
cube_diag_bank_store:
        str     r4, [r3, #64]
        str     r5, [r3, #68]
        ldr     r0, =CUBE_DIAG_SEAL
        mov     r1, #19
        mov     r2, r3
cube_diag_seal_loop:
        ldr     r4, [r2], #4
        eor     r0, r0, r4
        subs    r1, r1, #1
        bne     cube_diag_seal_loop
        str     r0, [r3, #76]
        .global cube_diag_halted
cube_diag_halted:
        b       cube_diag_halted
