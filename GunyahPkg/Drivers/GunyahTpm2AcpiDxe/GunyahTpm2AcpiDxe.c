/** @file
  TPM 2.0 CRB ACPI table + SSDT generator for Windows-on-ARM.

  When crosvm exposes a `tcg,tpm-crb` device tree node, this driver publishes:
    - If `crb-shared-buf` is present (Gunyah pseudo-unprotected shared RAM):
        * ACPI `TPM2` table (Start Method 8 = CRB with ACPI Start, Control Area = SharedBase + 0x40),
        * ACPI SSDT defining `\_SB_.TPM0` (`_HID = "MSFT0101"`, `_CRS` = SharedBase/4 KiB,
          and `_DSM` Start Function ringing the 32-bit MMIO doorbell at `0x8000`).
    - Otherwise (classic MMIO CRB):
        * ACPI `TPM2` table (Start Method 7 = CRB, Control Area = RegBase + 0x40),
        * ACPI SSDT defining `\_SB_.TPM0` (`_HID = "MSFT0101"`, `_CRS` = RegBase/4 KiB).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <PiDxe.h>
#include <IndustryStandard/Acpi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DxeServicesTableLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/AcpiTable.h>
#include <Protocol/FdtClient.h>

#define TPM_CRB_COMPAT                    "tcg,tpm-crb"
#define TPM_CRB_CTRL_AREA_OFFSET          0x40
#define TPM2_START_METHOD_CRB             7
#define TPM2_START_METHOD_CRB_WITH_ACPI   8

#pragma pack(1)
typedef struct {
  EFI_ACPI_DESCRIPTION_HEADER  Header;
  UINT16                       PlatformClass;
  UINT16                       Reserved;
  UINT64                       AddressOfControlArea;
  UINT32                       StartMethod;
  UINT8                        StartMethodParameters[12];
} GUNYAH_TPM2_ACPI_TABLE;
#pragma pack()

extern CHAR8  tpm2ssdttemplate_aml_code[];

// Exact 12-byte ACPI Memory32Fixed(ReadWrite, 0x5A5A5000, 0x00001000) descriptor in Tpm2SsdtTemplate.asl
STATIC CONST UINT8  mMem32Sentinel[12] = {
  0x86, 0x09, 0x00, 0x01,
  0x00, 0x50, 0x5A, 0x5A,
  0x00, 0x10, 0x00, 0x00
};

STATIC
EFI_STATUS
PatchMem32DescriptorInPlace (
  IN OUT UINT8   *AmlBuf,
  IN     UINT32  AmlLen,
  IN     UINT32  BaseAddr,
  IN     UINT32  Length
  )
{
  UINT32  Idx;

  if (AmlLen < sizeof (mMem32Sentinel)) {
    return EFI_INVALID_PARAMETER;
  }

  for (Idx = 0; Idx <= AmlLen - sizeof (mMem32Sentinel); Idx++) {
    if (CompareMem (AmlBuf + Idx, mMem32Sentinel, sizeof (mMem32Sentinel)) == 0) {
      CopyMem (AmlBuf + Idx + 4, &BaseAddr, sizeof (UINT32));
      CopyMem (AmlBuf + Idx + 8, &Length, sizeof (UINT32));
      return EFI_SUCCESS;
    }
  }

  return EFI_NOT_FOUND;
}

STATIC
EFI_STATUS
InstallTpm2Acpi (
  VOID
  )
{
  EFI_STATUS                   Status;
  FDT_CLIENT_PROTOCOL          *FdtClient;
  EFI_ACPI_TABLE_PROTOCOL      *AcpiTableProtocol;
  INT32                        Node;
  CONST UINT64                 *Reg;
  UINT32                       RegSize;
  CONST UINT64                 *SharedProp;
  UINT32                       SharedPropSize;
  UINT64                       DoorbellBase;
  UINT64                       DoorbellSize;
  UINT64                       CrsBase;
  UINT64                       CrsSize;
  UINT32                       StartMethod;
  GUNYAH_TPM2_ACPI_TABLE       Tpm2Table;
  CONST EFI_ACPI_DESCRIPTION_HEADER  *TemplateHdr;
  EFI_ACPI_DESCRIPTION_HEADER  *SsdtCopy;
  UINTN                        TableKey;

  Status = gBS->LocateProtocol (&gFdtClientProtocolGuid, NULL, (VOID **)&FdtClient);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = FdtClient->FindCompatibleNode (FdtClient, TPM_CRB_COMPAT, &Node);
  if (EFI_ERROR (Status)) {
    return EFI_NOT_FOUND;
  }

  Status = FdtClient->GetNodeProperty (FdtClient, Node, "reg", (CONST VOID **)&Reg, &RegSize);
  if (EFI_ERROR (Status) || (RegSize < 2 * sizeof (UINT64))) {
    DEBUG ((DEBUG_ERROR, "GunyahTpm2: invalid reg property (%r, len=%u)\n", Status, RegSize));
    return EFI_PROTOCOL_ERROR;
  }

  DoorbellBase = SwapBytes64 (Reg[0]);
  DoorbellSize = SwapBytes64 (Reg[1]);
  if ((DoorbellSize < 0x1000) || (DoorbellBase > MAX_UINT32) || (DoorbellBase + DoorbellSize > SIZE_4GB)) {
    return EFI_PROTOCOL_ERROR;
  }

  // Prefer Start Method 8 (Gunyah-shared RAM CRB + ACPI _DSM doorbell) when advertised by crosvm.
  CrsBase     = DoorbellBase;
  CrsSize     = DoorbellSize;
  StartMethod = TPM2_START_METHOD_CRB;

  Status = FdtClient->GetNodeProperty (
                        FdtClient,
                        Node,
                        "crb-shared-buf",
                        (CONST VOID **)&SharedProp,
                        &SharedPropSize
                        );
  if (!EFI_ERROR (Status) && (SharedPropSize >= 2 * sizeof (UINT64))) {
    UINT64  SharedBase;
    UINT64  SharedSize;

    SharedBase = SwapBytes64 (SharedProp[0]);
    SharedSize = SwapBytes64 (SharedProp[1]);
    if ((SharedSize >= 0x1000) && (SharedBase <= MAX_UINT32) && (SharedBase + SharedSize <= SIZE_4GB)) {
      CrsBase     = SharedBase;
      CrsSize     = SharedSize;
      StartMethod = TPM2_START_METHOD_CRB_WITH_ACPI;

      // Ensure the shared CRB page is marked EfiReservedMemoryType in the UEFI memory map.
      Status = gDS->AddMemorySpace (
                      EfiGcdMemoryTypeReserved,
                      SharedBase,
                      SharedSize,
                      EFI_MEMORY_UC | EFI_MEMORY_WC | EFI_MEMORY_WT | EFI_MEMORY_WB
                      );
      if (EFI_ERROR (Status) && (Status != EFI_ACCESS_DENIED)) {
        DEBUG ((DEBUG_WARN, "GunyahTpm2: AddMemorySpace(0x%lx, 0x%lx) -> %r\n", SharedBase, SharedSize, Status));
      }
    }
  }

  Status = gBS->LocateProtocol (&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&AcpiTableProtocol);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  // 1) Install ACPI TPM2 table (Rev 4, 64 bytes with zeroed StartMethodParameters).
  ZeroMem (&Tpm2Table, sizeof (Tpm2Table));
  Tpm2Table.Header.Signature       = SIGNATURE_32 ('T', 'P', 'M', '2');
  Tpm2Table.Header.Length          = sizeof (GUNYAH_TPM2_ACPI_TABLE);
  Tpm2Table.Header.Revision        = 4;
  CopyMem (Tpm2Table.Header.OemId, "LENOVO", 6);
  CopyMem (&Tpm2Table.Header.OemTableId, "CB-TPM2 ", 8);
  Tpm2Table.Header.OemRevision     = 0x00001320;
  Tpm2Table.Header.CreatorId       = SIGNATURE_32 ('L', 'N', 'V', ' ');
  Tpm2Table.Header.CreatorRevision = 0x00000001;
  Tpm2Table.PlatformClass          = 0;
  Tpm2Table.Reserved               = 0;
  Tpm2Table.AddressOfControlArea   = CrsBase + TPM_CRB_CTRL_AREA_OFFSET;
  Tpm2Table.StartMethod            = StartMethod;

  Status = AcpiTableProtocol->InstallAcpiTable (
                                AcpiTableProtocol,
                                &Tpm2Table,
                                sizeof (Tpm2Table),
                                &TableKey
                                );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahTpm2: InstallAcpiTable(TPM2) failed: %r\n", Status));
    return Status;
  }

  // 2) Copy compiled SSDT template, patch Memory32Fixed base/length in place, and install.
  TemplateHdr = (CONST EFI_ACPI_DESCRIPTION_HEADER *)tpm2ssdttemplate_aml_code;
  SsdtCopy    = AllocateCopyPool (TemplateHdr->Length, TemplateHdr);
  if (SsdtCopy == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = PatchMem32DescriptorInPlace (
             (UINT8 *)SsdtCopy,
             SsdtCopy->Length,
             (UINT32)CrsBase,
             (UINT32)CrsSize
             );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahTpm2: Memory32Fixed sentinel not found in SSDT template\n"));
    FreePool (SsdtCopy);
    return Status;
  }

  SsdtCopy->Checksum = 0;
  SsdtCopy->Checksum = CalculateCheckSum8 ((UINT8 *)SsdtCopy, SsdtCopy->Length);

  Status = AcpiTableProtocol->InstallAcpiTable (
                                AcpiTableProtocol,
                                SsdtCopy,
                                SsdtCopy->Length,
                                &TableKey
                                );
  FreePool (SsdtCopy);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahTpm2: InstallAcpiTable(SSDT) failed: %r\n", Status));
    return Status;
  }

  DEBUG ((
    DEBUG_INFO,
    "GunyahTpm2: installed TPM2 (StartMethod=%u, ctrl=0x%lx) + MSFT0101 SSDT (crs=0x%lx, size=0x%lx, doorbell=0x%lx)\n",
    StartMethod,
    CrsBase + TPM_CRB_CTRL_AREA_OFFSET,
    CrsBase,
    CrsSize,
    DoorbellBase
    ));

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
GunyahTpm2AcpiDxeEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;

  Status = InstallTpm2Acpi ();
  if (EFI_ERROR (Status) && (Status != EFI_NOT_FOUND)) {
    DEBUG ((DEBUG_ERROR, "GunyahTpm2: ACPI install failed: %r\n", Status));
  }

  return EFI_SUCCESS;
}
