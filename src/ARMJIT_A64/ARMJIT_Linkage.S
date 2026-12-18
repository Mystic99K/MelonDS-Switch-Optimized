/*
    Copyright 2016-2021 Arisotura, RSDuck

    This file is part of melonDS.

    melonDS is free software: you can redistribute it and/or modify it under
    the terms of the GNU General Public License as published by the Free
    Software Foundation, either version 3 of the License, or (at your option)
    any later version.

    melonDS is distributed in the hope that it will be useful, but WITHOUT ANY
    WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
    FOR A PARTICULAR PURPOSE. See the GNU General Public License for more details.

    You should have received a copy of the GNU General Public License along
    with melonDS. If not, see http://www.gnu.org/licenses/.
*/

#include "../ARMJIT_x64/ARMJIT_Offsets.h"

.text

#define RCPSR w27
#define RCycles w28
#define RCPU x29

.p2align 4,,15

#ifdef __APPLE__
.global _ARM_DispatchLoop
_ARM_DispatchLoop:
#else
.global ARM_DispatchLoop
ARM_DispatchLoop:
#endif
    stp x19, x20, [sp, #-160]!
    stp x21, x22, [sp, #16]
    stp x23, x24, [sp, #32]
    stp x25, x26, [sp, #48]
    stp x27, x28, [sp, #64]
    stp x29, x30, [sp, #80]

    stp x2, x5, [sp, #96]           // [sp+96]  = fastBlockLookup, [sp+104] = jitRXBase
    stp x6, x7, [sp, #112]          // [sp+112] = timestampPtr,    [sp+120] = targetPtr
    ldr w8, [x0, #ARM_Num_offset]
    stp w3, w4, [sp, #128]          // [sp+128] = lookupStart,     [sp+132] = lookupSize
    str w8, [sp, #136]              // [sp+136] = num
    str xzr, [sp, #144]             // [sp+144] = chainedExecCount

    mov RCPU, x0
    ldr RCycles, [RCPU, #ARM_Cycles_offset]
    ldr RCPSR, [RCPU, #ARM_CPSR_offset]

    br x1

.p2align 4,,15

#ifdef __APPLE__
.global _ARM_Ret
_ARM_Ret:
#else
.global ARM_Ret
ARM_Ret:
#endif
    // Flush RCycles into live *timestampPtr on every block transition so
    // timers, VCount, DMA, and I/O polling always see up-to-date timestamps.
    ldp x0, x1, [sp, #112]          // x0 = timestampPtr, x1 = targetPtr
    ldr x2, [x0]                    // x2 = *timestampPtr
    add x2, x2, RCycles, sxtw       // x2 += (s64)(s32)RCycles
    str x2, [x0]                    // *timestampPtr = x2
    mov RCycles, wzr                // RCycles = 0 (prevents double-add in C++)

    ldr w3, [RCPU, #ARM_StopExecution_offset]
    cbnz w3, .Lexit

    ldr x3, [x1]                    // x3 = live *targetPtr
    cmp x2, x3
    b.hs .Lexit

    ldr w0, [RCPU, #ARM_R15_offset]
    tst RCPSR, #0x20
    mov w1, #2
    mov w2, #4
    csel w1, w1, w2, ne
    sub w0, w0, w1                  // w0 = instrAddr

    ldp w1, w2, [sp, #128]          // w1 = lookupStart, w2 = lookupSize
    sub w3, w0, w1                  // w3 = offset
    cmp w3, w2
    b.hs .Lexit

    ldp x4, x5, [sp, #96]           // x4 = fastBlockLookup, x5 = jitRXBase
    lsr w3, w3, #1
    ldr x6, [x4, w3, uxtw #3]       // x6 = fastBlockLookup[offset >> 1]
    ldr w7, [sp, #136]              // w7 = num
    orr w0, w0, w7                  // w0 = instrAddr | num
    lsr x7, x6, #32
    cmp x7, w0, uxtw
    b.ne .Lexit

    ldr x8, [sp, #144]
    add x8, x8, #1
    str x8, [sp, #144]
    add x1, x5, w6, uxtw
    br x1

.Lexit:
    str RCycles, [RCPU, #ARM_Cycles_offset]
    str RCPSR, [RCPU, #ARM_CPSR_offset]
    ldr x0, [sp, #144]

    ldp x29, x30, [sp, #80]
    ldp x27, x28, [sp, #64]
    ldp x25, x26, [sp, #48]
    ldp x23, x24, [sp, #32]
    ldp x21, x22, [sp, #16]
    ldp x19, x20, [sp], #160

    ret

.p2align 4,,15

.global ARM_RestoreContext
ARM_RestoreContext:
    mov sp, x0

    ldp x0, x1, [sp]
    ldp x2, x3, [sp, #16]
    ldp x4, x5, [sp, #32]
    ldp x6, x7, [sp, #48]
    ldp x8, x9, [sp, #64]
    ldp x10, x11, [sp, #80]
    ldp x12, x13, [sp, #96]
    ldp x14, x15, [sp, #112]
    ldp x16, x17, [sp, #128]
    ldp x18, x19, [sp, #144]
    ldp x20, x21, [sp, #160]
    ldp x22, x23, [sp, #176]
    ldp x24, x25, [sp, #192]
    ldp x26, x27, [sp, #208]
    ldp x28, x29, [sp, #224]
    ldr x30, [sp, #240]

    ldp x17, x18, [sp, #248]
    mov sp, x17

    br x18
