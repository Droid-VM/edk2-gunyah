// SPDX-License-Identifier: BSD-2-Clause-Patent
// What a parked CPU runs. The driver copies it to offset 0x800 of the CPU's 4 KiB mailbox page,
// the half the Arm parking protocol leaves to the firmware, and starts the CPU there with the MMU
// off. The OS half begins with the CPU ID (offset 0) and the jump address (offset 8).
#include <AArch64/AsmMacroLib.h>

// CNTKCTL_EL1: EVNTEN, and an event each time bit 15 of the counter rises.
#define EVENT_STREAM  ((1 << 2) | (15 << 4))

.global gParkedCpuCode
.global gParkedCpuCodeSize

ASM_FUNC(ParkedCpuCodeAnchor)
  .balign 16
gParkedCpuCode:
  adr   x4, gParkedCpuCode
  sub   x4, x4, #0x800          // the mailbox
  mrs   x6, cntkctl_el1
  mov   x7, #EVENT_STREAM
  msr   cntkctl_el1, x7         // so that wfe wakes without anybody sending an event
  isb
1:
  wfe
  ldr   w7, [x4]
  cmn   w7, #1                  // each CPU has a mailbox of its own, so any ID is this CPU's
  b.eq  1b
  dmb   sy
  ldr   x8, [x4, #8]
  cbz   x8, 1b
  str   xzr, [x4, #8]           // the protocol's acknowledgement
  dsb   sy
  msr   cntkctl_el1, x6
  ic    iallu
  dsb   sy
  isb
  mov   x0, x4                  // the entry state the OS expects: the mailbox in x0
  mov   x1, xzr
  mov   x2, xzr
  mov   x3, xzr
  br    x8
gParkedCpuCodeEnd:

  .balign 4
gParkedCpuCodeSize:
  .long gParkedCpuCodeEnd - gParkedCpuCode
