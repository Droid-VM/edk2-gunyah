// SPDX-License-Identifier: BSD-2-Clause-Patent
// Three places in Windows' kernel need MediaTek GenieZone to behave as the architecture says, and no
// table or setting reaches them. They are changed in memory, after Windows' loader has verified and
// placed the kernel and before it runs:
//
//  - GenieZone sets CNTV_CTL_EL0.IMASK when the virtual timer expires. Windows acknowledges its
//    periodic clock interrupt by writing the compare register only, so the clock ticks once.
//  - GenieZone refuses a CPU_ON with a context_id. The CPU has started from its mailbox by the time
//    Windows makes the call (see GenieZoneWindowsDxe.c), so the result is taken as success.
//  - GenieZone ignores ICC_SGI1R_EL1.IRM, so an interrupt "to all but this CPU" reaches nobody.
//    HalpInterruptNoShorthand, a variable nothing sets on Arm, has Windows list the CPUs instead.
//
// The code is found by its instructions, not by its address. A kernel in which a pattern is missing
// or is found twice keeps that piece of code as it is.
#include <Uefi.h>
#include <IndustryStandard/PeImage.h>
#include <Library/BaseLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/PeCoffGetEntryPointLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include "KernelFixups.h"

typedef struct {
  UINT32    Value;
  UINT32    Mask;
} INSTRUCTION;

#define EXACT(Value)  { (Value), MAX_UINT32 }
#define ANY_BL        { 0x94000000, 0xFC000000 }
#define ANY_B         { 0x14000000, 0xFC000000 }

// The end of HalpGitAcknowledgeInterrupt: deadline = max (deadline + 10 periods < now ? now : deadline) + period
STATIC CONST INSTRUCTION  mTimerPattern[] = {
  EXACT (0xF9400A69),   // ldr  x9, [x19, #16]
  EXACT (0xD2800148),   // mov  x8, #10
  EXACT (0x9B085128),   // madd x8, x9, x8, x20
  EXACT (0xEB00011F),   // cmp  x8, x0
  EXACT (0x9A802288),   // csel x8, x20, x0, cs
  EXACT (0x8B090101),   // add  x1, x8, x9
  EXACT (0xAA1303E0),   // mov  x0, x19
  ANY_BL,               // bl   HalpGitWriteCompareRegister
  ANY_B,                // b    epilogue
  EXACT (0),            // padding
  EXACT (0)
};
#define TIMER_PATCH_INDEX  8

// PsciCpuOn, after the call into the hypervisor
STATIC CONST INSTRUCTION  mCpuOnPattern[] = {
  EXACT (0xD63F01E0),           // blr  x15
  EXACT (0x2A0003F3),           // mov  w19, w0
  { 0x34000013, 0xFF00001F },   // cbz  w19, epilogue
  EXACT (0x31001A7F)            // cmn  w19, #6
};
#define CPU_ON_PATCH_INDEX  1

// HalpInterruptSendIpi, where it decides how to reach all CPUs but this one
STATIC CONST INSTRUCTION  mSendIpiPattern[] = {
  EXACT (0xB940F509),           // ldr  w9, [x8, #244]
  { 0x36280009, 0xFFF8001F },   // tbz  w9, #5, use a target list
  { 0x90000009, 0x9F00001F },   // adrp x9, HalpInterruptNoShorthand
  { 0x39400129, 0xFFC003FF },   // ldrb w9, [x9, HalpInterruptNoShorthand]
  { 0x35000009, 0xFF00001F }    // cbnz w9, use a target list
};
#define SEND_IPI_ADRP_INDEX  2

/// The page an ADRP instruction in the image refers to. The image is not at its virtual address, but
/// its alignment is the same and the reference is relative.
STATIC
UINT8 *
AdrpTarget (
  IN UINT8         *Image,
  IN CONST UINT32  *Code
  )
{
  INT64  Pages;

  Pages = (INT32)((((*Code >> 5) & 0x7FFFF) << 13) | (((*Code >> 29) & 3) << 11)) >> 11;
  return Image + (((UINTN)Code - (UINTN)Image) & ~(UINTN)EFI_PAGE_MASK) + Pages * EFI_PAGE_SIZE;
}

/// The only match of a pattern in the image's executable sections, or NULL.
STATIC
UINT32 *
FindCode (
  IN UINT8              *Image,
  IN UINT32             ImageSize,
  IN CONST INSTRUCTION  *Pattern,
  IN UINTN              Count
  )
{
  EFI_IMAGE_NT_HEADERS64    *Nt;
  EFI_IMAGE_SECTION_HEADER  *Section;
  UINT32                    *Found;
  UINT32                    *Code;
  UINT32                    *End;
  UINTN                     Index;
  UINTN                     Word;

  Nt      = (EFI_IMAGE_NT_HEADERS64 *)(Image + ((EFI_IMAGE_DOS_HEADER *)Image)->e_lfanew);
  Section = (EFI_IMAGE_SECTION_HEADER *)((UINT8 *)&Nt->OptionalHeader + Nt->FileHeader.SizeOfOptionalHeader);
  Found   = NULL;

  for (Index = 0; Index < Nt->FileHeader.NumberOfSections; Index++, Section++) {
    if (((Section->Characteristics & EFI_IMAGE_SCN_MEM_EXECUTE) == 0) ||
        ((UINT64)Section->VirtualAddress + Section->Misc.VirtualSize > ImageSize) ||
        (Section->Misc.VirtualSize < Count * sizeof (UINT32)))
    {
      continue;
    }

    Code = (UINT32 *)(Image + Section->VirtualAddress);
    End  = Code + Section->Misc.VirtualSize / sizeof (UINT32) - Count;
    for ( ; Code <= End; Code++) {
      for (Word = 0; (Word < Count) && ((Code[Word] & Pattern[Word].Mask) == Pattern[Word].Value); Word++) {
      }

      if (Word == Count) {
        if (Found != NULL) {
          return NULL;
        }

        Found = Code;
      }
    }
  }

  return Found;
}

STATIC
VOID
PatchImage (
  IN UINT8    *Image,
  IN UINT32   ImageSize,
  IN BOOLEAN  CpusParked
  )
{
  UINT32  *Code;
  UINT32  *Ipi;
  UINT8   *NoShorthand;

  Code = FindCode (Image, ImageSize, mTimerPattern, ARRAY_SIZE (mTimerPattern));
  if (Code != NULL) {
    Code   += TIMER_PATCH_INDEX;
    Code[2] = 0x14000000 | ((Code[0] - 2) & 0x03FFFFFF);  // b    epilogue, from two words further on
    Code[1] = 0xD51BE328;                                 // msr  cntv_ctl_el0, x8
    Code[0] = 0xD2800028;                                 // mov  x8, #1
    WriteBackDataCacheRange (Code, 3 * sizeof (UINT32));
    InvalidateInstructionCacheRange (Code, 3 * sizeof (UINT32));
  }

  if (!CpusParked) {
    return;
  }

  // A second CPU that starts but gets no interrupts is worse than one that does not start: both or none.
  Code = FindCode (Image, ImageSize, mCpuOnPattern, ARRAY_SIZE (mCpuOnPattern));
  Ipi  = FindCode (Image, ImageSize, mSendIpiPattern, ARRAY_SIZE (mSendIpiPattern));
  if ((Code == NULL) || (Ipi == NULL)) {
    return;
  }

  NoShorthand = AdrpTarget (Image, &Ipi[SEND_IPI_ADRP_INDEX]) + ((Ipi[SEND_IPI_ADRP_INDEX + 1] >> 10) & 0xFFF);
  if ((NoShorthand < Image) || (NoShorthand >= Image + ImageSize)) {
    return;
  }

  *NoShorthand = 1;
  WriteBackDataCacheRange (NoShorthand, 1);

  Code   += CPU_ON_PATCH_INDEX;
  Code[0] = 0x52800013;                                   // mov  w19, #0
  WriteBackDataCacheRange (Code, sizeof (UINT32));
  InvalidateInstructionCacheRange (Code, sizeof (UINT32));
}

/// The size of the kernel image at this address, or 0 if there is none.
STATIC
UINT32
KernelImageSize (
  IN UINT8   *Image,
  IN UINT64  Available
  )
{
  EFI_IMAGE_NT_HEADERS64  *Nt;
  CONST CHAR8             *Pdb;
  UINT32                  Offset;

  Offset = ((EFI_IMAGE_DOS_HEADER *)Image)->e_lfanew;
  if ((((EFI_IMAGE_DOS_HEADER *)Image)->e_magic != EFI_IMAGE_DOS_SIGNATURE) ||
      (Offset > EFI_PAGE_SIZE - sizeof (*Nt)) || ((Offset & 3) != 0))
  {
    return 0;
  }

  Nt = (EFI_IMAGE_NT_HEADERS64 *)(Image + Offset);
  if ((Nt->Signature != EFI_IMAGE_NT_SIGNATURE) ||
      (Nt->FileHeader.Machine != IMAGE_FILE_MACHINE_ARM64) ||
      (Nt->OptionalHeader.Magic != EFI_IMAGE_NT_OPTIONAL_HDR64_MAGIC) ||
      (Nt->OptionalHeader.SizeOfImage > Available))
  {
    return 0;
  }

  Pdb = PeCoffLoaderGetPdbPointer (Image);
  if ((Pdb == NULL) || (AsciiStrCmp (Pdb, "ntkrnlmp.pdb") != 0)) {
    return 0;
  }

  return Nt->OptionalHeader.SizeOfImage;
}

VOID
FixUpWindowsKernel (
  IN VOID     *MapBuffer,
  IN UINTN    MapBufferSize,
  IN BOOLEAN  CpusParked
  )
{
  EFI_MEMORY_DESCRIPTOR  *Entry;
  UINT8                  *Page;
  UINT8                  *End;
  UINT32                 ImageSize;
  UINTN                  MapSize;
  UINTN                  MapKey;
  UINTN                  EntrySize;
  UINTN                  Offset;
  UINT32                 Version;

  MapSize = MapBufferSize;
  if (EFI_ERROR (gBS->GetMemoryMap (&MapSize, MapBuffer, &MapKey, &EntrySize, &Version))) {
    return;
  }

  for (Offset = 0; Offset < MapSize; Offset += EntrySize) {
    Entry = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)MapBuffer + Offset);
    // Windows' loader allocates with memory types of its own.
    if ((Entry->Type != EfiLoaderCode) && (Entry->Type != EfiLoaderData) && (Entry->Type < MEMORY_TYPE_OS_RESERVED_MIN)) {
      continue;
    }

    Page = (UINT8 *)(UINTN)Entry->PhysicalStart;
    End  = Page + EFI_PAGES_TO_SIZE ((UINTN)Entry->NumberOfPages);
    for ( ; Page < End; Page += EFI_PAGE_SIZE) {
      ImageSize = KernelImageSize (Page, End - Page);
      if (ImageSize != 0) {
        PatchImage (Page, ImageSize, CpusParked);
        return;
      }
    }
  }
}
