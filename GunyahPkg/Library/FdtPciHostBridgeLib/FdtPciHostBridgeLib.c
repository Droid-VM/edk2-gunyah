/** @file
  PCI Host Bridge Library instance for pci-cam-generic DT nodes

  Copyright (c) 2016, Linaro Ltd. All rights reserved.<BR>

  SPDX-License-Identifier: BSD-2-Clause-Patent

**/
#include <PiDxe.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PcdLib.h>
#include <Library/PciHostBridgeLib.h>
#include <Library/PciHostBridgeUtilityLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include <Protocol/FdtClient.h>
#include <Protocol/PciRootBridgeIo.h>
#include <Protocol/PciHostBridgeResourceAllocation.h>

#include <Library/ArmLib.h>

//
// We expect the "ranges" property of "pci-host-cam-generic" to consist of
// records like this.
//
#pragma pack (1)
typedef struct {
  UINT32    Type;
  UINT64    ChildBase;
  UINT64    CpuBase;
  UINT64    Size;
} DTB_PCI_HOST_RANGE_RECORD;
#pragma pack ()

#define DTB_PCI_HOST_RANGE_RELOCATABLE   BIT31
#define DTB_PCI_HOST_RANGE_PREFETCHABLE  BIT30
#define DTB_PCI_HOST_RANGE_ALIASED       BIT29
#define DTB_PCI_HOST_RANGE_MMIO32        BIT25
#define DTB_PCI_HOST_RANGE_MMIO64        (BIT25 | BIT24)
#define DTB_PCI_HOST_RANGE_IO            BIT24
#define DTB_PCI_HOST_RANGE_TYPEMASK      (BIT25 | BIT24)
#define DTB_PCI_HOST_RANGE_PREFETCHABLE  BIT30

STATIC
EFI_STATUS
MapGcdMmioSpace (
  IN    UINT64  Base,
  IN    UINT64  Size
  )
{
  EFI_STATUS  Status;

  Status = gDS->AddMemorySpace (
                  EfiGcdMemoryTypeMemoryMappedIo,
                  Base,
                  Size,
                  EFI_MEMORY_UC
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_ERROR,
      "%a: failed to add GCD memory space for region [0x%Lx+0x%Lx)\n",
      __func__,
      Base,
      Size
      ));
    return Status;
  }

  Status = gDS->SetMemorySpaceAttributes (Base, Size, EFI_MEMORY_UC);
  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_ERROR,
      "%a: failed to set memory space attributes for region [0x%Lx+0x%Lx)\n",
      __func__,
      Base,
      Size
      ));
  }

  return Status;
}

STATIC
VOID
ExcludeGoldfishBatteryFromMmio32 (
  IN     FDT_CLIENT_PROTOCOL  *FdtClient,
  IN OUT UINT64               *Mmio32Base,
  IN OUT UINT64               *Mmio32Size
  )
{
  EFI_STATUS    Status;
  INT32         BatNode;
  CONST UINT64  *Reg;
  UINT32        RegSize;
  UINT64        BatBase;
  UINT64        BatSize;
  UINT64        BatEnd;
  UINT64        MmioEnd;
  UINT64        AlignedEnd;
  UINT64        Delta;

  Status = FdtClient->FindCompatibleNode (
                        FdtClient,
                        "google,goldfish-battery",
                        &BatNode
                        );
  if (EFI_ERROR (Status)) {
    return;
  }

  Status = FdtClient->GetNodeProperty (
                        FdtClient,
                        BatNode,
                        "reg",
                        (CONST VOID **)&Reg,
                        &RegSize
                        );
  if (EFI_ERROR (Status) || (RegSize < 2 * sizeof (UINT64))) {
    return;
  }

  BatBase = SwapBytes64 (Reg[0]);
  BatSize = SwapBytes64 (Reg[1]);
  if (BatSize == 0) {
    return;
  }

  BatEnd  = BatBase + BatSize;
  MmioEnd = *Mmio32Base + *Mmio32Size;
  if ((BatEnd <= *Mmio32Base) || (BatBase >= MmioEnd)) {
    return;
  }

  //
  // crosvm allocates goldfish_battery from low_mmio (inside the 32-bit PCI
  // MMIO aperture). Shift the PCI MMIO32 base above it so PciBusDxe never
  // assigns a PCI BAR overlapping the battery page (which causes crosvm's
  // mmio_bus.insert() to fail with Overlap and leave the PCI BAR unmapped).
  //
  AlignedEnd = ALIGN_VALUE (BatEnd, SIZE_1MB);
  if (AlignedEnd < MmioEnd) {
    Delta        = AlignedEnd - *Mmio32Base;
    *Mmio32Base += Delta;
    *Mmio32Size -= Delta;
    DEBUG ((
      DEBUG_INFO,
      "%a: excluded goldfish_battery [0x%Lx+0x%Lx) from PCI Mem32 -> [0x%Lx+0x%Lx)\n",
      __func__,
      BatBase,
      BatSize,
      *Mmio32Base,
      *Mmio32Size
      ));
  }
}

STATIC
EFI_STATUS
ProcessPciHost (
  OUT  UINT64  *IoBase,
  OUT  UINT64  *IoSize,
  OUT  UINT64  *Mmio32Base,
  OUT  UINT64  *Mmio32Size,
  OUT  UINT64  *Mmio64Base,
  OUT  UINT64  *Mmio64Size,
  OUT  UINT64  *PMmio64Base,
  OUT  UINT64  *PMmio64Size,
  OUT  UINT32  *BusMin,
  OUT  UINT32  *BusMax
  )
{
  FDT_CLIENT_PROTOCOL  *FdtClient;
  INT32                Node;
  UINT64               ConfigBase, ConfigSize;
  CONST VOID           *Prop;
  UINT32               Len;
  UINT32               RecordIdx;
  EFI_STATUS           Status;
  UINT64               IoTranslation;
  UINT64               Mmio32Translation;
  UINT64               Mmio64Translation;
  UINT64               AddressLimit;
  CONST CHAR8          *RootType;

  //
  // The following output arguments are initialized only in
  // order to suppress '-Werror=maybe-uninitialized' warnings
  // *incorrectly* emitted by some gcc versions.
  //
  *IoBase      = 0;
  *Mmio32Base  = 0;
  *Mmio64Base  = MAX_UINT64;
  *PMmio64Base = MAX_UINT64;
  *BusMin      = 0;
  *BusMax      = 0;

  //
  // *IoSize, *Mmio##Size and IoTranslation are initialized to zero because the
  // logic below requires it. However, since they are also affected by the issue
  // reported above, they are initialized early.
  //
  *IoSize       = 0;
  *Mmio32Size   = 0;
  *Mmio64Size   = 0;
  *PMmio64Size  = 0;
  IoTranslation = 0;

  //
  // Clamp MMIO ranges to the CPU's physical address space.
  //
  AddressLimit = LShiftU64 (1ULL, ArmGetPhysicalAddressBits ());

  Status = gBS->LocateProtocol (
                  &gFdtClientProtocolGuid,
                  NULL,
                  (VOID **)&FdtClient
                  );
  ASSERT_EFI_ERROR (Status);

  RootType = "CAM";
  Status = FdtClient->FindCompatibleNode (
                        FdtClient,
                        "pci-host-cam-generic",
                        &Node
                        );
  if (EFI_ERROR (Status)) {
    RootType = "ECAM";
    Status = FdtClient->FindCompatibleNode (
                          FdtClient,
                          "pci-host-ecam-generic",
                          &Node
                          );
  }
  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_INFO,
      "%a: No 'pci-host-cam-generic' or 'pci-host-ecam-generic' compatible DT node found\n",
      __func__
      ));
    return EFI_NOT_FOUND;
  }

  Status = FdtClient->GetNodeProperty (FdtClient, Node, "reg", &Prop, &Len);
  if (EFI_ERROR (Status) || (Len != 2 * sizeof (UINT64))) {
    DEBUG ((
      DEBUG_ERROR,
      "%a: 'reg' property not found or invalid\n",
      __func__
      ));
    return EFI_PROTOCOL_ERROR;
  }

  //
  // Fetch the CAM config window.
  //
  ConfigBase = SwapBytes64 (((CONST UINT64 *)Prop)[0]);
  ConfigSize = SwapBytes64 (((CONST UINT64 *)Prop)[1]);

  //
  // Fetch the bus range (note: inclusive).
  //
  Status = FdtClient->GetNodeProperty (
                        FdtClient,
                        Node,
                        "bus-range",
                        &Prop,
                        &Len
                        );
  if (EFI_ERROR (Status) || (Len != 2 * sizeof (UINT32))) {
    DEBUG ((
      DEBUG_ERROR,
      "%a: 'bus-range' not found or invalid\n",
      __func__
      ));
    return EFI_PROTOCOL_ERROR;
  }

  *BusMin = SwapBytes32 (((CONST UINT32 *)Prop)[0]);
  *BusMax = SwapBytes32 (((CONST UINT32 *)Prop)[1]);

  //
  // Sanity check: the config space must accommodate all 256 register bytes of
  // all 8 functions of all 32 devices of all buses (CAM: 256 bytes per function).
  //
  if ((*BusMax < *BusMin) || (*BusMax - *BusMin == MAX_UINT32) ||
      (DivU64x32 (ConfigSize, 256 * 8 * 32) < *BusMax - *BusMin + 1))
  {
    DEBUG ((
      DEBUG_ERROR,
      "%a: invalid 'bus-range' and/or 'reg'\n",
      __func__
      ));
    return EFI_PROTOCOL_ERROR;
  }

  //
  // Iterate over "ranges".
  //
  Status = FdtClient->GetNodeProperty (FdtClient, Node, "ranges", &Prop, &Len);
  if (EFI_ERROR (Status) || (Len == 0) ||
      (Len % sizeof (DTB_PCI_HOST_RANGE_RECORD) != 0))
  {
    DEBUG ((DEBUG_ERROR, "%a: 'ranges' not found or invalid\n", __func__));
    return EFI_PROTOCOL_ERROR;
  }

  for (RecordIdx = 0; RecordIdx < Len / sizeof (DTB_PCI_HOST_RANGE_RECORD);
       ++RecordIdx)
  {
    CONST DTB_PCI_HOST_RANGE_RECORD  *Record;

    Record = (CONST DTB_PCI_HOST_RANGE_RECORD *)Prop + RecordIdx;
    switch (SwapBytes32 (Record->Type) & DTB_PCI_HOST_RANGE_TYPEMASK) {
      case DTB_PCI_HOST_RANGE_IO:
        *IoBase       = SwapBytes64 (Record->ChildBase);
        *IoSize       = SwapBytes64 (Record->Size);
        IoTranslation = SwapBytes64 (Record->CpuBase) - *IoBase;

        ASSERT (PcdGet64 (PcdPciIoTranslation) == IoTranslation);
        break;

      case DTB_PCI_HOST_RANGE_MMIO32:
        *Mmio32Base       = SwapBytes64 (Record->ChildBase);
        *Mmio32Size       = SwapBytes64 (Record->Size);
        Mmio32Translation = SwapBytes64 (Record->CpuBase) - *Mmio32Base;

        if ((*Mmio32Base > MAX_UINT32) || (*Mmio32Size > MAX_UINT32) ||
            (*Mmio32Base + *Mmio32Size > SIZE_4GB))
        {
          DEBUG ((DEBUG_ERROR, "%a: MMIO32 space invalid\n", __func__));
          return EFI_PROTOCOL_ERROR;
        }

        ASSERT (PcdGet64 (PcdPciMmio32Translation) == Mmio32Translation);

        if (Mmio32Translation != 0) {
          DEBUG ((
            DEBUG_ERROR,
            "%a: unsupported nonzero MMIO32 translation "
            "0x%Lx\n",
            __func__,
            Mmio32Translation
            ));
          return EFI_UNSUPPORTED;
        }

        break;

      case DTB_PCI_HOST_RANGE_MMIO64:
      {
        UINT64  RangeBase;
        UINT64  RangeSize;
        UINT64  RangeTranslation;

        RangeBase        = SwapBytes64 (Record->ChildBase);
        RangeSize        = SwapBytes64 (Record->Size);
        RangeTranslation = SwapBytes64 (Record->CpuBase) - RangeBase;

        if (RangeTranslation != 0) {
          DEBUG ((
            DEBUG_ERROR,
            "%a: unsupported nonzero MMIO64 translation "
            "0x%Lx\n",
            __func__,
            RangeTranslation
            ));
          return EFI_UNSUPPORTED;
        }

        //
        // If this 64-bit typed range fits entirely within 4GB and we have
        // no MMIO32 range yet, use it as the MMIO32 range. Some DTs mark
        // sub-4GB ranges with the 64-bit space type.
        //
        if ((*Mmio32Size == 0) &&
            (RangeBase <= MAX_UINT32) && (RangeSize <= MAX_UINT32) &&
            (RangeBase + RangeSize <= SIZE_4GB))
        {
          *Mmio32Base       = RangeBase;
          *Mmio32Size       = RangeSize;
          Mmio32Translation = RangeTranslation;

          ASSERT (PcdGet64 (PcdPciMmio32Translation) == Mmio32Translation);

          DEBUG ((
            DEBUG_INFO,
            "%a: promoting MMIO64 range [0x%Lx+0x%Lx) to MMIO32\n",
            __func__,
            RangeBase,
            RangeSize
            ));
        } else if (RangeBase < SIZE_4GB) {
          //
          // The range starts below 4GB but extends above it. Trim the
          // below-4GB portion so MemAbove4G.Base >= 4GB as required.
          //
          UINT64  Trim;

          Trim = SIZE_4GB - RangeBase;
          if (Trim < RangeSize) {
            *Mmio64Base       = SIZE_4GB;
            *Mmio64Size       = RangeSize - Trim;
            Mmio64Translation = RangeTranslation;

            //
            // Clamp to CPU physical address limit.
            //
            if (*Mmio64Base + *Mmio64Size > AddressLimit) {
              *Mmio64Size = AddressLimit - *Mmio64Base;
            }

            ASSERT (PcdGet64 (PcdPciMmio64Translation) == Mmio64Translation);

            DEBUG ((
              DEBUG_INFO,
              "%a: trimmed MMIO64 range from [0x%Lx+0x%Lx) to [0x%Lx+0x%Lx)\n",
              __func__,
              RangeBase,
              RangeSize,
              *Mmio64Base,
              *Mmio64Size
              ));
          } else {
            DEBUG ((
              DEBUG_WARN,
              "%a: MMIO64 range [0x%Lx+0x%Lx) entirely below 4GB, skipping\n",
              __func__,
              RangeBase,
              RangeSize
              ));
          }
        } else {
          if ((SwapBytes32 (Record->Type) & DTB_PCI_HOST_RANGE_PREFETCHABLE) != 0) {
            *PMmio64Base      = RangeBase;
            *PMmio64Size      = RangeSize;
            Mmio64Translation = RangeTranslation;

            if (*PMmio64Base + *PMmio64Size > AddressLimit) {
              *PMmio64Size = AddressLimit - *PMmio64Base;
            }

            ASSERT (PcdGet64 (PcdPciMmio64Translation) == Mmio64Translation);
          } else {
            *Mmio64Base       = RangeBase;
            *Mmio64Size       = RangeSize;
            Mmio64Translation = RangeTranslation;

            //
            // Clamp to CPU physical address limit.
            //
            if (*Mmio64Base + *Mmio64Size > AddressLimit) {
              *Mmio64Size = AddressLimit - *Mmio64Base;
            }

            ASSERT (PcdGet64 (PcdPciMmio64Translation) == Mmio64Translation);
          }
        }

        break;
      }

      default:
        DEBUG ((
          DEBUG_WARN,
          "%a: ignoring unrecognized range type 0x%x\n",
          __func__,
          SwapBytes32 (Record->Type)
          ));
        break;
    }
  }

  if (*Mmio32Size == 0) {
    DEBUG ((DEBUG_ERROR, "%a: MMIO32 space empty\n", __func__));
    return EFI_PROTOCOL_ERROR;
  }

  ExcludeGoldfishBatteryFromMmio32 (FdtClient, Mmio32Base, Mmio32Size);

  //
  // Backward compatibility: if only a single prefetchable MMIO64 range was
  // provided (e.g. legacy crosvm or --simplefb), treat it as combined MemAbove4G.
  //
  if ((*Mmio64Size == 0) && (*PMmio64Size != 0)) {
    *Mmio64Base  = *PMmio64Base;
    *Mmio64Size  = *PMmio64Size;
    *PMmio64Base = MAX_UINT64;
    *PMmio64Size = 0;
  }
  //
  // The dynamic PCD PcdPciExpressBaseAddress should have already been set,
  // and should match the value we found in the DT node.
  //
  ASSERT (PcdGet64 (PcdPciExpressBaseAddress) == ConfigBase);

  DEBUG ((
    DEBUG_INFO,
    "%a: PCI %a Root Bridge Config[0x%Lx+0x%Lx) Bus[0x%x..0x%x] "
    "Io[0x%Lx+0x%Lx)@0x%Lx Mem32[0x%Lx+0x%Lx)@0x0 Mem64[0x%Lx+0x%Lx)@0x0\n",
    __func__,
    RootType,
    ConfigBase,
    ConfigSize,
    *BusMin,
    *BusMax,
    *IoBase,
    *IoSize,
    IoTranslation,
    *Mmio32Base,
    *Mmio32Size,
    *Mmio64Base,
    *Mmio64Size
    ));

  // Map the ECAM space in the GCD memory map
  Status = MapGcdMmioSpace (ConfigBase, ConfigSize);
  ASSERT_EFI_ERROR (Status);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (*IoSize != 0) {
    //
    // Map the MMIO window that provides I/O access - the PCI host bridge code
    // is not aware of this translation and so it will only map the I/O view
    // in the GCD I/O map.
    //
    Status = MapGcdMmioSpace (*IoBase + IoTranslation, *IoSize);
    ASSERT_EFI_ERROR (Status);
  }

  return Status;
}

/**
  Return all the root bridge instances in an array.

  @param Count  Return the count of root bridge instances.

  @return All the root bridge instances in an array.
          The array should be passed into PciHostBridgeFreeRootBridges()
          when it's not used.
**/
PCI_ROOT_BRIDGE *
EFIAPI
PciHostBridgeGetRootBridges (
  UINTN  *Count
  )
{
  UINT64                    IoBase, IoSize;
  UINT64                    Mmio32Base, Mmio32Size;
  UINT64                    Mmio64Base, Mmio64Size;
  UINT64                    PMmio64Base, PMmio64Size;
  UINT32                    BusMin, BusMax;
  EFI_STATUS                Status;
  UINT64                    Attributes;
  UINT64                    AllocationAttributes;
  PCI_ROOT_BRIDGE_APERTURE  Io;
  PCI_ROOT_BRIDGE_APERTURE  Mem;
  PCI_ROOT_BRIDGE_APERTURE  MemAbove4G;
  PCI_ROOT_BRIDGE_APERTURE  PMem;
  PCI_ROOT_BRIDGE_APERTURE  PMemAbove4G;

  if (PcdGet64 (PcdPciExpressBaseAddress) == 0) {
    DEBUG ((DEBUG_INFO, "%a: PCI host bridge not present\n", __func__));

    *Count = 0;
    return NULL;
  }

  Status = ProcessPciHost (
             &IoBase,
             &IoSize,
             &Mmio32Base,
             &Mmio32Size,
             &Mmio64Base,
             &Mmio64Size,
             &PMmio64Base,
             &PMmio64Size,
             &BusMin,
             &BusMax
             );
  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_ERROR,
      "%a: failed to discover PCI host bridge: %r\n",
      __func__,
      Status
      ));
    *Count = 0;
    return NULL;
  }

  ZeroMem (&Io, sizeof (Io));
  ZeroMem (&Mem, sizeof (Mem));
  ZeroMem (&MemAbove4G, sizeof (MemAbove4G));
  ZeroMem (&PMem, sizeof (PMem));
  ZeroMem (&PMemAbove4G, sizeof (PMemAbove4G));

  Attributes = EFI_PCI_ATTRIBUTE_ISA_IO_16 |
               EFI_PCI_ATTRIBUTE_ISA_MOTHERBOARD_IO |
               EFI_PCI_ATTRIBUTE_VGA_IO_16  |
               EFI_PCI_ATTRIBUTE_VGA_PALETTE_IO_16;

  AllocationAttributes = EFI_PCI_HOST_BRIDGE_COMBINE_MEM_PMEM;

  if (IoSize != 0) {
    Io.Base  = IoBase;
    Io.Limit = IoBase + IoSize - 1;
  } else {
    Io.Base  = MAX_UINT64;
    Io.Limit = 0;
  }

  Mem.Base  = Mmio32Base;
  Mem.Limit = Mmio32Base + Mmio32Size - 1;

  if ((sizeof (UINTN) == sizeof (UINT64)) && (Mmio64Size != 0)) {
    MemAbove4G.Base       = Mmio64Base;
    MemAbove4G.Limit      = Mmio64Base + Mmio64Size - 1;
    AllocationAttributes |= EFI_PCI_HOST_BRIDGE_MEM64_DECODE;
  } else {
    //
    // UEFI mandates a 1:1 virtual-to-physical mapping, so on a 32-bit
    // architecture such as ARM, we will not be able to access 64-bit MMIO
    // BARs unless they are allocated below 4 GB. So ignore the range above
    // 4 GB in this case.
    //
    MemAbove4G.Base  = MAX_UINT64;
    MemAbove4G.Limit = 0;
  }

  //
  // When crosvm advertises a dedicated 64-bit prefetchable window (PMmio64,
  // e.g. the 64 MiB Gunyah-shared PCI BAR4 linear boot framebuffer), expose
  // PMemAbove4G separately so PciBusDxe pins virtio-gpu BAR4 to that exact GPA.
  //
  PMem.Base  = MAX_UINT64;
  PMem.Limit = 0;
  if ((sizeof (UINTN) == sizeof (UINT64)) && (PMmio64Size != 0)) {
    PMemAbove4G.Base      = PMmio64Base;
    PMemAbove4G.Limit     = PMmio64Base + PMmio64Size - 1;
    AllocationAttributes &= ~((UINT64)EFI_PCI_HOST_BRIDGE_COMBINE_MEM_PMEM);
    AllocationAttributes |= EFI_PCI_HOST_BRIDGE_MEM64_DECODE;
  } else {
    PMemAbove4G.Base  = MAX_UINT64;
    PMemAbove4G.Limit = 0;
  }

  return PciHostBridgeUtilityGetRootBridges (
           Count,
           Attributes,
           AllocationAttributes,
           TRUE,
           TRUE,     // NoExtendedConfigSpace: CAM only has 256 bytes per function
           BusMin,
           BusMax,
           &Io,
           &Mem,
           &MemAbove4G,
           &PMem,
           &PMemAbove4G
           );
}

/**
  Free the root bridge instances array returned from
  PciHostBridgeGetRootBridges().

  @param Bridges The root bridge instances array.
  @param Count   The count of the array.
**/
VOID
EFIAPI
PciHostBridgeFreeRootBridges (
  PCI_ROOT_BRIDGE  *Bridges,
  UINTN            Count
  )
{
  PciHostBridgeUtilityFreeRootBridges (Bridges, Count);
}

/**
  Inform the platform that the resource conflict happens.

  @param HostBridgeHandle Handle of the Host Bridge.
  @param Configuration    Pointer to PCI I/O and PCI memory resource
                          descriptors. The Configuration contains the resources
                          for all the root bridges. The resource for each root
                          bridge is terminated with END descriptor and an
                          additional END is appended indicating the end of the
                          entire resources. The resource descriptor field
                          values follow the description in
                          EFI_PCI_HOST_BRIDGE_RESOURCE_ALLOCATION_PROTOCOL
                          .SubmitResources().
**/
VOID
EFIAPI
PciHostBridgeResourceConflict (
  EFI_HANDLE  HostBridgeHandle,
  VOID        *Configuration
  )
{
  PciHostBridgeUtilityResourceConflict (Configuration);
}
