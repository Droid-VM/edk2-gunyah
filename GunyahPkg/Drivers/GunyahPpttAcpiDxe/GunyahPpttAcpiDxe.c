/** @file
  Gunyah ACPI 6.3 PPTT (Processor Properties Topology Table) DXE driver.

  Dynamically reads /cpus (reg, phandle, capacity-dmips-mhz) and
  /cpus/cpu-map (cluster* -> core* -> cpu) from the FDT and publishes a
  spec-compliant ACPI 6.3 PPTT table (Revision 2) so Windows 11 ARM64 sees
  the true multi-cluster big.LITTLE topology and L1/L2/L3 cache hierarchy
  alongside MADT GICC.ProcessorPowerEfficiencyClass.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <Uefi.h>
#include <IndustryStandard/Acpi63.h>
#include <Guid/FdtHob.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/FdtLib.h>
#include <Library/HobLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/AcpiTable.h>

#define MAX_PPTT_CPUS      64
#define MAX_PPTT_CLUSTERS  16
#define CLUSTER_UNASSIGNED 0xFFFFFFFFU

#define PPTT_OEM_ID        "LENOVO"
#define PPTT_OEM_TABLE_ID  "CB-01   "
#define PPTT_OEM_REVISION  0x00001320U

// Match ARM_CORE_AFF3 from ArmLib / ArmGicCParser.c (bits [39:32]).
#define PPTT_ARM_CORE_AFF3  0x000000FF00000000ULL

typedef struct {
  UINT32  ProcUid;
  UINT32  Phandle;
  UINT32  Capacity;
  UINT32  ClusterIdx;
  UINT8   Tier;       // 0 = E-core, 1 = P-core, 2 = Prime
} PPTT_CPU_DESC;

STATIC
BOOLEAN
AsciiStartsWith (
  IN CONST CHAR8  *Str,
  IN CONST CHAR8  *Prefix
  )
{
  while (*Prefix != '\0') {
    if (*Str != *Prefix) {
      return FALSE;
    }
    Str++;
    Prefix++;
  }
  return TRUE;
}

STATIC
VOID
FillCacheNode (
  OUT EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE  *Cache,
  IN  UINT32                             NextLevelOffset,
  IN  UINT32                             SizeBytes,
  IN  UINT8                              Associativity,
  IN  UINT16                             LineSize,
  IN  UINT8                              CacheType
  )
{
  ZeroMem (Cache, sizeof (*Cache));
  Cache->Type                         = EFI_ACPI_6_3_PPTT_TYPE_CACHE;
  Cache->Length                       = sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE);
  Cache->Flags.SizePropertyValid      = EFI_ACPI_6_3_PPTT_CACHE_SIZE_VALID;
  Cache->Flags.NumberOfSetsValid      = EFI_ACPI_6_3_PPTT_NUMBER_OF_SETS_VALID;
  Cache->Flags.AssociativityValid     = EFI_ACPI_6_3_PPTT_ASSOCIATIVITY_VALID;
  Cache->Flags.AllocationTypeValid    = EFI_ACPI_6_3_PPTT_ALLOCATION_TYPE_VALID;
  Cache->Flags.CacheTypeValid         = EFI_ACPI_6_3_PPTT_CACHE_TYPE_VALID;
  Cache->Flags.WritePolicyValid       = EFI_ACPI_6_3_PPTT_WRITE_POLICY_VALID;
  Cache->Flags.LineSizeValid          = EFI_ACPI_6_3_PPTT_LINE_SIZE_VALID;
  Cache->NextLevelOfCache             = NextLevelOffset;
  Cache->Size                         = SizeBytes;
  Cache->Associativity                = Associativity;
  Cache->LineSize                     = LineSize;
  Cache->NumberOfSets                 = SizeBytes / ((UINT32)Associativity * (UINT32)LineSize);
  Cache->Attributes.AllocationType    = EFI_ACPI_6_3_CACHE_ATTRIBUTES_ALLOCATION_READ_WRITE;
  Cache->Attributes.CacheType         = CacheType;
  Cache->Attributes.WritePolicy       = EFI_ACPI_6_3_CACHE_ATTRIBUTES_WRITE_POLICY_WRITE_BACK;
}

STATIC
EFI_STATUS
InstallPpttTable (
  VOID
  )
{
  EFI_STATUS                Status;
  VOID                      *Hob;
  VOID                      *Fdt;
  INT32                     CpusNode;
  INT32                     AddressCells;
  INT32                     SubNode;
  INT32                     CpuMapNode;
  PPTT_CPU_DESC             Cpus[MAX_PPTT_CPUS];
  UINT32                    CpuCount;
  UINT32                    ClusterCount;
  UINT32                    MinCap;
  UINT32                    MaxCap;
  BOOLEAN                   HasCap;
  BOOLEAN                   IsHetero;
  UINT32                    Index;
  UINT32                    ClusterIdx;
  UINT32                    TableSize;
  UINT8                     *Buf;
  UINT32                    Off;
  UINT32                    L3Off;
  UINT32                    PkgOff;
  UINT32                    ClusterOff[MAX_PPTT_CLUSTERS];
  EFI_ACPI_DESCRIPTION_HEADER            *Hdr;
  EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE      *Cache;
  EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR  *Proc;
  UINT32                                 *PrivRes;
  EFI_ACPI_TABLE_PROTOCOL                *AcpiTableProtocol;
  UINTN                                  TableKey;

  Hob = GetFirstGuidHob (&gFdtHobGuid);
  if ((Hob == NULL) || (GET_GUID_HOB_DATA_SIZE (Hob) != sizeof (UINT64))) {
    DEBUG ((DEBUG_WARN, "GunyahPptt: FDT HOB not found\n"));
    return EFI_NOT_FOUND;
  }

  Fdt = (VOID *)(UINTN)(*(CONST UINT64 *)GET_GUID_HOB_DATA (Hob));
  if ((Fdt == NULL) || (FdtCheckHeader (Fdt) != 0)) {
    DEBUG ((DEBUG_WARN, "GunyahPptt: invalid FDT header\n"));
    return EFI_NOT_FOUND;
  }

  CpusNode = FdtPathOffset (Fdt, "/cpus");
  if (CpusNode < 0) {
    return EFI_NOT_FOUND;
  }

  AddressCells = FdtAddressCells (Fdt, CpusNode);
  if (AddressCells < 1) {
    AddressCells = 1;
  }

  ZeroMem (Cpus, sizeof (Cpus));
  CpuCount = 0;
  MinCap   = MAX_UINT32;
  MaxCap   = 0;
  HasCap   = FALSE;

  for (SubNode = FdtFirstSubnode (Fdt, CpusNode);
       SubNode >= 0;
       SubNode = FdtNextSubnode (Fdt, SubNode))
  {
    CONST CHAR8  *NodeName;
    CONST VOID   *Prop;
    INT32        PropLen;
    UINT64       MpIdr;
    UINT32       ProcUid;
    UINT32       Phandle;
    UINT32       Cap;

    NodeName = FdtGetName (Fdt, SubNode, NULL);
    if (NodeName == NULL) {
      continue;
    }

    // Match FDT cpu nodes (device_type = "cpu").
    Prop = FdtGetProp (Fdt, SubNode, "device_type", &PropLen);
    if ((Prop == NULL) || (PropLen < 4) || (AsciiStrCmp ((CONST CHAR8 *)Prop, "cpu") != 0)) {
      continue;
    }

    if (CpuCount >= MAX_PPTT_CPUS) {
      break;
    }

    Prop = FdtGetProp (Fdt, SubNode, "reg", &PropLen);
    if (Prop == NULL) {
      continue;
    }

    if ((AddressCells == 2) && (PropLen >= (INT32)sizeof (UINT64))) {
      MpIdr = Fdt64ToCpu (*(CONST UINT64 *)Prop);
    } else if (PropLen >= (INT32)sizeof (UINT32)) {
      MpIdr = Fdt32ToCpu (*(CONST UINT32 *)Prop);
    } else {
      continue;
    }

    // Exact same ProcUid derivation as ArmGicCParser.c so PPTT AcpiProcessorId
    // matches MADT GICC.AcpiProcessorUid and SSDT _UID 1-to-1.
    ProcUid = (UINT32)(MpIdr | ((MpIdr & PPTT_ARM_CORE_AFF3) >> 8));

    Phandle = 0;
    Prop = FdtGetProp (Fdt, SubNode, "phandle", &PropLen);
    if ((Prop != NULL) && (PropLen == (INT32)sizeof (UINT32))) {
      Phandle = Fdt32ToCpu (*(CONST UINT32 *)Prop);
    }

    Cap = 0;
    Prop = FdtGetProp (Fdt, SubNode, "capacity-dmips-mhz", &PropLen);
    if ((Prop != NULL) && (PropLen == (INT32)sizeof (UINT32))) {
      Cap = Fdt32ToCpu (*(CONST UINT32 *)Prop);
      if (Cap > 0) {
        HasCap = TRUE;
        if (Cap < MinCap) {
          MinCap = Cap;
        }
        if (Cap > MaxCap) {
          MaxCap = Cap;
        }
      }
    }

    Cpus[CpuCount].ProcUid    = ProcUid;
    Cpus[CpuCount].Phandle    = Phandle;
    Cpus[CpuCount].Capacity   = Cap;
    Cpus[CpuCount].ClusterIdx = CLUSTER_UNASSIGNED;
    Cpus[CpuCount].Tier       = 1;
    CpuCount++;
  }

  if (CpuCount == 0) {
    return EFI_NOT_FOUND;
  }

  IsHetero = (HasCap && (MaxCap > MinCap));
  for (Index = 0; Index < CpuCount; Index++) {
    if (!IsHetero) {
      Cpus[Index].Tier = 1;
    } else {
      UINT32  Cap = (Cpus[Index].Capacity > 0) ? Cpus[Index].Capacity : MaxCap;
      if ((Cap * 100ULL) < ((UINT64)MaxCap * 65ULL)) {
        Cpus[Index].Tier = 0; // E-core (e.g., Cortex-A520)
      } else if ((Cap * 100ULL) < ((UINT64)MaxCap * 96ULL)) {
        Cpus[Index].Tier = 1; // P-core (e.g., Cortex-A720)
      } else {
        Cpus[Index].Tier = 2; // Prime  (e.g., Cortex-X4)
      }
    }
  }

  // Parse /cpus/cpu-map/cluster*/core*/cpu phandles emitted by crosvm --cpu-cluster.
  ClusterCount = 0;
  CpuMapNode = FdtSubnodeOffset (Fdt, CpusNode, "cpu-map");
  if (CpuMapNode >= 0) {
    INT32  ClusterNode;
    for (ClusterNode = FdtFirstSubnode (Fdt, CpuMapNode);
         (ClusterNode >= 0) && (ClusterCount < MAX_PPTT_CLUSTERS);
         ClusterNode = FdtNextSubnode (Fdt, ClusterNode))
    {
      CONST CHAR8  *CName = FdtGetName (Fdt, ClusterNode, NULL);
      INT32        CoreNode;
      BOOLEAN      AnyCpuInCluster = FALSE;

      if ((CName == NULL) || !AsciiStartsWith (CName, "cluster")) {
        continue;
      }

      for (CoreNode = FdtFirstSubnode (Fdt, ClusterNode);
           CoreNode >= 0;
           CoreNode = FdtNextSubnode (Fdt, CoreNode))
      {
        CONST VOID  *CpuRef;
        INT32       CpuRefLen;
        UINT32      TargetPhandle;

        CpuRef = FdtGetProp (Fdt, CoreNode, "cpu", &CpuRefLen);
        if ((CpuRef == NULL) || (CpuRefLen != (INT32)sizeof (UINT32))) {
          continue;
        }

        TargetPhandle = Fdt32ToCpu (*(CONST UINT32 *)CpuRef);
        for (Index = 0; Index < CpuCount; Index++) {
          if ((Cpus[Index].Phandle != 0) && (Cpus[Index].Phandle == TargetPhandle)) {
            Cpus[Index].ClusterIdx = ClusterCount;
            AnyCpuInCluster = TRUE;
            break;
          }
        }
      }

      if (AnyCpuInCluster) {
        ClusterCount++;
      }
    }
  }

  // Fallback: if no cpu-map or any CPU left unassigned, group by Tier (or 1 cluster).
  if (ClusterCount == 0) {
    UINT8   TierToCluster[3] = { 0xFF, 0xFF, 0xFF };
    for (Index = 0; Index < CpuCount; Index++) {
      UINT8  T = Cpus[Index].Tier;
      if (TierToCluster[T] == 0xFF) {
        TierToCluster[T] = (UINT8)ClusterCount++;
      }
      Cpus[Index].ClusterIdx = TierToCluster[T];
    }
  } else {
    for (Index = 0; Index < CpuCount; Index++) {
      if (Cpus[Index].ClusterIdx == CLUSTER_UNASSIGNED) {
        Cpus[Index].ClusterIdx = 0;
      }
    }
  }

  // Compute exact PPTT table size:
  //   Header (36)
  // + Shared L3 cache (24)
  // + Package processor node (20 + 4 = 24)
  // + ClusterCount * Cluster processor node (20)
  // + CpuCount * (L2(24) + L1D(24) + L1I(24) + LeafProc(20 + 8 = 28))
  TableSize = sizeof (EFI_ACPI_DESCRIPTION_HEADER)
            + sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE)
            + sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR) + sizeof (UINT32)
            + ClusterCount * sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR)
            + CpuCount * (3 * sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE)
                          + sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR) + 2 * sizeof (UINT32));

  Buf = AllocateZeroPool (TableSize);
  if (Buf == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  // 1. ACPI Header
  Hdr                  = (EFI_ACPI_DESCRIPTION_HEADER *)Buf;
  Hdr->Signature       = EFI_ACPI_6_3_PROCESSOR_PROPERTIES_TOPOLOGY_TABLE_STRUCTURE_SIGNATURE;
  Hdr->Length          = TableSize;
  Hdr->Revision        = EFI_ACPI_6_3_PROCESSOR_PROPERTIES_TOPOLOGY_TABLE_REVISION;
  CopyMem (Hdr->OemId, PPTT_OEM_ID, 6);
  CopyMem (&Hdr->OemTableId, PPTT_OEM_TABLE_ID, 8);
  Hdr->OemRevision     = PPTT_OEM_REVISION;
  Hdr->CreatorId       = SIGNATURE_32 ('A', 'C', 'P', 'I');
  Hdr->CreatorRevision = 1;

  Off = sizeof (EFI_ACPI_DESCRIPTION_HEADER);

  // 2. Shared L3 Cache (12 MiB, 16-way, 64B line)
  L3Off = Off;
  Cache = (EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE *)(Buf + Off);
  FillCacheNode (
    Cache,
    0,
    12 * 1024 * 1024,
    16,
    64,
    EFI_ACPI_6_3_CACHE_ATTRIBUTES_CACHE_TYPE_UNIFIED
    );
  Off += sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE);

  // 3. Root Physical Package Node (owns shared L3)
  PkgOff = Off;
  Proc   = (EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR *)(Buf + Off);
  Proc->Type                          = EFI_ACPI_6_3_PPTT_TYPE_PROCESSOR;
  Proc->Length                        = sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR) + sizeof (UINT32);
  Proc->Flags.PhysicalPackage         = EFI_ACPI_6_3_PPTT_PACKAGE_PHYSICAL;
  Proc->Flags.AcpiProcessorIdValid    = EFI_ACPI_6_3_PPTT_PROCESSOR_ID_INVALID;
  Proc->Flags.ProcessorIsAThread      = EFI_ACPI_6_3_PPTT_PROCESSOR_IS_NOT_THREAD;
  Proc->Flags.NodeIsALeaf             = EFI_ACPI_6_3_PPTT_NODE_IS_NOT_LEAF;
  Proc->Flags.IdenticalImplementation = IsHetero
                                        ? EFI_ACPI_6_3_PPTT_IMPLEMENTATION_NOT_IDENTICAL
                                        : EFI_ACPI_6_3_PPTT_IMPLEMENTATION_IDENTICAL;
  Proc->Parent                        = 0;
  Proc->AcpiProcessorId               = 0;
  Proc->NumberOfPrivateResources      = 1;
  PrivRes                             = (UINT32 *)(Proc + 1);
  PrivRes[0]                          = L3Off;
  Off += Proc->Length;

  // 4. Cluster Nodes
  for (ClusterIdx = 0; ClusterIdx < ClusterCount; ClusterIdx++) {
    ClusterOff[ClusterIdx]              = Off;
    Proc                                = (EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR *)(Buf + Off);
    Proc->Type                          = EFI_ACPI_6_3_PPTT_TYPE_PROCESSOR;
    Proc->Length                        = sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR);
    Proc->Flags.PhysicalPackage         = EFI_ACPI_6_3_PPTT_PACKAGE_NOT_PHYSICAL;
    Proc->Flags.AcpiProcessorIdValid    = EFI_ACPI_6_3_PPTT_PROCESSOR_ID_INVALID;
    Proc->Flags.ProcessorIsAThread      = EFI_ACPI_6_3_PPTT_PROCESSOR_IS_NOT_THREAD;
    Proc->Flags.NodeIsALeaf             = EFI_ACPI_6_3_PPTT_NODE_IS_NOT_LEAF;
    Proc->Flags.IdenticalImplementation = EFI_ACPI_6_3_PPTT_IMPLEMENTATION_IDENTICAL;
    Proc->Parent                        = PkgOff;
    Proc->AcpiProcessorId               = 0;
    Proc->NumberOfPrivateResources      = 0;
    Off += Proc->Length;
  }

  // 5. Per-CPU Private Caches (L2 -> L1D, L1I) + Leaf Processor Node
  {
    UINT64  Midr = 0;
    BOOLEAN IsOryon;

    asm volatile ("mrs %0, midr_el1" : "=r" (Midr));
    IsOryon = (((Midr >> 24) & 0xFF) == 0x51);

    for (Index = 0; Index < CpuCount; Index++) {
      UINT32  L2Off;
      UINT32  L1DOff;
      UINT32  L1IOff;
      UINT32  L2Size;
      UINT32  L1ISize;

      // Dynamic per-tier L2/L1I sizing for ARM Kryo (8 Gen 2/3/8s) and Qualcomm Oryon (8 Elite/Gen 5)
      if (IsOryon) {
        L1ISize = 96 * 1024;
        L2Size  = 2 * 1024 * 1024;
      } else {
        L1ISize = 64 * 1024;
        if (Cpus[Index].Tier == 0) {
          L2Size = 512 * 1024;
        } else if (Cpus[Index].Tier == 2) {
          L2Size = 2 * 1024 * 1024;
        } else {
          L2Size = 1024 * 1024;
        }
      }

      L2Off = Off;
      FillCacheNode (
        (EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE *)(Buf + Off),
        0,
        L2Size,
        8,
        64,
        EFI_ACPI_6_3_CACHE_ATTRIBUTES_CACHE_TYPE_UNIFIED
        );
      Off += sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE);

      L1DOff = Off;
      FillCacheNode (
        (EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE *)(Buf + Off),
        L2Off,
        64 * 1024,
        4,
        64,
        EFI_ACPI_6_3_CACHE_ATTRIBUTES_CACHE_TYPE_DATA
        );
      Off += sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE);

      L1IOff = Off;
      FillCacheNode (
        (EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE *)(Buf + Off),
        L2Off,
        L1ISize,
        4,
        64,
        EFI_ACPI_6_3_CACHE_ATTRIBUTES_CACHE_TYPE_INSTRUCTION
        );
      Off += sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_CACHE);

      Proc                                = (EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR *)(Buf + Off);
      Proc->Type                          = EFI_ACPI_6_3_PPTT_TYPE_PROCESSOR;
      Proc->Length                        = sizeof (EFI_ACPI_6_3_PPTT_STRUCTURE_PROCESSOR) + 2 * sizeof (UINT32);
      Proc->Flags.PhysicalPackage         = EFI_ACPI_6_3_PPTT_PACKAGE_NOT_PHYSICAL;
      Proc->Flags.AcpiProcessorIdValid    = EFI_ACPI_6_3_PPTT_PROCESSOR_ID_VALID;
      Proc->Flags.ProcessorIsAThread      = EFI_ACPI_6_3_PPTT_PROCESSOR_IS_NOT_THREAD;
      Proc->Flags.NodeIsALeaf             = EFI_ACPI_6_3_PPTT_NODE_IS_LEAF;
      Proc->Flags.IdenticalImplementation = EFI_ACPI_6_3_PPTT_IMPLEMENTATION_IDENTICAL;
      Proc->Parent                        = ClusterOff[Cpus[Index].ClusterIdx];
      Proc->AcpiProcessorId               = Cpus[Index].ProcUid;
      Proc->NumberOfPrivateResources      = 2;
      PrivRes                             = (UINT32 *)(Proc + 1);
      PrivRes[0]                          = L1DOff;
      PrivRes[1]                          = L1IOff;
      Off += Proc->Length;
    }
  }

  ASSERT (Off == TableSize);

  Status = gBS->LocateProtocol (&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&AcpiTableProtocol);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahPptt: ACPI table protocol not available (%r)\n", Status));
    FreePool (Buf);
    return Status;
  }

  Status = AcpiTableProtocol->InstallAcpiTable (AcpiTableProtocol, Buf, TableSize, &TableKey);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahPptt: InstallAcpiTable failed (%r)\n", Status));
    FreePool (Buf);
    return Status;
  }

  DEBUG ((
    DEBUG_INFO,
    "GunyahPptt: PPTT installed (Key=0x%lx, CPUs=%u, Clusters=%u, Hetero=%u)\n",
    TableKey,
    CpuCount,
    ClusterCount,
    IsHetero ? 1 : 0
    ));
  FreePool (Buf);
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
GunyahPpttAcpiDxeEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;

  Status = InstallPpttTable ();
  if (EFI_ERROR (Status) && (Status != EFI_NOT_FOUND)) {
    DEBUG ((DEBUG_ERROR, "GunyahPptt: failed to install PPTT (%r)\n", Status));
  }

  return EFI_SUCCESS;
}

