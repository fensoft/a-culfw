/* ----------------------------------------------------------------------------
 *         ATMEL Microcontroller Software Support
 * ----------------------------------------------------------------------------
 * Copyright (c) 2008, Atmel Corporation
 *
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions are met:
 *
 * - Redistributions of source code must retain the above copyright notice,
 * this list of conditions and the disclaimer below.
 *
 * Atmel's name may not be used to endorse or promote products derived from
 * this software without specific prior written permission.
 *
 * DISCLAIMER: THIS SOFTWARE IS PROVIDED BY ATMEL "AS IS" AND ANY EXPRESS OR
 * IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 * MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NON-INFRINGEMENT ARE
 * DISCLAIMED. IN NO EVENT SHALL ATMEL BE LIABLE FOR ANY DIRECT, INDIRECT,
 * INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT
 * LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA,
 * OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF
 * LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING
 * NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE,
 * EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 * ----------------------------------------------------------------------------
 */

/*------------------------------------------------------------------------------
 *      Linker script for running in internal Flash on the AT91SAM7X256.
 *----------------------------------------------------------------------------*/

OUTPUT_FORMAT("elf32-littlearm", "elf32-littlearm", "elf32-littlearm")
OUTPUT_ARCH(arm)
ENTRY(entry)

MEMORY
{
    sram (W!RX) : ORIGIN = 0x200000, LENGTH = 0x10000
    flash (RX) : ORIGIN = 0x110000, LENGTH = 0x2FF00
}

SECTIONS
{  
    .fixed :
    {
        . = ALIGN(4);
        _sfixed = .;
        *(.text*)
        *(.rodata*)
        *(.data.__malloc_av_)
        *(.data.__malloc_trim_threshold)
        *(.data.__malloc_sbrk_base)
        *(.data.__ctype_ptr__)
        *(.data.__global_locale)
        . = ALIGN(4);
    } >flash

    /* Unwind tables. GCC 7 emits .ARM.extab / .ARM.exidx and neither script
       placed them, so the linker left them as orphans right after .fixed,
       where their LMA collided with .relocate's AT (_efixed).
       .ARM.exidx must be an output section of its own: it is SHF_LINK_ORDER,
       and ld refuses to mix ordered and unordered input sections in one output
       section. _efixed therefore moves to the end of it â€” it is the LMA
       .relocate is copied from, so it has to sit behind everything in flash. */
    .ARM.extab : {
        *(.ARM.extab* .gnu.linkonce.armextab.*)
    } >flash

    .ARM.exidx : {
        __exidx_start = .;
        *(.ARM.exidx*)
        __exidx_end = .;
        . = ALIGN(4);
        _efixed = .;
    } >flash

    .relocate : AT (_efixed)
    {
        . = ALIGN(4);
        _srelocate = .;
        *(.vectors)
        *(.ramfunc)
        *(.data .data.*)
        . = ALIGN(4);
        _erelocate = .;
    } >sram

    .bss (NOLOAD) : {
        _szero = .;
        *(.bss .bss.*)
        *(COMMON)
        . = ALIGN(4);
        _ezero = .;
    } >sram
    .watchdog_guard (DEFINED(CUBE_WATCHDOG_GUARD) ? 0x20f3a4 : ALIGN(4)) (NOLOAD) : {
        KEEP(*(.watchdog_guard))
    } >sram
    /* Optional fault record is not cleared by the application startup. */
    .diag_guard (DEFINED(CUBE_RETENTION) ? 0x20f3a4 : ALIGN(4)) (NOLOAD) : {
        KEEP(*(.diag_guard))
    } >sram
    .diag_noinit ((DEFINED(CUBE_RETENTION) || DEFINED(CUBE_DIAGNOSTICS)) ? 0x20f3b0 : ALIGN(4)) (NOLOAD) : {
        . = ALIGN(4);
        KEEP(*(.diag_crash))
        . = ALIGN(4);
    } >sram
    _bss_end = DEFINED(CUBE_WATCHDOG_GUARD) ? MAX(., 0x20f400) : . ;
    
    _sstack = 0x210000;
}
end = .;
ASSERT(LOADADDR(.relocate) + SIZEOF(.relocate) <= 0x13ff00, "Application overlaps authenticated manifest")
ASSERT(_bss_end <= 0x20f400, "Application leaves less than 3 KiB for stack")


ASSERT(!DEFINED(CUBE_RETENTION) || _ezero <= 0x20f3a4, "Application overlaps retained incident record")
ASSERT(!DEFINED(CUBE_RETENTION) || SIZEOF(.diag_noinit) == 80, "Retained incident ABI must be 80 bytes")
ASSERT(!DEFINED(CUBE_RETENTION) || SIZEOF(.diag_guard) == 12, "Retained boot guard ABI must be 12 bytes")

ASSERT(!DEFINED(CUBE_WATCHDOG_GUARD) || _ezero <= 0x20f3a4, "Application overlaps watchdog boot guard")
ASSERT(!DEFINED(CUBE_WATCHDOG_GUARD) || SIZEOF(.watchdog_guard) == 12, "Watchdog guard ABI must be12bytes")
ASSERT(!(DEFINED(CUBE_WATCHDOG_GUARD) && DEFINED(CUBE_RETENTION)), "Choose lean or diagnostic retention, not both")
ASSERT(!DEFINED(CUBE_DIAGNOSTICS) || (_ezero <= 0x20f3a4 && SIZEOF(.diag_noinit) == 80), "Diagnostic retention ABI mismatch")
