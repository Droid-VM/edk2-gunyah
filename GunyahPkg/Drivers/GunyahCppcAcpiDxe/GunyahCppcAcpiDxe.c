/** @file
  Gunyah ACPI 6.3 CPPC v3 (_CPC + _PSD) SSDT DXE Driver.

  Probes the FDT `/cpufreq` ("qemu,virtual-cpufreq") node exposed by crosvm
  `--virt-cpufreq-upstream` and generates an ACPI 6.3 SSDT attaching per-CPU
  `_CPC` (Revision 3, 23 entries) and `_PSD` objects to `\_SB.C000..C00N`.

  Backward-compatible: if `/cpufreq` is absent or the host crosvm binary does
  not implement the extended CPPC v3 counter registers (`VCPUFREQ_PCPU_FMAX` at
  `+0x34`), this driver gracefully skips SSDT installation.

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
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AcpiSystemDescriptionTable.h>
#include <Protocol/AcpiTable.h>

#define MAX_CPPC_CPUS                64
#define VCPUFREQ_STRIDE              0x1000ULL
#define VCPUFREQ_SET_PERF_OFF        0x04ULL
#define VCPUFREQ_PERF_DOMAIN_OFF     0x14ULL
#define VCPUFREQ_REF_COUNTER_OFF     0x20ULL
#define VCPUFREQ_DELIV_COUNTER_OFF   0x28ULL
#define VCPUFREQ_PERF_LIMITED_OFF    0x30ULL
#define VCPUFREQ_PCPU_FMAX_OFF       0x34ULL
#define VCPUFREQ_PCPU_FMIN_OFF       0x38ULL

#define CPPC_OEM_ID                  "DROIDV"
#define CPPC_OEM_TABLE_ID            "DVM-CPPC"
#define CPPC_OEM_REVISION            0x00001320U

typedef struct {
  UINT8   *Data;
  UINT32  Size;
  UINT32  Capacity;
} AML_BUF;

typedef struct {
  UINT32   MinKHz;
  UINT32   MaxKHz;
  UINT32   DomainId;
  UINT32   DomainCount;
  UINT64   MmioBase;
  BOOLEAN  UseNestedScope;
  UINT32   ClusterIdx;
  UINT32   LocalCpuIdx;
} CPPC_CPU_INFO;

STATIC BOOLEAN  mCppcInstalled = FALSE;

STATIC
EFI_STATUS
AmlEnsure (
  IN OUT AML_BUF  *Buf,
  IN     UINT32   Extra
  )
{
  UINT32  NewCap;
  UINT8   *NewData;

  if ((Buf->Size + Extra) <= Buf->Capacity) {
    return EFI_SUCCESS;
  }

  NewCap = (Buf->Capacity == 0) ? 4096 : (Buf->Capacity * 2);
  while (NewCap < (Buf->Size + Extra)) {
    NewCap *= 2;
  }

  NewData = AllocateZeroPool (NewCap);
  if (NewData == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  if ((Buf->Data != NULL) && (Buf->Size > 0)) {
    CopyMem (NewData, Buf->Data, Buf->Size);
    FreePool (Buf->Data);
  }

  Buf->Data     = NewData;
  Buf->Capacity = NewCap;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
AmlAppendBytes (
  IN OUT AML_BUF      *Buf,
  IN     CONST VOID   *Src,
  IN     UINT32       Len
  )
{
  EFI_STATUS  Status;

  Status = AmlEnsure (Buf, Len);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  CopyMem (Buf->Data + Buf->Size, Src, Len);
  Buf->Size += Len;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
AmlAppendByte (
  IN OUT AML_BUF  *Buf,
  IN     UINT8    Val
  )
{
  return AmlAppendBytes (Buf, &Val, 1);
}

STATIC
EFI_STATUS
AmlAppendPkgLength (
  IN OUT AML_BUF  *Buf,
  IN     UINT32   BodyLen
  )
{
  UINT32  Total;
  UINT8   Enc[4];

  if ((BodyLen + 1) <= 0x3F) {
    Total  = BodyLen + 1;
    Enc[0] = (UINT8)Total;
    return AmlAppendBytes (Buf, Enc, 1);
  } else if ((BodyLen + 2) <= 0xFFF) {
    Total  = BodyLen + 2;
    Enc[0] = (UINT8)(0x40 | (Total & 0x0F));
    Enc[1] = (UINT8)((Total >> 4) & 0xFF);
    return AmlAppendBytes (Buf, Enc, 2);
  } else if ((BodyLen + 3) <= 0xFFFFF) {
    Total  = BodyLen + 3;
    Enc[0] = (UINT8)(0x80 | (Total & 0x0F));
    Enc[1] = (UINT8)((Total >> 4) & 0xFF);
    Enc[2] = (UINT8)((Total >> 12) & 0xFF);
    return AmlAppendBytes (Buf, Enc, 3);
  } else {
    Total  = BodyLen + 4;
    Enc[0] = (UINT8)(0xC0 | (Total & 0x0F));
    Enc[1] = (UINT8)((Total >> 4) & 0xFF);
    Enc[2] = (UINT8)((Total >> 12) & 0xFF);
    Enc[3] = (UINT8)((Total >> 20) & 0xFF);
    return AmlAppendBytes (Buf, Enc, 4);
  }
}

STATIC
EFI_STATUS
AmlAppendInteger (
  IN OUT AML_BUF  *Buf,
  IN     UINT32   Val
  )
{
  UINT8  Tmp[5];

  if (Val == 0) {
    return AmlAppendByte (Buf, 0x00); // ZeroOp
  } else if (Val == 1) {
    return AmlAppendByte (Buf, 0x01); // OneOp
  } else if (Val <= 0xFF) {
    Tmp[0] = 0x0A; // BytePrefix
    Tmp[1] = (UINT8)Val;
    return AmlAppendBytes (Buf, Tmp, 2);
  } else if (Val <= 0xFFFF) {
    Tmp[0] = 0x0B; // WordPrefix
    Tmp[1] = (UINT8)(Val & 0xFF);
    Tmp[2] = (UINT8)((Val >> 8) & 0xFF);
    return AmlAppendBytes (Buf, Tmp, 3);
  } else {
    Tmp[0] = 0x0C; // DWordPrefix
    Tmp[1] = (UINT8)(Val & 0xFF);
    Tmp[2] = (UINT8)((Val >> 8) & 0xFF);
    Tmp[3] = (UINT8)((Val >> 16) & 0xFF);
    Tmp[4] = (UINT8)((Val >> 24) & 0xFF);
    return AmlAppendBytes (Buf, Tmp, 5);
  }
}

//
// Emits: ResourceTemplate () { Register (SystemMemory, BitWidth, 0, Address, AccessSize) }
// Exact 21-byte AML Buffer object per ACPI 6.3 s6.4.3.7.
//
STATIC
EFI_STATUS
AmlAppendGasReg (
  IN OUT AML_BUF  *Buf,
  IN     UINT8    BitWidth,
  IN     UINT8    AccessSize,
  IN     UINT64   Address
  )
{
  UINT8  Rec[21];

  Rec[0]  = 0x11;       // BufferOp
  Rec[1]  = 0x14;       // PkgLength = 20 (1 + 2 + 17)
  Rec[2]  = 0x0A;       // BytePrefix
  Rec[3]  = 0x11;       // BufferSize = 17 bytes
  Rec[4]  = 0x82;       // Generic Register Descriptor (Large Item)
  Rec[5]  = 0x0C;       // Length LSB = 12
  Rec[6]  = 0x00;       // Length MSB = 0
  Rec[7]  = 0x00;       // AddressSpaceId = SystemMemory
  Rec[8]  = BitWidth;   // RegisterBitWidth (0, 32, or 64)
  Rec[9]  = 0x00;       // RegisterBitOffset = 0
  Rec[10] = AccessSize; // AccessSize (0=undef, 3=DWORD, 4=QWORD)
  CopyMem (&Rec[11], &Address, sizeof (UINT64));
  Rec[19] = 0x79;       // EndTag
  Rec[20] = 0x00;       // Checksum (0 = ignored)

  return AmlAppendBytes (Buf, Rec, sizeof (Rec));
}

STATIC
EFI_STATUS
AmlAppendNullGasReg (
  IN OUT AML_BUF  *Buf
  )
{
  return AmlAppendGasReg (Buf, 0, 0, 0);
}

STATIC
CHAR8
HexDigit (
  IN UINT32  Nibble
  )
{
  Nibble &= 0xFU;
  return (Nibble < 10) ? (CHAR8)('0' + Nibble) : (CHAR8)('A' + (Nibble - 10));
}

STATIC
EFI_STATUS
BuildCpuScopeAml (
  IN     UINT32               CpuIdx,
  IN     CONST CPPC_CPU_INFO  *Info,
  IN OUT AML_BUF              *Out
  )
{
  EFI_STATUS  Status;
  AML_BUF     CpcItems;
  AML_BUF     PsdInner;
  AML_BUF     PsdOuter;
  AML_BUF     ScopeBody;
  UINT8       NameStr[10];
  UINT32      MinMHz;
  UINT32      MaxMHz;

  ZeroMem (&CpcItems, sizeof (CpcItems));
  ZeroMem (&PsdInner, sizeof (PsdInner));
  ZeroMem (&PsdOuter, sizeof (PsdOuter));
  ZeroMem (&ScopeBody, sizeof (ScopeBody));

  MinMHz = Info->MinKHz / 1000U;
  MaxMHz = Info->MaxKHz / 1000U;
  if (MinMHz == 0) {
    MinMHz = 1;
  }
  if (MaxMHz < MinMHz) {
    MaxMHz = MinMHz;
  }

  // --- _CPC Revision 3 (23 elements, ACPI 6.3 Table 8-22) ---
  Status = AmlAppendInteger (&CpcItems, 23);                                           // 0: NumEntries
  if (!EFI_ERROR (Status)) Status = AmlAppendInteger (&CpcItems, 3);                   // 1: Revision
  if (!EFI_ERROR (Status)) Status = AmlAppendInteger (&CpcItems, Info->MaxKHz);        // 2: HighestPerformance
  if (!EFI_ERROR (Status)) Status = AmlAppendInteger (&CpcItems, Info->MaxKHz);        // 3: NominalPerformance
  if (!EFI_ERROR (Status)) Status = AmlAppendInteger (&CpcItems, Info->MinKHz);        // 4: LowestNonlinearPerformance
  if (!EFI_ERROR (Status)) Status = AmlAppendInteger (&CpcItems, Info->MinKHz);        // 5: LowestPerformance
  if (!EFI_ERROR (Status)) Status = AmlAppendNullGasReg (&CpcItems);                   // 6: GuaranteedPerformanceRegister
  if (!EFI_ERROR (Status)) Status = AmlAppendGasReg (&CpcItems, 32, 3, Info->MmioBase + VCPUFREQ_SET_PERF_OFF);      // 7: DesiredPerformanceRegister
  if (!EFI_ERROR (Status)) Status = AmlAppendNullGasReg (&CpcItems);                   // 8: MinimumPerformanceRegister
  if (!EFI_ERROR (Status)) Status = AmlAppendNullGasReg (&CpcItems);                   // 9: MaximumPerformanceRegister
  if (!EFI_ERROR (Status)) Status = AmlAppendNullGasReg (&CpcItems);                   // 10: PerformanceReductionToleranceRegister
  if (!EFI_ERROR (Status)) Status = AmlAppendNullGasReg (&CpcItems);                   // 11: TimeWindowRegister
  if (!EFI_ERROR (Status)) Status = AmlAppendInteger (&CpcItems, 0);                   // 12: CounterWraparoundTime
  if (!EFI_ERROR (Status)) Status = AmlAppendGasReg (&CpcItems, 64, 4, Info->MmioBase + VCPUFREQ_REF_COUNTER_OFF);   // 13: ReferencePerformanceCounterRegister
  if (!EFI_ERROR (Status)) Status = AmlAppendGasReg (&CpcItems, 64, 4, Info->MmioBase + VCPUFREQ_DELIV_COUNTER_OFF); // 14: DeliveredPerformanceCounterRegister
  if (!EFI_ERROR (Status)) Status = AmlAppendGasReg (&CpcItems, 32, 3, Info->MmioBase + VCPUFREQ_PERF_LIMITED_OFF);  // 15: PerformanceLimitedRegister
  if (!EFI_ERROR (Status)) Status = AmlAppendNullGasReg (&CpcItems);                   // 16: CPPCEnableRegister
  if (!EFI_ERROR (Status)) Status = AmlAppendInteger (&CpcItems, 0);                   // 17: AutonomousSelectionEnable
  if (!EFI_ERROR (Status)) Status = AmlAppendNullGasReg (&CpcItems);                   // 18: AutonomousActivityWindowRegister
  if (!EFI_ERROR (Status)) Status = AmlAppendNullGasReg (&CpcItems);                   // 19: EnergyPerformancePreferenceRegister
  if (!EFI_ERROR (Status)) Status = AmlAppendInteger (&CpcItems, Info->MaxKHz);        // 20: ReferencePerformance
  if (!EFI_ERROR (Status)) Status = AmlAppendInteger (&CpcItems, MinMHz);              // 21: LowestFrequency (MHz)
  if (!EFI_ERROR (Status)) Status = AmlAppendInteger (&CpcItems, MaxMHz);              // 22: NominalFrequency (MHz)
  if (EFI_ERROR (Status)) {
    goto Cleanup;
  }

  // --- _PSD (P-State Dependency, HW_ALL = 0xFE) ---
  Status = AmlAppendInteger (&PsdInner, 5);                   // NumEntries
  if (!EFI_ERROR (Status)) Status = AmlAppendInteger (&PsdInner, 0);                   // Revision
  if (!EFI_ERROR (Status)) Status = AmlAppendInteger (&PsdInner, Info->DomainId);      // Domain
  if (!EFI_ERROR (Status)) Status = AmlAppendInteger (&PsdInner, 0xFE);                // CoordType = HW_ALL
  if (!EFI_ERROR (Status)) Status = AmlAppendInteger (&PsdInner, Info->DomainCount);   // NumProcessors
  if (EFI_ERROR (Status)) {
    goto Cleanup;
  }

  // Outer _PSD Package (1) { InnerPackage }
  Status = AmlAppendByte (&PsdOuter, 0x12); // PackageOp (inner)
  if (!EFI_ERROR (Status)) Status = AmlAppendPkgLength (&PsdOuter, 1 + PsdInner.Size);
  if (!EFI_ERROR (Status)) Status = AmlAppendByte (&PsdOuter, 5); // NumElements = 5
  if (!EFI_ERROR (Status)) Status = AmlAppendBytes (&PsdOuter, PsdInner.Data, PsdInner.Size);
  if (EFI_ERROR (Status)) {
    goto Cleanup;
  }

  // ScopeBody = NameString + Name(_CPC, Package(23)) + Name(_PSD, Package(1))
  if (Info->UseNestedScope) {
    // Nested topology (PR #6 DynamicTablesPkg): \_SB_.C000.C00<cluster>.C00<local_cpu>
    UINT8  NestedNameStr[19];

    NestedNameStr[0]  = 0x5C; // RootChar '\'
    NestedNameStr[1]  = 0x2F; // MultiNamePrefix
    NestedNameStr[2]  = 0x04; // 4 NameSegs
    NestedNameStr[3]  = '_';
    NestedNameStr[4]  = 'S';
    NestedNameStr[5]  = 'B';
    NestedNameStr[6]  = '_';
    NestedNameStr[7]  = 'C';
    NestedNameStr[8]  = '0';
    NestedNameStr[9]  = '0';
    NestedNameStr[10] = '0';
    NestedNameStr[11] = 'C';
    NestedNameStr[12] = HexDigit (Info->ClusterIdx >> 8);
    NestedNameStr[13] = HexDigit (Info->ClusterIdx >> 4);
    NestedNameStr[14] = HexDigit (Info->ClusterIdx);
    NestedNameStr[15] = 'C';
    NestedNameStr[16] = HexDigit (Info->LocalCpuIdx >> 8);
    NestedNameStr[17] = HexDigit (Info->LocalCpuIdx >> 4);
    NestedNameStr[18] = HexDigit (Info->LocalCpuIdx);
    Status = AmlAppendBytes (&ScopeBody, NestedNameStr, sizeof (NestedNameStr));
  } else {
    // Flat topology: \_SB_.C00<CpuIdx>
    NameStr[0] = 0x5C; // RootChar '\'
    NameStr[1] = 0x2E; // DualNamePrefix
    NameStr[2] = '_';
    NameStr[3] = 'S';
    NameStr[4] = 'B';
    NameStr[5] = '_';
    NameStr[6] = 'C';
    NameStr[7] = HexDigit (CpuIdx >> 8);
    NameStr[8] = HexDigit (CpuIdx >> 4);
    NameStr[9] = HexDigit (CpuIdx);
    Status = AmlAppendBytes (&ScopeBody, NameStr, sizeof (NameStr));
  }

  // Name (_CPC, Package (23) { ... })
  if (!EFI_ERROR (Status)) Status = AmlAppendByte (&ScopeBody, 0x08); // NameOp
  if (!EFI_ERROR (Status)) Status = AmlAppendBytes (&ScopeBody, "_CPC", 4);
  if (!EFI_ERROR (Status)) Status = AmlAppendByte (&ScopeBody, 0x12); // PackageOp
  if (!EFI_ERROR (Status)) Status = AmlAppendPkgLength (&ScopeBody, 1 + CpcItems.Size);
  if (!EFI_ERROR (Status)) Status = AmlAppendByte (&ScopeBody, 23);   // NumElements = 23
  if (!EFI_ERROR (Status)) Status = AmlAppendBytes (&ScopeBody, CpcItems.Data, CpcItems.Size);

  // Name (_PSD, Package (1) { ... })
  if (!EFI_ERROR (Status)) Status = AmlAppendByte (&ScopeBody, 0x08); // NameOp
  if (!EFI_ERROR (Status)) Status = AmlAppendBytes (&ScopeBody, "_PSD", 4);
  if (!EFI_ERROR (Status)) Status = AmlAppendByte (&ScopeBody, 0x12); // PackageOp
  if (!EFI_ERROR (Status)) Status = AmlAppendPkgLength (&ScopeBody, 1 + PsdOuter.Size);
  if (!EFI_ERROR (Status)) Status = AmlAppendByte (&ScopeBody, 1);    // NumElements = 1
  if (!EFI_ERROR (Status)) Status = AmlAppendBytes (&ScopeBody, PsdOuter.Data, PsdOuter.Size);

  // Emit ScopeOp (0x10) + PkgLength + ScopeBody
  if (!EFI_ERROR (Status)) Status = AmlAppendByte (Out, 0x10);
  if (!EFI_ERROR (Status)) Status = AmlAppendPkgLength (Out, ScopeBody.Size);
  if (!EFI_ERROR (Status)) Status = AmlAppendBytes (Out, ScopeBody.Data, ScopeBody.Size);

Cleanup:
  if (CpcItems.Data != NULL) FreePool (CpcItems.Data);
  if (PsdInner.Data != NULL) FreePool (PsdInner.Data);
  if (PsdOuter.Data != NULL) FreePool (PsdOuter.Data);
  if (ScopeBody.Data != NULL) FreePool (ScopeBody.Data);
  return Status;
}

STATIC
BOOLEAN
HasPpttAcpiTable (
  VOID
  )
{
  EFI_ACPI_SDT_PROTOCOL  *AcpiSdt;
  EFI_STATUS             Status;
  UINTN                  Index;
  EFI_ACPI_SDT_HEADER    *Table;
  EFI_ACPI_TABLE_VERSION Version;
  UINTN                  TableKey;

  Status = gBS->LocateProtocol (&gEfiAcpiSdtProtocolGuid, NULL, (VOID **)&AcpiSdt);
  if (EFI_ERROR (Status) || (AcpiSdt == NULL)) {
    return FALSE;
  }

  for (Index = 0; ; Index++) {
    Status = AcpiSdt->GetAcpiTable (Index, &Table, &Version, &TableKey);
    if (EFI_ERROR (Status)) {
      break;
    }
    if ((Table != NULL) &&
        (Table->Signature == EFI_ACPI_6_3_PROCESSOR_PROPERTIES_TOPOLOGY_TABLE_STRUCTURE_SIGNATURE))
    {
      return TRUE;
    }
  }

  return FALSE;
}

STATIC
VOID
ResolveNestedCpuScopes (
  IN     VOID           *Fdt,
  IN     UINT32         NumCpus,
  IN OUT CPPC_CPU_INFO  *Cpus
  )
{
  INT32        CpusNode;
  INT32        CpuMapNode;
  INT32        SubNode;
  INT32        ClusterNode;
  INT32        CoreNode;
  UINT32       CpuPhandles[MAX_CPPC_CPUS];
  BOOLEAN      Assigned[MAX_CPPC_CPUS];
  UINT32       FoundCpus;
  UINT32       ClusterIdx;
  UINT32       Idx;
  CONST VOID   *Prop;
  INT32        PropLen;

  if (!HasPpttAcpiTable ()) {
    return;
  }

  CpusNode = FdtPathOffset (Fdt, "/cpus");
  if (CpusNode < 0) {
    return;
  }

  CpuMapNode = FdtSubnodeOffset (Fdt, CpusNode, "cpu-map");
  if (CpuMapNode < 0) {
    return;
  }

  ZeroMem (CpuPhandles, sizeof (CpuPhandles));
  ZeroMem (Assigned, sizeof (Assigned));
  FoundCpus = 0;

  for (SubNode = FdtFirstSubnode (Fdt, CpusNode);
       (SubNode >= 0) && (FoundCpus < NumCpus);
       SubNode = FdtNextSubnode (Fdt, SubNode))
  {
    Prop = FdtGetProp (Fdt, SubNode, "device_type", &PropLen);
    if ((Prop == NULL) || (PropLen < 4) || (AsciiStrCmp ((CONST CHAR8 *)Prop, "cpu") != 0)) {
      continue;
    }
    Prop = FdtGetProp (Fdt, SubNode, "phandle", &PropLen);
    if ((Prop != NULL) && (PropLen == (INT32)sizeof (UINT32))) {
      CpuPhandles[FoundCpus] = Fdt32ToCpu (ReadUnaligned32 ((CONST UINT32 *)Prop));
    }
    FoundCpus++;
  }

  if (FoundCpus != NumCpus) {
    return;
  }

  // Match KvmtoolCfgMgrDxe CpuMapParser + SsdtCpuTopologyGenerator CreateAmlCpuTopologyTree:
  // Package (C000) -> Cluster (C000, C001, ...) -> Core (local C000, C001, ... per cluster).
  ClusterIdx = 0;
  for (ClusterNode = FdtFirstSubnode (Fdt, CpuMapNode);
       ClusterNode >= 0;
       ClusterNode = FdtNextSubnode (Fdt, ClusterNode))
  {
    UINT32  LocalIdx = 0;

    for (CoreNode = FdtFirstSubnode (Fdt, ClusterNode);
         CoreNode >= 0;
         CoreNode = FdtNextSubnode (Fdt, CoreNode))
    {
      UINT32  TargetPhandle;

      Prop = FdtGetProp (Fdt, CoreNode, "cpu", &PropLen);
      if ((Prop == NULL) || (PropLen != (INT32)sizeof (UINT32))) {
        return;
      }
      TargetPhandle = Fdt32ToCpu (ReadUnaligned32 ((CONST UINT32 *)Prop));
      for (Idx = 0; Idx < NumCpus; Idx++) {
        if ((CpuPhandles[Idx] != 0) && (CpuPhandles[Idx] == TargetPhandle)) {
          Cpus[Idx].ClusterIdx  = ClusterIdx;
          Cpus[Idx].LocalCpuIdx = LocalIdx;
          Assigned[Idx]         = TRUE;
          LocalIdx++;
          break;
        }
      }
    }
    ClusterIdx++;
  }

  for (Idx = 0; Idx < NumCpus; Idx++) {
    if (!Assigned[Idx]) {
      return;
    }
  }

  for (Idx = 0; Idx < NumCpus; Idx++) {
    Cpus[Idx].UseNestedScope = TRUE;
  }
}

STATIC
EFI_STATUS
InstallCppcSsdt (
  VOID
  )
{
  EFI_STATUS                   Status;
  VOID                         *Hob;
  VOID                         *Fdt;
  INT32                        VcfNode;
  CONST CHAR8                  *Compat;
  CONST UINT8                  *RegBytes;
  INT32                        Len;
  UINT64                       Base;
  UINT64                       Size;
  UINT32                       NumCpus;
  CPPC_CPU_INFO                Cpus[MAX_CPPC_CPUS];
  UINT32                       Idx;
  UINT32                       Jdx;
  AML_BUF                      AmlBody;
  UINT32                       TableLen;
  UINT8                        *TableBuf;
  EFI_ACPI_DESCRIPTION_HEADER  *Hdr;
  EFI_ACPI_TABLE_PROTOCOL      *AcpiTableProtocol;
  UINTN                        TableKey;

  Hob = GetFirstGuidHob (&gFdtHobGuid);
  if ((Hob == NULL) || (GET_GUID_HOB_DATA_SIZE (Hob) != sizeof (UINT64))) {
    return EFI_NOT_FOUND;
  }

  Fdt = (VOID *)(UINTN)(*(CONST UINT64 *)GET_GUID_HOB_DATA (Hob));
  if ((Fdt == NULL) || (FdtCheckHeader (Fdt) != 0)) {
    return EFI_NOT_FOUND;
  }

  VcfNode = FdtPathOffset (Fdt, "/cpufreq");
  if (VcfNode < 0) {
    return EFI_NOT_FOUND;
  }

  Compat = FdtGetProp (Fdt, VcfNode, "compatible", &Len);
  if ((Compat == NULL) || (AsciiStrStr (Compat, "qemu,virtual-cpufreq") == NULL)) {
    return EFI_NOT_FOUND;
  }

  RegBytes = FdtGetProp (Fdt, VcfNode, "reg", &Len);
  if ((RegBytes == NULL) || (Len < 16)) {
    return EFI_NOT_FOUND;
  }

  Base    = Fdt64ToCpu (ReadUnaligned64 ((CONST UINT64 *)RegBytes));
  Size    = Fdt64ToCpu (ReadUnaligned64 ((CONST UINT64 *)(RegBytes + sizeof (UINT64))));
  NumCpus = (UINT32)(Size / VCPUFREQ_STRIDE);
  if (NumCpus == 0) {
    return EFI_NOT_FOUND;
  }
  if (NumCpus > MAX_CPPC_CPUS) {
    NumCpus = MAX_CPPC_CPUS;
  }

  ZeroMem (Cpus, sizeof (Cpus));
  for (Idx = 0; Idx < NumCpus; Idx++) {
    UINT64  CpuBase = Base + (UINT64)Idx * VCPUFREQ_STRIDE;
    UINT32  MaxKHz  = MmioRead32 ((UINTN)(CpuBase + VCPUFREQ_PCPU_FMAX_OFF));
    UINT32  MinKHz  = MmioRead32 ((UINTN)(CpuBase + VCPUFREQ_PCPU_FMIN_OFF));
    UINT32  Domain  = MmioRead32 ((UINTN)(CpuBase + VCPUFREQ_PERF_DOMAIN_OFF));

    // Guard: if crosvm does not expose extended CPPC v3 registers (+0x34),
    // skip installing _CPC cleanly so older crosvm binaries remain unaffected.
    if ((MaxKHz < 100000U) || (MaxKHz > 10000000U)) {
      DEBUG ((DEBUG_INFO, "GunyahCppc: CPU%u PCPU_FMAX=%u unsupported; skipping CPPC SSDT\n", Idx, MaxKHz));
      return EFI_UNSUPPORTED;
    }
    if ((MinKHz == 0) || (MinKHz > MaxKHz)) {
      MinKHz = MaxKHz / 4U;
    }

    Cpus[Idx].MmioBase = CpuBase;
    Cpus[Idx].MaxKHz   = MaxKHz;
    Cpus[Idx].MinKHz   = MinKHz;
    Cpus[Idx].DomainId = Domain;
  }

  // Compute number of CPUs sharing each performance domain for _PSD.
  for (Idx = 0; Idx < NumCpus; Idx++) {
    UINT32  Cnt = 0;
    for (Jdx = 0; Jdx < NumCpus; Jdx++) {
      if (Cpus[Jdx].DomainId == Cpus[Idx].DomainId) {
        Cnt++;
      }
    }
    Cpus[Idx].DomainCount = (Cnt > 0) ? Cnt : 1;
  }

  // Detect whether SsdtCpuTopologyGenerator emitted nested Package/Cluster CPU
  // scopes (via PR #6 PPTT + /cpus/cpu-map) or flat \_SB.C000..C00N scopes.
  ResolveNestedCpuScopes (Fdt, NumCpus, Cpus);

  ZeroMem (&AmlBody, sizeof (AmlBody));
  for (Idx = 0; Idx < NumCpus; Idx++) {
    Status = BuildCpuScopeAml (Idx, &Cpus[Idx], &AmlBody);
    if (EFI_ERROR (Status)) {
      if (AmlBody.Data != NULL) {
        FreePool (AmlBody.Data);
      }
      return Status;
    }
  }

  TableLen = sizeof (EFI_ACPI_DESCRIPTION_HEADER) + AmlBody.Size;
  TableBuf = AllocateZeroPool (TableLen);
  if (TableBuf == NULL) {
    FreePool (AmlBody.Data);
    return EFI_OUT_OF_RESOURCES;
  }

  Hdr                  = (EFI_ACPI_DESCRIPTION_HEADER *)TableBuf;
  Hdr->Signature       = EFI_ACPI_6_3_SECONDARY_SYSTEM_DESCRIPTION_TABLE_SIGNATURE;
  Hdr->Length          = TableLen;
  Hdr->Revision        = 2;
  CopyMem (Hdr->OemId, CPPC_OEM_ID, 6);
  CopyMem (&Hdr->OemTableId, CPPC_OEM_TABLE_ID, 8);
  Hdr->OemRevision     = CPPC_OEM_REVISION;
  Hdr->CreatorId       = SIGNATURE_32 ('D', 'V', 'M', ' ');
  Hdr->CreatorRevision = 1;

  CopyMem (TableBuf + sizeof (EFI_ACPI_DESCRIPTION_HEADER), AmlBody.Data, AmlBody.Size);
  FreePool (AmlBody.Data);

  Status = gBS->LocateProtocol (&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&AcpiTableProtocol);
  if (EFI_ERROR (Status)) {
    FreePool (TableBuf);
    return Status;
  }

  Status = AcpiTableProtocol->InstallAcpiTable (AcpiTableProtocol, TableBuf, TableLen, &TableKey);
  FreePool (TableBuf);

  if (!EFI_ERROR (Status)) {
    DEBUG ((DEBUG_INFO, "GunyahCppc: Installed CPPC v3 SSDT for %u CPUs (Key=0x%lx)\n", NumCpus, TableKey));
  }
  return Status;
}

STATIC
VOID
EFIAPI
OnReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if (mCppcInstalled) {
    return;
  }

  mCppcInstalled = TRUE;
  InstallCppcSsdt ();
  gBS->CloseEvent (Event);
}

EFI_STATUS
EFIAPI
GunyahCppcAcpiDxeEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  EFI_EVENT   ReadyToBootEvent;

  // Defer installation to ReadyToBoot so DynamicTableManagerDxe has already
  // installed SsdtCpuTopology (\_SB.C000..C00N) earlier in XSDT.
  Status = EfiCreateEventReadyToBootEx (
             TPL_CALLBACK,
             OnReadyToBoot,
             NULL,
             &ReadyToBootEvent
             );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahCppc: Failed to register ReadyToBoot event (%r)\n", Status));
  }

  return EFI_SUCCESS;
}
