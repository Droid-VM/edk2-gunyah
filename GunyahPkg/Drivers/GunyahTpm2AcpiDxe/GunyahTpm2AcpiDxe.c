/** @file
  TPM 2.0 CRB ACPI table + SSDT generator for Windows-on-ARM.

  When crosvm exposes a `tcg,tpm-crb` device tree node, this driver publishes:
    - ACPI `TPM2` table (Start Method 7 = CRB, Control Area = Base + 0x40),
    - ACPI SSDT defining `\_SB_.TPM0` (`_HID = "MSFT0101"`, `_CRS` = 4 KiB MMIO).

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

#include <PiDxe.h>
#include <IndustryStandard/Acpi.h>
#include <Library/AmlLib/AmlLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/AcpiTable.h>
#include <Protocol/FdtClient.h>

#define TPM_CRB_COMPAT            "tcg,tpm-crb"
#define TPM_CRB_DEFAULT_BASE      0x00008000ULL
#define TPM_CRB_DEFAULT_SIZE      0x00001000ULL
#define TPM_CRB_CTRL_AREA_OFFSET  0x40
#define TPM2_START_METHOD_CRB     7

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

STATIC
EFI_STATUS
PatchTpm0Crs (
  IN AML_ROOT_NODE_HANDLE  RootNode,
  IN UINT64                TpmBase,
  IN UINT64                TpmSize
  )
{
  EFI_STATUS              Status;
  AML_OBJECT_NODE_HANDLE  CrsNode;
  AML_DATA_NODE_HANDLE    RdNode;

  Status = AmlFindNode (RootNode, "\\_SB_.TPM0._CRS", &CrsNode);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahTpm2: AmlFindNode(TPM0._CRS) failed: %r\n", Status));
    return Status;
  }

  Status = AmlNameOpGetFirstRdNode (CrsNode, &RdNode);
  if (EFI_ERROR (Status) || (RdNode == NULL)) {
    DEBUG ((DEBUG_ERROR, "GunyahTpm2: TPM0._CRS first RD node missing: %r\n", Status));
    return EFI_NOT_FOUND;
  }

  Status = AmlDetachNode ((AML_NODE_HANDLE)RdNode);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = AmlDeleteTree ((AML_NODE_HANDLE)RdNode);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = AmlCodeGenRdMemory32Fixed (
             TRUE,
             (UINT32)TpmBase,
             (UINT32)TpmSize,
             CrsNode,
             NULL
             );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahTpm2: AmlCodeGenRdMemory32Fixed failed: %r\n", Status));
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
  CONST UINT64                 *Reg;
  UINT32                       RegSize;
  UINT64                       TpmBase;
  UINT64                       TpmSize;
  GUNYAH_TPM2_ACPI_TABLE       Tpm2Table;
  AML_ROOT_NODE_HANDLE         RootNode;
  EFI_ACPI_DESCRIPTION_HEADER  *SsdtTable;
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

  TpmBase = SwapBytes64 (Reg[0]);
  TpmSize = SwapBytes64 (Reg[1]);
  if ((TpmSize < 0x1000) || (TpmBase > MAX_UINT32) || (TpmBase + TpmSize > SIZE_4GB)) {
    return EFI_PROTOCOL_ERROR;
  }

  Status = gBS->LocateProtocol (&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&AcpiTableProtocol);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  // 1) Install ACPI TPM2 table (Rev 4, 64 bytes with zeroed StartMethodParameters, Start Method 7 = CRB).
  ZeroMem (&Tpm2Table, sizeof (Tpm2Table));
  Tpm2Table.Header.Signature       = SIGNATURE_32 ('T', 'P', 'M', '2');
  Tpm2Table.Header.Length          = sizeof (GUNYAH_TPM2_ACPI_TABLE);
  Tpm2Table.Header.Revision        = 4;
  CopyMem (Tpm2Table.Header.OemId, "LENOVO", 6);
  CopyMem (&Tpm2Table.Header.OemTableId, "TP-TPM2 ", 8);
  Tpm2Table.Header.OemRevision     = 0x00001320;
  Tpm2Table.Header.CreatorId       = SIGNATURE_32 ('L', 'N', 'V', ' ');
  Tpm2Table.Header.CreatorRevision = 0x00000001;
  Tpm2Table.PlatformClass          = 0;
  Tpm2Table.Reserved               = 0;
  Tpm2Table.AddressOfControlArea   = TpmBase + TPM_CRB_CTRL_AREA_OFFSET;
  Tpm2Table.StartMethod            = TPM2_START_METHOD_CRB;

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

  // 2) Install TPM0 (MSFT0101) SSDT. Use the iasl-compiled template directly when
  //    base/size match the default 0x8000/0x1000 to avoid unnecessary AML rewriting.
  if ((TpmBase == TPM_CRB_DEFAULT_BASE) && (TpmSize == TPM_CRB_DEFAULT_SIZE)) {
    CONST EFI_ACPI_DESCRIPTION_HEADER  *TemplateHdr =
      (CONST EFI_ACPI_DESCRIPTION_HEADER *)tpm2ssdttemplate_aml_code;
    Status = AcpiTableProtocol->InstallAcpiTable (
                                  AcpiTableProtocol,
                                  (VOID *)TemplateHdr,
                                  TemplateHdr->Length,
                                  &TableKey
                                  );
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "GunyahTpm2: InstallAcpiTable(SSDT template) failed: %r\n", Status));
      return Status;
    }
  } else {
    Status = AmlParseDefinitionBlock (
               (CONST EFI_ACPI_DESCRIPTION_HEADER *)tpm2ssdttemplate_aml_code,
               &RootNode
               );
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "GunyahTpm2: AmlParseDefinitionBlock failed: %r\n", Status));
      return Status;
    }

    Status = PatchTpm0Crs (RootNode, TpmBase, TpmSize);
    if (EFI_ERROR (Status)) {
      AmlDeleteTree (RootNode);
      return Status;
    }

    Status = AmlSerializeDefinitionBlock (RootNode, &SsdtTable);
    AmlDeleteTree (RootNode);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "GunyahTpm2: AmlSerializeDefinitionBlock failed: %r\n", Status));
      return Status;
    }

    Status = AcpiTableProtocol->InstallAcpiTable (
                                  AcpiTableProtocol,
                                  SsdtTable,
                                  SsdtTable->Length,
                                  &TableKey
                                  );
    FreePool (SsdtTable);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "GunyahTpm2: InstallAcpiTable(SSDT) failed: %r\n", Status));
      return Status;
    }
  }

  DEBUG ((
    DEBUG_INFO,
    "GunyahTpm2: TPM2 + MSFT0101 SSDT installed base=0x%lx size=0x%lx ctrl=0x%lx\n",
    TpmBase,
    TpmSize,
    TpmBase + TPM_CRB_CTRL_AREA_OFFSET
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
