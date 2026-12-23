/*
 * Copyright (c) 2015, Linaro Ltd. All rights reserved.
 *
 * SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/FdtLib.h>

STATIC
UINT64
ReadFdtU64 (
  IN CONST INT32  *Cells,
  IN INT32        NumCells
  )
{
  UINT64  Val;

  Val = (UINT32)Fdt32ToCpu (Cells[0]);
  if (NumCells == 2) {
    Val = (Val << 32) | (UINT32)Fdt32ToCpu (Cells[1]);
  }

  return Val;
}

STATIC
VOID
WriteFdtU64 (
  OUT INT32   *Cells,
  IN  INT32   NumCells,
  IN  UINT64  Val
  )
{
  if (NumCells == 2) {
    Cells[0] = (INT32)CpuToFdt32 ((UINT32)(Val >> 32));
    Cells[1] = (INT32)CpuToFdt32 ((UINT32)(Val & 0xFFFFFFFFULL));
  } else {
    Cells[0] = (INT32)CpuToFdt32 ((UINT32)(Val & 0xFFFFFFFFULL));
  }
}

//
// Locate the 64 MiB Gunyah-shared PCI BAR4 boot framebuffer so it is never
// exposed as SystemMemory (which would collide with PciHostBridgeDxe's
// PMemAbove4G aperture when Gunyah RM merges memparcels into /memory).
//
STATIC
BOOLEAN
FindPciBootFb (
  IN  CONST VOID  *DeviceTreeBlob,
  OUT UINT64      *FbBase,
  OUT UINT64      *FbSize
  )
{
  INT32        Node;
  INT32        SubNode;
  INT32        Length;
  INT32        AddrCells;
  INT32        SizeCells;
  CONST INT32  *Prop;
  CONST CHAR8  *Compat;
  UINT64       Base;
  UINT64       Size;

  Node = FdtPathOffset (DeviceTreeBlob, "/chosen");
  if (Node >= 0) {
    Prop = FdtGetProp (DeviceTreeBlob, Node, "droidvm,gpu-boot-fb", &Length);
    if ((Prop != NULL) && (Length == 16)) {
      Base = ReadFdtU64 (&Prop[0], 2);
      Size = ReadFdtU64 (&Prop[2], 2);
      if (Size > 0) {
        *FbBase = Base;
        *FbSize = Size;
        return TRUE;
      }
    }
  }

  Node = FdtPathOffset (DeviceTreeBlob, "/reserved-memory");
  if (Node >= 0) {
    Prop      = FdtGetProp (DeviceTreeBlob, Node, "#address-cells", &Length);
    AddrCells = ((Prop != NULL) && (Length == 4)) ? Fdt32ToCpu (*Prop) : 2;
    Prop      = FdtGetProp (DeviceTreeBlob, Node, "#size-cells", &Length);
    SizeCells = ((Prop != NULL) && (Length == 4)) ? Fdt32ToCpu (*Prop) : 2;
    if ((AddrCells >= 1) && (AddrCells <= 2) && (SizeCells >= 1) && (SizeCells <= 2)) {
      FdtForEachSubnode (SubNode, DeviceTreeBlob, Node) {
        Compat = FdtGetProp (DeviceTreeBlob, SubNode, "compatible", &Length);
        if ((Compat == NULL) ||
            (Length < (INT32)(sizeof ("droidvm,pci-boot-fb") - 1)) ||
            (CompareMem (Compat, "droidvm,pci-boot-fb", sizeof ("droidvm,pci-boot-fb") - 1) != 0))
        {
          continue;
        }

        Prop = FdtGetProp (DeviceTreeBlob, SubNode, "reg", &Length);
        if ((Prop != NULL) && (Length >= (AddrCells + SizeCells) * (INT32)sizeof (INT32))) {
          Base = ReadFdtU64 (&Prop[0], AddrCells);
          Size = ReadFdtU64 (&Prop[AddrCells], SizeCells);
          if (Size > 0) {
            *FbBase = Base;
            *FbSize = Size;
            return TRUE;
          }
        }
      }
    }
  }

  return FALSE;
}

BOOLEAN
FindMemnode (
  IN  VOID    *DeviceTreeBlob,
  OUT UINT64  *SystemMemoryBase,
  OUT UINT64  *SystemMemorySize,
  IN  UINT64  FirmwareBase
  )
{
  INT32        MemoryNode;
  INT32        AddressCells;
  INT32        SizeCells;
  INT32        Length;
  CONST INT32  *Prop;
  INT32        Cells;
  INT32        Index;
  UINT64       Base;
  UINT64       Size;
  UINT64       FbBase;
  UINT64       FbSize;
  BOOLEAN      HasPciBootFb;

  if (FdtCheckHeader (DeviceTreeBlob) != 0) {
    return FALSE;
  }

  //
  // Look for a node called "memory" at the lowest level of the tree
  //
  MemoryNode = FdtPathOffset (DeviceTreeBlob, "/memory");
  if (MemoryNode <= 0) {
    return FALSE;
  }

  //
  // Retrieve the #address-cells and #size-cells properties
  // from the root node, or use the default if not provided.
  //
  AddressCells = 1;
  SizeCells    = 1;

  Prop = FdtGetProp (DeviceTreeBlob, 0, "#address-cells", &Length);
  if (Length == 4) {
    AddressCells = Fdt32ToCpu (*Prop);
  }

  Prop = FdtGetProp (DeviceTreeBlob, 0, "#size-cells", &Length);
  if (Length == 4) {
    SizeCells = Fdt32ToCpu (*Prop);
  }

  //
  // Select the RAM bank containing the loaded firmware. A lower-address
  // framebuffer or shared region may precede RAM in crosvm's /memory node.
  //
  Prop = FdtGetProp (DeviceTreeBlob, MemoryNode, "reg", &Length);

  if ((AddressCells < 1) || (AddressCells > 2) ||
      (SizeCells < 1) || (SizeCells > 2)) {
    return FALSE;
  }

  Cells = AddressCells + SizeCells;
  if ((Prop == NULL) || (Length < Cells * sizeof (INT32)) ||
      ((Length % (Cells * sizeof (INT32))) != 0)) {
    return FALSE;
  }

  HasPciBootFb = FindPciBootFb (DeviceTreeBlob, &FbBase, &FbSize);

  for (Index = 0; Index < Length / sizeof (INT32); Index += Cells) {
    Base = ReadFdtU64 (&Prop[Index], AddressCells);
    Size = ReadFdtU64 (&Prop[Index + AddressCells], SizeCells);

    // Subtraction avoids overflowing Base + Size for malformed ranges.
    if ((FirmwareBase >= Base) && (FirmwareBase - Base < Size)) {
      if (HasPciBootFb) {
        UINT64  BankEnd = Base + Size;
        UINT64  FbEnd   = FbBase + FbSize;

        if ((FbBase < BankEnd) && (FbEnd > Base)) {
          if (FbBase > FirmwareBase) {
            Size = FbBase - Base;
          } else if (FbEnd <= FirmwareBase) {
            Base = FbEnd;
            Size = BankEnd - Base;
          }
        }
      }

      *SystemMemoryBase = Base;
      *SystemMemorySize = Size;
      return TRUE;
    }
  }

  return FALSE;
}

VOID
CopyFdt (
  IN    VOID  *FdtDest,
  IN    VOID  *FdtSource
  )
{
  INT32        MemoryNode;
  INT32        FramebufferNode;
  INT32        Length;
  INT32        FramebufferLength;
  INT32        AddressCells;
  INT32        SizeCells;
  INT32        Cells;
  INT32        Index;
  INT32        Kept;
  CONST INT32  *Prop;
  CONST INT32  *FramebufferReg;
  INT32        MemoryReg[256];
  UINT64       FbBase;
  UINT64       FbSize;
  BOOLEAN      HasPciBootFb;
  BOOLEAN      Modified;

  FdtPack (FdtSource);
  FdtOpenInto (FdtSource, FdtDest, FdtTotalSize (FdtSource) + 256);

  // A standalone simple-framebuffer allocation is device memory, not RAM.
  // Remove only exact matching banks; a framebuffer carved out of a larger
  // RAM bank (as on Gunyah) must leave that bank intact.
  // For a Gunyah PCI BAR4 boot framebuffer (droidvm,gpu-boot-fb / droidvm,pci-boot-fb),
  // subtract it from any overlapping /memory bank (trimming or splitting the bank)
  // because Gunyah RM merges memparcels into /memory and PciHostBridgeDxe requires
  // PMemAbove4G not to overlap GCD SystemMemory.
  Prop = FdtGetProp (FdtDest, 0, "#address-cells", &Length);
  AddressCells = ((Prop != NULL) && (Length == 4)) ? Fdt32ToCpu (*Prop) : 1;
  Prop = FdtGetProp (FdtDest, 0, "#size-cells", &Length);
  SizeCells = ((Prop != NULL) && (Length == 4)) ? Fdt32ToCpu (*Prop) : 1;
  if ((AddressCells < 1) || (AddressCells > 2) ||
      (SizeCells < 1) || (SizeCells > 2)) {
    FdtPack (FdtDest);
    return;
  }

  Cells = AddressCells + SizeCells;
  MemoryNode = FdtPathOffset (FdtDest, "/memory");
  Prop = FdtGetProp (FdtDest, MemoryNode, "reg", &Length);
  if ((Prop == NULL) || (Length <= 0) || (Length > sizeof (MemoryReg)) ||
      ((Length % (Cells * sizeof (INT32))) != 0)) {
    FdtPack (FdtDest);
    return;
  }

  HasPciBootFb = FindPciBootFb (FdtDest, &FbBase, &FbSize);
  Modified     = FALSE;
  Kept         = 0;

  for (Index = 0; Index < Length / sizeof (INT32); Index += Cells) {
    UINT64  BankBase;
    UINT64  BankSize;
    UINT64  BankEnd;

    FramebufferNode = -1;
    while ((FramebufferNode = FdtNodeOffsetByCompatible (
              FdtDest, FramebufferNode, "simple-framebuffer")) >= 0) {
      // Only root-level nodes share the root's reg cell encoding.
      if (FdtParentOffset (FdtDest, FramebufferNode) != 0) {
        continue;
      }

      FramebufferReg = FdtGetProp (FdtDest, FramebufferNode, "reg", &FramebufferLength);
      if ((FramebufferReg != NULL) &&
          (FramebufferLength == Cells * sizeof (INT32)) &&
          (CompareMem (&Prop[Index], FramebufferReg, FramebufferLength) == 0)) {
        break;
      }
    }

    if (FramebufferNode >= 0) {
      Modified = TRUE;
      continue;
    }

    BankBase = ReadFdtU64 (&Prop[Index], AddressCells);
    BankSize = ReadFdtU64 (&Prop[Index + AddressCells], SizeCells);
    BankEnd  = BankBase + BankSize;

    if (HasPciBootFb && (FbBase < BankEnd) && (FbBase + FbSize > BankBase)) {
      UINT64  FbEnd = FbBase + FbSize;

      Modified = TRUE;
      if ((FbBase > BankBase) && (Kept + Cells <= (INT32)(sizeof (MemoryReg) / sizeof (MemoryReg[0])))) {
        WriteFdtU64 (&MemoryReg[Kept], AddressCells, BankBase);
        WriteFdtU64 (&MemoryReg[Kept + AddressCells], SizeCells, FbBase - BankBase);
        Kept += Cells;
      }
      if ((FbEnd < BankEnd) && (Kept + Cells <= (INT32)(sizeof (MemoryReg) / sizeof (MemoryReg[0])))) {
        WriteFdtU64 (&MemoryReg[Kept], AddressCells, FbEnd);
        WriteFdtU64 (&MemoryReg[Kept + AddressCells], SizeCells, BankEnd - FbEnd);
        Kept += Cells;
      }
    } else if (Kept + Cells <= (INT32)(sizeof (MemoryReg) / sizeof (MemoryReg[0]))) {
      CopyMem (&MemoryReg[Kept], &Prop[Index], Cells * sizeof (INT32));
      Kept += Cells;
    }
  }

  if (Modified && (Kept > 0)) {
    FdtSetProp (FdtDest, MemoryNode, "reg", MemoryReg, Kept * sizeof (INT32));
  }

  FdtPack (FdtDest);
}
