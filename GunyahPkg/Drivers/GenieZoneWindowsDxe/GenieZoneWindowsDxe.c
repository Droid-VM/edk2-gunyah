// SPDX-License-Identifier: BSD-2-Clause-Patent
// MediaTek GenieZone answers PSCI CPU_ON with INVALID_PARAMETERS unless context_id is zero. Linux
// passes zero. Windows passes the physical address of the CPU's start block, so with more than one
// vCPU it stops early in boot: INTERNAL_POWER_ERROR (0xBEEF, 0x8003, 0xC4000003, -2).
//
// Windows also fills in the mailbox of the Arm parking protocol when the MADT names one, with the
// same start block and the same entry state, but with a GICv3 it has no way to start a CPU other
// than CPU_ON. On such a hypervisor, once a Windows boot application is loaded, this driver gives
// each secondary CPU a mailbox in the MADT, and at ExitBootServices it starts the CPUs (context_id
// zero) in a loop that watches their mailboxes and has Windows ignore what CPU_ON returns.
//
// Nothing changes for another OS: Linux starts its CPUs with PSCI, which fails on a running CPU.
#include <Uefi.h>
#include <IndustryStandard/Acpi65.h>
#include <Library/ArmHvcLib.h>
#include <Library/ArmLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PeCoffGetEntryPointLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AcpiSystemDescriptionTable.h>
#include <Protocol/LoadedImage.h>

#include "KernelFixups.h"

#define PSCI_FEATURES            0x8400000A
#define PSCI_CPU_ON              0xC4000003
#define PSCI_INVALID_PARAMETERS  (-2)

#define MPIDR_AFFINITY_MASK  0xFF00FFFFFFULL

#define MAILBOX_CODE_OFFSET  0x800
#define MAX_PARKED_CPUS      64

typedef struct {
  UINT64                  Mpidr;
  EFI_PHYSICAL_ADDRESS    Mailbox;
} PARKED_CPU;

extern CONST UINT8   gParkedCpuCode[];
extern CONST UINT32  gParkedCpuCodeSize;

STATIC PARKED_CPU  mCpus[MAX_PARKED_CPUS];
STATIC UINTN       mCpuCount;
STATIC EFI_HANDLE  mWindowsImage;
STATIC VOID        *mMemoryMap;
STATIC EFI_EVENT   mLoadedImageEvent;
STATIC VOID        *mLoadedImageRegistration;

STATIC
INTN
PsciCall (
  IN UINTN  Function,
  IN UINTN  Arg1,
  IN UINTN  Arg2,
  IN UINTN  Arg3
  )
{
  ARM_HVC_ARGS  Args;

  ZeroMem (&Args, sizeof (Args));
  Args.Arg0 = Function;
  Args.Arg1 = Arg1;
  Args.Arg2 = Arg2;
  Args.Arg3 = Arg3;
  ArmCallHvc (&Args);
  return (INTN)Args.Arg0;
}

/**
  Tell whether CPU_ON refuses a context_id.

  The question is a CPU_ON of the CPU that asks it, which a working PSCI answers with ALREADY_ON. It
  must never be asked with a context_id of zero: GenieZone then restarts the calling CPU.
**/
STATIC
BOOLEAN
CpuOnRefusesContext (
  VOID
  )
{
  // Mandatory in PSCI 1.0 and zero for CPU_ON. GenieZone returns the function ID it was called with.
  if ((INT32)PsciCall (PSCI_FEATURES, PSCI_CPU_ON, 0, 0) == 0) {
    return FALSE;
  }

  return (INT32)PsciCall (
                  PSCI_CPU_ON,
                  ArmReadMpidr () & MPIDR_AFFINITY_MASK,
                  (UINTN)gParkedCpuCode,
                  1
                  ) == PSCI_INVALID_PARAMETERS;
}

STATIC
EFI_ACPI_DESCRIPTION_HEADER *
FindTable (
  IN UINT32  Signature
  )
{
  EFI_ACPI_SDT_PROTOCOL   *Sdt;
  EFI_ACPI_SDT_HEADER     *Table;
  EFI_ACPI_TABLE_VERSION  Version;
  UINTN                   Key;
  UINTN                   Index;

  if (EFI_ERROR (gBS->LocateProtocol (&gEfiAcpiSdtProtocolGuid, NULL, (VOID **)&Sdt))) {
    return NULL;
  }

  for (Index = 0; !EFI_ERROR (Sdt->GetAcpiTable (Index, &Table, &Version, &Key)); Index++) {
    if (Table->Signature == Signature) {
      return (EFI_ACPI_DESCRIPTION_HEADER *)Table;
    }
  }

  return NULL;
}

STATIC
VOID
UpdateChecksum (
  IN OUT EFI_ACPI_DESCRIPTION_HEADER  *Table
  )
{
  Table->Checksum = 0;
  Table->Checksum = CalculateCheckSum8 ((UINT8 *)Table, Table->Length);
}

/**
  Give every enabled secondary CPU of the MADT a mailbox page.

  All pages are set up before the MADT changes, so a failure leaves the tables as they were.
**/
STATIC
EFI_STATUS
AddMailboxes (
  IN OUT EFI_ACPI_DESCRIPTION_HEADER  *Madt
  )
{
  EFI_ACPI_6_5_GIC_STRUCTURE  *Gicc;
  EFI_PHYSICAL_ADDRESS        Pages;
  UINT64                      BootMpidr;
  UINT8                       *Entry;
  UINT8                       *End;
  UINT8                       *Mailbox;
  UINTN                       Count;
  UINTN                       Pass;
  EFI_STATUS                  Status;

  BootMpidr = ArmReadMpidr () & MPIDR_AFFINITY_MASK;
  End       = (UINT8 *)Madt + Madt->Length;
  Pages     = 0;
  Count     = 0;

  for (Pass = 0; Pass < 2; Pass++) {
    Count = 0;
    Entry = (UINT8 *)Madt + sizeof (EFI_ACPI_6_5_MULTIPLE_APIC_DESCRIPTION_TABLE_HEADER);
    for ( ; (Entry + 2 <= End) && (Entry[1] >= 2) && (Entry + Entry[1] <= End); Entry += Entry[1]) {
      Gicc = (EFI_ACPI_6_5_GIC_STRUCTURE *)Entry;
      if ((Entry[0] != EFI_ACPI_6_5_GIC) || (Entry[1] < sizeof (*Gicc)) ||
          ((Gicc->Flags & EFI_ACPI_6_5_GIC_ENABLED) == 0) || (Gicc->MPIDR == BootMpidr))
      {
        continue;
      }

      if (Pass == 1) {
        Mailbox = (UINT8 *)(UINTN)(Pages + EFI_PAGES_TO_SIZE (Count));
        ZeroMem (Mailbox, EFI_PAGE_SIZE);
        *(UINT32 *)Mailbox = MAX_UINT32;
        CopyMem (Mailbox + MAILBOX_CODE_OFFSET, gParkedCpuCode, gParkedCpuCodeSize);
        // The CPU reads its page with the MMU and the caches off.
        WriteBackInvalidateDataCacheRange (Mailbox, EFI_PAGE_SIZE);

        mCpus[Count].Mpidr           = Gicc->MPIDR;
        mCpus[Count].Mailbox         = (UINTN)Mailbox;
        Gicc->ParkingProtocolVersion = 1;
        Gicc->ParkedAddress          = (UINTN)Mailbox;
      }

      Count++;
    }

    if ((Count == 0) || (Count > MAX_PARKED_CPUS)) {
      return EFI_UNSUPPORTED;
    }

    if (Pass == 0) {
      Status = gBS->AllocatePages (AllocateAnyPages, EfiReservedMemoryType, Count, &Pages);
      if (EFI_ERROR (Status)) {
        return Status;
      }
    }
  }

  UpdateChecksum (Madt);
  mCpuCount = Count;
  return EFI_SUCCESS;
}

/// Whether the image is one of the programs Windows' boot media and disks start with.
STATIC
BOOLEAN
IsWindowsBootApplication (
  IN CONST EFI_LOADED_IMAGE_PROTOCOL  *Image
  )
{
  STATIC CONST CHAR8  *CONST  Names[] = { "bootmgfw.pdb", "bootmgr.pdb", "cdboot.pdb" };
  CONST CHAR8                 *Pdb;
  CONST CHAR8                 *Name;
  UINTN                       Index;

  if (Image->ImageBase == NULL) {
    return FALSE;
  }

  Pdb = PeCoffLoaderGetPdbPointer (Image->ImageBase);
  if (Pdb == NULL) {
    return FALSE;
  }

  for (Name = Pdb; *Pdb != '\0'; Pdb++) {
    if ((*Pdb == '\\') || (*Pdb == '/')) {
      Name = Pdb + 1;
    }
  }

  for (Index = 0; Index < ARRAY_SIZE (Names); Index++) {
    if (AsciiStriCmp (Name, Names[Index]) == 0) {
      return TRUE;
    }
  }

  return FALSE;
}

STATIC
VOID
EFIAPI
OnLoadedImage (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_ACPI_DESCRIPTION_HEADER  *Madt;
  EFI_LOADED_IMAGE_PROTOCOL    *Image;
  EFI_HANDLE                   Handle;
  EFI_STATUS                   Status;
  UINTN                        Size;

  for ( ; ;) {
    Size   = sizeof (Handle);
    Status = gBS->LocateHandle (ByRegisterNotify, NULL, mLoadedImageRegistration, &Size, &Handle);
    if (EFI_ERROR (Status)) {
      return;
    }

    if (EFI_ERROR (gBS->HandleProtocol (Handle, &gEfiLoadedImageProtocolGuid, (VOID **)&Image)) ||
        !IsWindowsBootApplication (Image))
    {
      continue;
    }

    if (mMemoryMap == NULL) {
      mMemoryMap = AllocatePool (MEMORY_MAP_BUFFER_SIZE);
      Madt       = FindTable (EFI_ACPI_6_5_MULTIPLE_APIC_DESCRIPTION_TABLE_SIGNATURE);
      if (Madt != NULL) {
        Status = AddMailboxes (Madt);
        DEBUG ((DEBUG_INFO, "%a: %u CPUs to park: %r\n", __func__, (UINT32)mCpuCount, Status));
      }
    }

    mWindowsImage = Handle;
  }
}

STATIC
VOID
EFIAPI
OnExitBootServices (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  VOID   *Image;
  UINTN  Index;

  // Another OS may be starting after Windows' boot manager returned.
  if ((mWindowsImage == NULL) ||
      EFI_ERROR (gBS->HandleProtocol (mWindowsImage, &gEfiLoadedImageProtocolGuid, &Image)))
  {
    return;
  }

  for (Index = 0; Index < mCpuCount; Index++) {
    PsciCall (PSCI_CPU_ON, mCpus[Index].Mpidr, mCpus[Index].Mailbox + MAILBOX_CODE_OFFSET, 0);
  }

  if (mMemoryMap != NULL) {
    FixUpWindowsKernel (mMemoryMap, MEMORY_MAP_BUFFER_SIZE, mCpuCount != 0);
  }

  mCpuCount = 0;
}

EFI_STATUS
EFIAPI
GenieZoneWindowsDxeEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_EVENT   ExitBootServicesEvent;
  EFI_STATUS  Status;

  if (!CpuOnRefusesContext ()) {
    return EFI_UNSUPPORTED;
  }

  DEBUG ((DEBUG_INFO, "%a: CPU_ON refuses a context_id\n", __func__));
  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  OnExitBootServices,
                  NULL,
                  &gEfiEventExitBootServicesGuid,
                  &ExitBootServicesEvent
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  mLoadedImageEvent = EfiCreateProtocolNotifyEvent (
                        &gEfiLoadedImageProtocolGuid,
                        TPL_CALLBACK,
                        OnLoadedImage,
                        NULL,
                        &mLoadedImageRegistration
                        );
  if (mLoadedImageEvent == NULL) {
    gBS->CloseEvent (ExitBootServicesEvent);
    return EFI_OUT_OF_RESOURCES;
  }

  return EFI_SUCCESS;
}
