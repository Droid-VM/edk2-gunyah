/** @file
  TPM 2.0 CRB ACPI table + SSDT generator for Windows-on-ARM.

  When crosvm exposes a `tcg,tpm-crb` device tree node, this driver publishes:
    - If `crb-shared-buf` is present (Gunyah pseudo-unprotected shared RAM):
        * ACPI `TPM2` table (Start Method 8 = CRB with ACPI Start, Control Area = SharedBase + 0x40),
        * ACPI SSDT defining `\_SB_.TPM0` (`_HID = "MSFT0101"`, `_CRS` = SharedBase/SharedSize,
          and `_DSM` Start Function ringing the 32-bit MMIO doorbell at FDT `reg` base).
    - Otherwise (classic MMIO CRB):
        * ACPI `TPM2` table (Start Method 7 = CRB, Control Area = RegBase + 0x40),
        * ACPI SSDT defining `\_SB_.TPM0` (`_HID = "MSFT0101"`, `_CRS` = RegBase/RegSize).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <PiDxe.h>
#include <IndustryStandard/Acpi.h>
#include <Library/AmlLib/AmlLib.h>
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
extern CHAR8  tpm2ssdtmmiotemplate_aml_code[];

STATIC
EFI_STATUS
BuildTpm2Ssdt (
  IN  UINT32                        CrsBase,
  IN  UINT32                        CrsSize,
  IN  UINT64                        DoorbellBase,
  IN  UINT32                        StartMethod,
  OUT EFI_ACPI_DESCRIPTION_HEADER   **OutTable
  )
{
  EFI_STATUS              Status;
  CONST CHAR8             *TemplateCode;
  AML_ROOT_NODE_HANDLE    RootNode;
  AML_OBJECT_NODE_HANDLE  Tpm0Node;
  AML_OBJECT_NODE_HANDLE  DbasNode;
  AML_OBJECT_NODE_HANDLE  CrsNode;

  TemplateCode = (StartMethod == TPM2_START_METHOD_CRB_WITH_ACPI)
                   ? tpm2ssdttemplate_aml_code
                   : tpm2ssdtmmiotemplate_aml_code;

  RootNode = NULL;
  Status = AmlParseDefinitionBlock (
             (CONST EFI_ACPI_DESCRIPTION_HEADER *)TemplateCode,
             &RootNode
             );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahTpm2: AmlParseDefinitionBlock failed: %r\n", Status));
    return Status;
  }

  Status = AmlFindNode (RootNode, "\\_SB_.TPM0", &Tpm0Node);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahTpm2: \\_SB_.TPM0 not found in template: %r\n", Status));
    goto Cleanup;
  }

  if (StartMethod == TPM2_START_METHOD_CRB_WITH_ACPI) {
    Status = AmlFindNode (RootNode, "\\_SB_.TPM0.DBAS", &DbasNode);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "GunyahTpm2: \\_SB_.TPM0.DBAS not found in template: %r\n", Status));
      goto Cleanup;
    }

    Status = AmlNameOpUpdateInteger (DbasNode, DoorbellBase);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "GunyahTpm2: failed to patch DBAS=0x%lx: %r\n", DoorbellBase, Status));
      goto Cleanup;
    }
  }

  Status = AmlCodeGenNameResourceTemplate ("_CRS", Tpm0Node, &CrsNode);
  if (EFI_ERROR (Status)) {
    goto Cleanup;
  }

  Status = AmlCodeGenRdMemory32Fixed (TRUE, CrsBase, CrsSize, CrsNode, NULL);
  if (EFI_ERROR (Status)) {
    goto Cleanup;
  }

  Status = AmlSerializeDefinitionBlock (RootNode, OutTable);

Cleanup:
  if (RootNode != NULL) {
    AmlDeleteTree (RootNode);
  }
  return Status;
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
  CONST UINT8                  *RegBytes;
  UINT32                       RegSize;
  CONST UINT8                  *SharedBytes;
  UINT32                       SharedPropSize;
  UINT64                       DoorbellBase;
  UINT64                       DoorbellSize;
  UINT64                       CrsBase;
  UINT64                       CrsSize;
  UINT32                       StartMethod;
  GUNYAH_TPM2_ACPI_TABLE       Tpm2Table;
  EFI_ACPI_DESCRIPTION_HEADER  *SsdtTable;
  UINTN                        Tpm2TableKey;
  UINTN                        SsdtTableKey;

  Status = gBS->LocateProtocol (&gFdtClientProtocolGuid, NULL, (VOID **)&FdtClient);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = FdtClient->FindCompatibleNode (FdtClient, TPM_CRB_COMPAT, &Node);
  if (EFI_ERROR (Status)) {
    return EFI_NOT_FOUND;
  }

  Status = FdtClient->GetNodeProperty (FdtClient, Node, "reg", (CONST VOID **)&RegBytes, &RegSize);
  if (EFI_ERROR (Status) || (RegSize < 2 * sizeof (UINT64))) {
    DEBUG ((DEBUG_ERROR, "GunyahTpm2: invalid reg property (%r, len=%u)\n", Status, RegSize));
    return EFI_PROTOCOL_ERROR;
  }

  DoorbellBase = SwapBytes64 (ReadUnaligned64 ((CONST UINT64 *)RegBytes));
  DoorbellSize = SwapBytes64 (ReadUnaligned64 ((CONST UINT64 *)(RegBytes + sizeof (UINT64))));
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
                        (CONST VOID **)&SharedBytes,
                        &SharedPropSize
                        );
  if (!EFI_ERROR (Status) && (SharedPropSize >= 2 * sizeof (UINT64))) {
    UINT64  SharedBase;
    UINT64  SharedSize;

    SharedBase = SwapBytes64 (ReadUnaligned64 ((CONST UINT64 *)SharedBytes));
    SharedSize = SwapBytes64 (ReadUnaligned64 ((CONST UINT64 *)(SharedBytes + sizeof (UINT64))));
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

  // 1) Build SSDT via AmlLib first so a failure cannot leave an orphaned TPM2 table.
  SsdtTable = NULL;
  Status = BuildTpm2Ssdt ((UINT32)CrsBase, (UINT32)CrsSize, DoorbellBase, StartMethod, &SsdtTable);
  if (EFI_ERROR (Status) || (SsdtTable == NULL)) {
    DEBUG ((DEBUG_ERROR, "GunyahTpm2: BuildTpm2Ssdt failed: %r\n", Status));
    return Status;
  }

  // 2) Install ACPI TPM2 table (Rev 4, 64 bytes with zeroed StartMethodParameters).
  ZeroMem (&Tpm2Table, sizeof (Tpm2Table));
  Tpm2Table.Header.Signature       = SIGNATURE_32 ('T', 'P', 'M', '2');
  Tpm2Table.Header.Length          = sizeof (GUNYAH_TPM2_ACPI_TABLE);
  Tpm2Table.Header.Revision        = 4;
  CopyMem (Tpm2Table.Header.OemId, "DROIDV", 6);
  CopyMem (&Tpm2Table.Header.OemTableId, "DVM-TPM2", 8);
  Tpm2Table.Header.OemRevision     = 0x00001320;
  Tpm2Table.Header.CreatorId       = SIGNATURE_32 ('D', 'R', 'V', 'M');
  Tpm2Table.Header.CreatorRevision = 0x00000001;
  Tpm2Table.PlatformClass          = 0;
  Tpm2Table.Reserved               = 0;
  Tpm2Table.AddressOfControlArea   = CrsBase + TPM_CRB_CTRL_AREA_OFFSET;
  Tpm2Table.StartMethod            = StartMethod;

  Tpm2TableKey = 0;
  Status = AcpiTableProtocol->InstallAcpiTable (
                                AcpiTableProtocol,
                                &Tpm2Table,
                                sizeof (Tpm2Table),
                                &Tpm2TableKey
                                );
  if (EFI_ERROR (Status)) {
    FreePool (SsdtTable);
    DEBUG ((DEBUG_ERROR, "GunyahTpm2: InstallAcpiTable(TPM2) failed: %r\n", Status));
    return Status;
  }

  // 3) Install SSDT; uninstall TPM2 if SSDT installation fails.
  SsdtTableKey = 0;
  Status = AcpiTableProtocol->InstallAcpiTable (
                                AcpiTableProtocol,
                                SsdtTable,
                                SsdtTable->Length,
                                &SsdtTableKey
                                );
  FreePool (SsdtTable);
  if (EFI_ERROR (Status)) {
    AcpiTableProtocol->UninstallAcpiTable (AcpiTableProtocol, Tpm2TableKey);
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
