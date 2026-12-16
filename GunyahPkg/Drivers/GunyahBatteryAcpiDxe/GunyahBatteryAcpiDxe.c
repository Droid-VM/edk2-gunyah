/** @file
  DroidVM Goldfish Battery ACPI SSDT generator.

  When crosvm runs with `--battery type=goldfish`, it publishes a
  `google,goldfish-battery` device tree node. Linux and UniXNU consume the FDT
  node directly, while Windows-on-ARM boots exclusively via ACPI. This driver
  translates that FDT node into an ACPI SSDT containing:
    - BTR0 (PNP0C02) reserving the MMIO page,
    - AC0  (ACPI0003) AC adapter,
    - BAT0 (PNP0C0A) Control Method Battery (in-box CmBatt.sys),
    - GEDB (ACPI0013) Generic Event Device for live status/AC interrupts.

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

#define GOLDFISH_BATTERY_COMPAT  "google,goldfish-battery"
#define GIC_FDT_IRQ_TYPE_SPI     0
#define GIC_SPI_BASE             32

extern CHAR8  batteryssdttemplate_aml_code[];

STATIC
EFI_STATUS
PatchIntegerNode (
  IN AML_ROOT_NODE_HANDLE  RootNode,
  IN CONST CHAR8           *Path,
  IN UINT64                Value
  )
{
  EFI_STATUS              Status;
  AML_OBJECT_NODE_HANDLE  NameOpNode;

  Status = AmlFindNode (RootNode, Path, &NameOpNode);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahBattery: AmlFindNode(%a) failed: %r\n", Path, Status));
    return Status;
  }

  Status = AmlNameOpUpdateInteger (NameOpNode, Value);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahBattery: AmlNameOpUpdateInteger(%a, 0x%lx) failed: %r\n", Path, Value, Status));
  }

  return Status;
}

STATIC
EFI_STATUS
PatchBtr0Crs (
  IN AML_ROOT_NODE_HANDLE  RootNode,
  IN UINT64                BatBase,
  IN UINT64                BatSize
  )
{
  EFI_STATUS              Status;
  AML_OBJECT_NODE_HANDLE  CrsNode;
  AML_DATA_NODE_HANDLE    RdNode;

  Status = AmlFindNode (RootNode, "\\_SB_.BTR0._CRS", &CrsNode);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahBattery: AmlFindNode(BTR0._CRS) failed: %r\n", Status));
    return Status;
  }

  Status = AmlNameOpGetFirstRdNode (CrsNode, &RdNode);
  if (EFI_ERROR (Status) || (RdNode == NULL)) {
    DEBUG ((DEBUG_ERROR, "GunyahBattery: BTR0._CRS first RD node missing: %r\n", Status));
    return EFI_NOT_FOUND;
  }

  if ((BatBase <= MAX_UINT32) && (BatSize <= MAX_UINT32) &&
      (BatBase + BatSize <= SIZE_4GB))
  {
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
               (UINT32)BatBase,
               (UINT32)BatSize,
               CrsNode,
               NULL
               );
  } else {
    Status = AmlUpdateRdQWord (RdNode, BatBase, BatSize);
  }

  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahBattery: failed to update BTR0._CRS: %r\n", Status));
  }

  return Status;
}

STATIC
EFI_STATUS
PatchGedIrq (
  IN AML_ROOT_NODE_HANDLE  RootNode,
  IN UINT32                GicIntId
  )
{
  EFI_STATUS              Status;
  AML_OBJECT_NODE_HANDLE  CrsNode;
  AML_DATA_NODE_HANDLE    RdNode;

  Status = AmlFindNode (RootNode, "\\_SB_.GEDB._CRS", &CrsNode);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahBattery: AmlFindNode(GEDB._CRS) failed: %r\n", Status));
    return Status;
  }

  Status = AmlNameOpGetFirstRdNode (CrsNode, &RdNode);
  if (EFI_ERROR (Status) || (RdNode == NULL)) {
    DEBUG ((DEBUG_ERROR, "GunyahBattery: GEDB._CRS first RD node missing: %r\n", Status));
    return EFI_NOT_FOUND;
  }

  Status = AmlUpdateRdInterrupt (RdNode, GicIntId);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahBattery: AmlUpdateRdInterrupt(%u) failed: %r\n", GicIntId, Status));
  }

  return Status;
}

STATIC
EFI_STATUS
InstallBatterySsdt (
  VOID
  )
{
  EFI_STATUS                   Status;
  FDT_CLIENT_PROTOCOL          *FdtClient;
  EFI_ACPI_TABLE_PROTOCOL      *AcpiTableProtocol;
  INT32                        Node;
  CONST UINT64                 *Reg;
  UINT32                       RegSize;
  CONST UINT32                 *Irqs;
  UINT32                       IrqsSize;
  UINT64                       BatBase;
  UINT64                       BatSize;
  UINT32                       GicIntId;
  AML_ROOT_NODE_HANDLE         RootNode;
  EFI_ACPI_DESCRIPTION_HEADER  *Table;
  UINTN                        TableKey;

  Status = gBS->LocateProtocol (&gFdtClientProtocolGuid, NULL, (VOID **)&FdtClient);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = FdtClient->FindCompatibleNode (FdtClient, GOLDFISH_BATTERY_COMPAT, &Node);
  if (EFI_ERROR (Status)) {
    return EFI_NOT_FOUND;
  }

  Status = FdtClient->GetNodeProperty (FdtClient, Node, "reg", (CONST VOID **)&Reg, &RegSize);
  if (EFI_ERROR (Status) || (RegSize < 2 * sizeof (UINT64))) {
    DEBUG ((DEBUG_ERROR, "GunyahBattery: missing/invalid reg property (%r, len=%u)\n", Status, RegSize));
    return EFI_PROTOCOL_ERROR;
  }

  BatBase = SwapBytes64 (Reg[0]);
  BatSize = SwapBytes64 (Reg[1]);
  if (BatSize == 0) {
    return EFI_PROTOCOL_ERROR;
  }

  // Default to crosvm's AARCH64_BAT_IRQ (SPI 3 -> GIC INTID 35) unless FDT says otherwise.
  GicIntId = GIC_SPI_BASE + 3;
  Status   = FdtClient->GetNodeProperty (FdtClient, Node, "interrupts", (CONST VOID **)&Irqs, &IrqsSize);
  if (!EFI_ERROR (Status) && (IrqsSize >= 3 * sizeof (UINT32))) {
    UINT32  IrqType;
    UINT32  IrqNum;

    IrqType = SwapBytes32 (Irqs[0]);
    IrqNum  = SwapBytes32 (Irqs[1]);
    if (IrqType == GIC_FDT_IRQ_TYPE_SPI) {
      GicIntId = GIC_SPI_BASE + IrqNum;
    }
  }

  Status = AmlParseDefinitionBlock (
             (CONST EFI_ACPI_DESCRIPTION_HEADER *)batteryssdttemplate_aml_code,
             &RootNode
             );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahBattery: AmlParseDefinitionBlock failed: %r\n", Status));
    return Status;
  }

  Status = PatchIntegerNode (RootNode, "\\_SB_.BABS", BatBase);
  if (EFI_ERROR (Status)) {
    goto FreeTree;
  }

  Status = PatchIntegerNode (RootNode, "\\_SB_.BASZ", BatSize);
  if (EFI_ERROR (Status)) {
    goto FreeTree;
  }

  Status = PatchBtr0Crs (RootNode, BatBase, BatSize);
  if (EFI_ERROR (Status)) {
    goto FreeTree;
  }

  Status = PatchGedIrq (RootNode, GicIntId);
  if (EFI_ERROR (Status)) {
    goto FreeTree;
  }

  Status = AmlSerializeDefinitionBlock (RootNode, &Table);
  AmlDeleteTree (RootNode);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahBattery: AmlSerializeDefinitionBlock failed: %r\n", Status));
    return Status;
  }

  Status = gBS->LocateProtocol (&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&AcpiTableProtocol);
  if (EFI_ERROR (Status)) {
    FreePool (Table);
    return Status;
  }

  Status = AcpiTableProtocol->InstallAcpiTable (AcpiTableProtocol, Table, Table->Length, &TableKey);
  FreePool (Table);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "GunyahBattery: InstallAcpiTable failed: %r\n", Status));
    return Status;
  }

  DEBUG ((
    DEBUG_INFO,
    "GunyahBattery: SSDT installed (TableKey=0x%lx) base=0x%lx size=0x%lx gic_irq=%u\n",
    TableKey,
    BatBase,
    BatSize,
    GicIntId
    ));

  return EFI_SUCCESS;

FreeTree:
  AmlDeleteTree (RootNode);
  return Status;
}

EFI_STATUS
EFIAPI
GunyahBatteryAcpiDxeEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;

  Status = InstallBatterySsdt ();
  if (EFI_ERROR (Status) && (Status != EFI_NOT_FOUND)) {
    DEBUG ((DEBUG_ERROR, "GunyahBattery: SSDT install failed: %r\n", Status));
  }

  return EFI_SUCCESS;
}
