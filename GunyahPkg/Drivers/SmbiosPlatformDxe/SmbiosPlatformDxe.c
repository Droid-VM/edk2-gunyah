/** @file
 *
 *  Static SMBIOS Table for the Gunyah Platform
 *  Derived from EmulatorPkg package
 *
 *  Copyright (c) 2017-2018, Andrey Warkentin <andrey.warkentin@gmail.com>
 *  Copyright (c) 2013, Linaro.org
 *  Copyright (c) 2012, Apple Inc. All rights reserved.<BR>
 *  Copyright (c) Microsoft Corporation. All rights reserved.
 *  Copyright (c) 2020, ARM Limited. All rights reserved.
 *  Copyright (c) 2021, BigfootACA <bigfoot@classfun.cn>
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 *
 **/

#include <Base.h>
#include <Guid/FdtHob.h>
#include <Guid/SmBios.h>
#include <IndustryStandard/SmBios.h>
#include <Library/ArmLib.h>
#include <Library/ArmGenericTimerCounterLib.h>
#include <Library/BaseLib.h>
#include <Library/PcdLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/FdtLib.h>
#include <Library/HobLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiDriverEntryPoint.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/FdtClient.h>
#include <Protocol/Smbios.h>

/***********************************************************************
        SMBIOS data definition  TYPE0  BIOS Information
************************************************************************/
SMBIOS_TABLE_TYPE0 mBIOSInfoType0 = {
    {EFI_SMBIOS_TYPE_BIOS_INFORMATION, sizeof(SMBIOS_TABLE_TYPE0), 0},
    1,      // Vendor String
    2,      // BiosVersion String
    0,      // BiosSegment
    3,      // BiosReleaseDate String
    0x3F,   // BiosSize (in 64KB) = 4 MiB
    {
        // BiosCharacteristics
        0, //  Reserved                          :2;  ///< Bits 0-1.
        0, //  Unknown                           :1;
        0, //  BiosCharacteristicsNotSupported   :1;
        0, //  IsaIsSupported                    :1;
        0, //  McaIsSupported                    :1;
        0, //  EisaIsSupported                   :1;
        1, //  PciIsSupported                    :1; /// No PCIe support since
           //  we hide ECAM from the OS
        0, //  PcmciaIsSupported                 :1;
        1, //  PlugAndPlayIsSupported            :1;
        0, //  ApmIsSupported                    :1;
        1, //  BiosIsUpgradable                  :1;
        0, //  BiosShadowingAllowed              :1;
        0, //  VlVesaIsSupported                 :1;
        0, //  EscdSupportIsAvailable            :1;
        0, //  BootFromCdIsSupported             :1;
        1, //  SelectableBootIsSupported         :1;
        0, //  RomBiosIsSocketed                 :1;
        0, //  BootFromPcmciaIsSupported         :1;
        0, //  EDDSpecificationIsSupported       :1;
        0, //  JapaneseNecFloppyIsSupported      :1;
        0, //  JapaneseToshibaFloppyIsSupported  :1;
        0, //  Floppy525_360IsSupported          :1;
        0, //  Floppy525_12IsSupported           :1;
        0, //  Floppy35_720IsSupported           :1;
        0, //  Floppy35_288IsSupported           :1;
        0, //  PrintScreenIsSupported            :1;
        0, //  Keyboard8042IsSupported           :1;
        1, //  SerialIsSupported                 :1;
        0, //  PrinterIsSupported                :1;
        0, //  CgaMonoIsSupported                :1;
        0, //  NecPc98                           :1;
        0 //  ReservedForVendor                 :32; ///< Bits 32-63. Bits 32-47
          //  reserved for BIOS vendor
          ///< and bits 48-63 reserved for System Vendor.
    },
    {
        // BIOSCharacteristicsExtensionBytes[]
        0x03, //  AcpiIsSupported                   :1;
              //  UsbLegacyIsSupported              :1;
              //  AgpIsSupported                    :1;
              //  I2OBootIsSupported                :1;
              //  Ls120BootIsSupported              :1;
              //  AtapiZipDriveBootIsSupported      :1;
              //  Boot1394IsSupported               :1;
              //  SmartBatteryIsSupported           :1;
              //  BIOSCharacteristicsExtensionBytes[1]
        0x0C, //  BiosBootSpecIsSupported              :1;
              //  FunctionKeyNetworkBootIsSupported    :1;
              //  TargetContentDistributionEnabled     :1;
              //  UefiSpecificationSupported           :1;
              //  VirtualMachineSupported              :1;
              //  ExtensionByte2Reserved               :3;
    },
    0,    // SystemBiosMajorRelease
    0,    // SystemBiosMinorRelease
    0xFF, // EmbeddedControllerFirmwareMajorRelease
    0xFF, // EmbeddedControllerFirmwareMinorRelease
};

CHAR8 mBiosVendor[128]  = "DroidVM";
CHAR8 mBiosVersion[128] = "edk2-gunyah";
CHAR8 mBiosDate[12]     = __DATE__;

CHAR8 *mBIOSInfoType0Strings[] = {
    mBiosVendor,  // Vendor
    mBiosVersion, // Version
    mBiosDate,    // Release Date
    NULL};

/***********************************************************************
        SMBIOS data definition  TYPE1  System Information
************************************************************************/
SMBIOS_TABLE_TYPE1 mSysInfoType1 = {
    {EFI_SMBIOS_TYPE_SYSTEM_INFORMATION, sizeof(SMBIOS_TABLE_TYPE1), 0},
    1, // Manufacturer String
    2, // ProductName String
    3, // Version String
    4, // SerialNumber String
    {0x078D22D5, 0x8B22, 0x54EE, { 0x0A, 0x29, 0x41, 0x65, 0xD2, 0xFB, 0xEE, 0xC4}},
    SystemWakeupTypePowerSwitch,
    5, // SKUNumber String
    6, // Family String
};

CHAR8 mSysInfoManufName[128]                 = "Qualcomm";
CHAR8 mSysInfoProductName[128]               = "Gunyah Virtual Machine";
CHAR8 mSysInfoVersionName[128]               = "0.1.0";
CHAR8 mSysInfoSerial[sizeof(UINT64) * 2 + 1] = "Serial Not Set";
CHAR8 mSysInfoSKU[sizeof(UINT64) * 2 + 1]    = "SKU Not Set";

CHAR8 *mSysInfoType1Strings[] = {
    mSysInfoManufName,
    mSysInfoProductName,
    mSysInfoVersionName,
    mSysInfoSerial,
    mSysInfoSKU,
    "Gunyah Virtual Machine",
    NULL
};

/***********************************************************************
        SMBIOS data definition  TYPE2  Board Information
************************************************************************/
SMBIOS_TABLE_TYPE2 mBoardInfoType2 = {
    {EFI_SMBIOS_TYPE_BASEBOARD_INFORMATION, sizeof(SMBIOS_TABLE_TYPE2), 0},
    1, // Manufacturer String
    2, // ProductName String
    3, // Version String
    4, // SerialNumber String
    5, // AssetTag String
    {
        // FeatureFlag
        1, //  Motherboard           :1;
        0, //  RequiresDaughterCard  :1;
        0, //  Removable             :1;
        0, //  Replaceable           :1;
        0, //  HotSwappable          :1;
        0, //  Reserved              :3;
    },
    6,                        // LocationInChassis String
    0,                        // ChassisHandle;
    BaseBoardTypeMotherBoard, // BoardType;
    0,                        // NumberOfContainedObjectHandles;
    {0}                       // ContainedObjectHandles[1];
};

CHAR8 mChassisAssetTag[128];

CHAR8 *mBoardInfoType2Strings[] = {
    mSysInfoManufName,
    mSysInfoProductName,
    mSysInfoVersionName,
    mSysInfoSerial,
    mChassisAssetTag,
    "Virtual Machine",
    NULL
};

/***********************************************************************
        SMBIOS data definition  TYPE3  Enclosure Information
************************************************************************/
SMBIOS_TABLE_TYPE3 mEnclosureInfoType3 = {
    {EFI_SMBIOS_TYPE_SYSTEM_ENCLOSURE, sizeof(SMBIOS_TABLE_TYPE3), 0},
    1,                         // Manufacturer String
    MiscChassisTypeDeskTop,    // Type;
    2,                         // Version String
    3,                         // SerialNumber String
    4,                         // AssetTag String
    ChassisStateSafe,          // BootupState;
    ChassisStateSafe,          // PowerSupplyState;
    ChassisStateSafe,          // ThermalState;
    ChassisSecurityStatusNone, // SecurityStatus;
    {0, 0, 0, 0},              // OemDefined[4];
    1,                         // Height;
    1,                         // NumberofPowerCords;
    0,                         // ContainedElementCount;
    0,                         // ContainedElementRecordLength;
    {{0}},                     // ContainedElements[1];
};
CHAR8 *mEnclosureInfoType3Strings[] = {
    mSysInfoManufName, mSysInfoProductName, mSysInfoSerial, mChassisAssetTag,
    NULL
};

/***********************************************************************
        SMBIOS data definition  TYPE4  Processor Information
************************************************************************/
SMBIOS_TABLE_TYPE4 mProcessorInfoType4 = {
    {EFI_SMBIOS_TYPE_PROCESSOR_INFORMATION, sizeof(SMBIOS_TABLE_TYPE4), 0},
    1,                // Socket String
    CentralProcessor, // ProcessorType;          ///< The enumeration value from
                      // PROCESSOR_TYPE_DATA.
    ProcessorFamilyIndicatorFamily2, // ProcessorFamily;        ///< The
                                     // enumeration value from
                                     // PROCESSOR_FAMILY2_DATA.
    2,                               // ProcessorManufacture String;
    {                                // ProcessorId;
     0x00, 0x00, 0x00, 0x00,
    },
    3, // ProcessorVersion String;
    {
        // Voltage;
        0, // ProcessorVoltageCapability5V        :1;
        0, // ProcessorVoltageCapability3_3V      :1;
        0, // ProcessorVoltageCapability2_9V      :1;
        0, // ProcessorVoltageCapabilityReserved  :1; ///< Bit 3, must be zero.
        0, // ProcessorVoltageReserved            :3; ///< Bits 4-6, must be
           // zero.
        1  // ProcessorVoltageIndicateLegacy      :1;
    },
    0,                     // ExternalClock;
    2000,                  // MaxSpeed;
    2000,                  // CurrentSpeed;
    0x41,                  // Status;
    ProcessorUpgradeOther, // ProcessorUpgrade;         ///< The enumeration
                           // value from PROCESSOR_UPGRADE.
    0xFFFF,                // L1CacheHandle;
    0xFFFF,                // L2CacheHandle;
    0xFFFF,                // L3CacheHandle;
    0,                     // SerialNumber;
    0,                     // AssetTag;
    0,                     // PartNumber;
    1,                     // CoreCount;
    1,                     // EnabledCoreCount;
    1,                     // ThreadCount;
    0xEC, // ProcessorCharacteristics; ///< The enumeration value from
          // PROCESSOR_CHARACTERISTIC_FLAGS ProcessorReserved1              :1;
          // ProcessorUnknown                :1;
          // Processor64BitCapble            :1;
          // ProcessorMultiCore              :1;
          // ProcessorHardwareThread         :1;
          // ProcessorExecuteProtection      :1;
          // ProcessorEnhancedVirtualization :1;
          // ProcessorPowerPerformanceCtrl    :1;
          // Processor128bitCapble            :1;
          // ProcessorReserved2               :7;
    ProcessorFamilyARMv8, // ARM Processor Family;
    0,                    // CoreCount2;
    0,                    // EnabledCoreCount2;
    0,                    // ThreadCount2;
};

// ProcessorVersion is what Windows Task Manager shows as the CPU name. Default stays
// "Gunyah vCPU"; the VMM can override it at runtime through the FDT /chosen property
// "droidvm,smbios-processor-version" (crosvm --smbios processor-version=...).
CHAR8 mProcessorVersion[128] = "Gunyah vCPU";

CHAR8 *mProcessorInfoType4Strings[] = {
    "BUILTIN", "Qualcomm", mProcessorVersion, NULL
};

/***********************************************************************
        SMBIOS data definition  TYPE 11  OEM Strings
************************************************************************/

SMBIOS_TABLE_TYPE11 mOemStringsType11 = {
    {EFI_SMBIOS_TYPE_OEM_STRINGS, sizeof(SMBIOS_TABLE_TYPE11), 0},
    1 // StringCount
};
CHAR8 *mOemStringsType11Strings[] = {
    "https://github.com/Droid-VM/edk2-gunyah", NULL
};

/***********************************************************************
        SMBIOS data definition  TYPE16  Physical Memory ArrayInformation
************************************************************************/
SMBIOS_TABLE_TYPE16 mPhyMemArrayInfoType16 = {
    {EFI_SMBIOS_TYPE_PHYSICAL_MEMORY_ARRAY, sizeof(SMBIOS_TABLE_TYPE16), 0},
    MemoryArrayLocationSystemBoard, // Location;                       ///< The
                                    // enumeration value from
                                    // MEMORY_ARRAY_LOCATION.
    MemoryArrayUseSystemMemory,     // Use;                            ///< The
                                    // enumeration value from MEMORY_ARRAY_USE.
    MemoryErrorCorrectionNone,      // MemoryErrorCorrection;          ///< The
                                    // enumeration value from
                                    // MEMORY_ERROR_CORRECTION.
    0x800000,                       // MaximumCapacity;
    0xFFFE,                         // MemoryErrorInformationHandle;
    1,                              // NumberOfMemoryDevices;
    0x00000000ULL,                  // ExtendedMaximumCapacity;
};
CHAR8 *mPhyMemArrayInfoType16Strings[] = {NULL};

/***********************************************************************
        SMBIOS data definition  TYPE17  Memory Device Information
************************************************************************/
SMBIOS_TABLE_TYPE17 mMemDevInfoType17 = {
    {EFI_SMBIOS_TYPE_MEMORY_DEVICE, sizeof(SMBIOS_TABLE_TYPE17), 0},
    0, // MemoryArrayHandle; // Should match SMBIOS_TABLE_TYPE16.Handle,
       // initialized at runtime, refer to PhyMemArrayInfoUpdateSmbiosType16()
    0xFFFE, // MemoryErrorInformationHandle; (not provided)
    64,     // TotalWidth; (unknown)
    64,     // DataWidth; (unknown)
    0x2000, // Size; // When bit 15 is 0: Size in MB
            // When bit 15 is 1: Size in KB, and continues in ExtendedSize
            // initialized at runtime, refer to
            // PhyMemArrayInfoUpdateSmbiosType16()
    MemoryFormFactorOther,      // FormFactor;                     ///< The
                                // enumeration value from MEMORY_FORM_FACTOR.
    0,                          // DeviceSet;
    1,                          // DeviceLocator String
    2,                          // BankLocator String
    MemoryTypeOther,  // MemoryType;                     ///< The enumeration
                      // value from MEMORY_DEVICE_TYPE.
    {
        // TypeDetail;
        0, // Reserved        :1;
        0, // Other           :1;
        0, // Unknown         :1;
        0, // FastPaged       :1;
        0, // StaticColumn    :1;
        0, // PseudoStatic    :1;
        0, // Rambus          :1;
        0, // Synchronous     :1;
        0, // Cmos            :1;
        0, // Edo             :1;
        0, // WindowDram      :1;
        0, // CacheDram       :1;
        0, // Nonvolatile     :1;
        0, // Registered      :1;
        1, // Unbuffered      :1;
        0, // Reserved1       :1;
    },
    1866,                 // Speed; (unknown)
    2,                    // Manufacturer String
    0,                    // SerialNumber String
    0,                    // AssetTag String
    0,                    // PartNumber String
    0,                    // Attributes; (unknown rank)
    0,                    // ExtendedSize; (since Size < 32GB-1)
    0,                    // ConfiguredMemoryClockSpeed; (unknown)
    0,                    // MinimumVoltage; (unknown)
    0,                    // MaximumVoltage; (unknown)
    0,                    // ConfiguredVoltage; (unknown)
    MemoryTechnologyDram, // MemoryTechnology                 ///< The
                          // enumeration value from MEMORY_DEVICE_TECHNOLOGY
    {{
        // MemoryOperatingModeCapability
        0, // Reserved                        :1;
        0, // Other                           :1;
        0, // Unknown                         :1;
        1, // VolatileMemory                  :1;
        0, // ByteAccessiblePersistentMemory  :1;
        0, // BlockAccessiblePersistentMemory :1;
        0  // Reserved                        :10;
    }},
    0,                     // FirwareVersion
    0,                     // ModuleManufacturerID (unknown)
    0,                     // ModuleProductID (unknown)
    0,                     // MemorySubsystemControllerManufacturerID (unknown)
    0,                     // MemorySubsystemControllerProductID (unknown)
    0,                     // NonVolatileSize
    0xFFFFFFFFFFFFFFFFULL, // VolatileSize // initialized at runtime, refer to
                           // PhyMemArrayInfoUpdateSmbiosType16()
    0,                     // CacheSize
    0,                     // LogicalSize (since MemoryType is not
                           // MemoryTypeLogicalNonVolatileDevice)
    0,                     // ExtendedSpeed,
    0                      // ExtendedConfiguredMemorySpeed
};
CHAR8 *mMemDevInfoType17Strings[] = {"Builtin", "BANK 0", NULL};

/***********************************************************************
        SMBIOS data definition  TYPE19  Memory Array Mapped Address Information
************************************************************************/
SMBIOS_TABLE_TYPE19 mMemArrMapInfoType19 = {
    {EFI_SMBIOS_TYPE_MEMORY_ARRAY_MAPPED_ADDRESS, sizeof(SMBIOS_TABLE_TYPE19),
     0},
    0xFFFFFFFF, // StartingAddress;
    0xFFFFFFFF, // EndingAddress;
    0, // MemoryArrayHandle; // Should match SMBIOS_TABLE_TYPE16.Handle,
       // initialized at runtime, refer to PhyMemArrayInfoUpdateSmbiosType16()
    1, // PartitionWidth;
    0, // ExtendedStartingAddress;  // not used
    0, // ExtendedEndingAddress;    // not used
};
CHAR8 *mMemArrMapInfoType19Strings[] = {NULL};

/***********************************************************************
        SMBIOS data definition  TYPE32  Boot Information
************************************************************************/
SMBIOS_TABLE_TYPE32 mBootInfoType32 = {
    {EFI_SMBIOS_TYPE_SYSTEM_BOOT_INFORMATION, sizeof(SMBIOS_TABLE_TYPE32), 0},
    {0, 0, 0, 0, 0, 0},          // Reserved[6];
    BootInformationStatusNoError // BootStatus
};

CHAR8 *mBootInfoType32Strings[] = {NULL};

/**

   Create SMBIOS record.

   Converts a fixed SMBIOS structure and an array of pointers to strings into
   an SMBIOS record where the strings are cat'ed on the end of the fixed record
   and terminated via a double NULL and add to SMBIOS table.

   SMBIOS_TABLE_TYPE32 gSmbiosType12 = {
   { EFI_SMBIOS_TYPE_SYSTEM_CONFIGURATION_OPTIONS, sizeof (SMBIOS_TABLE_TYPE12),
0 }, 1 // StringCount
   };

   CHAR8 *gSmbiosType12Strings[] = {
   "Not Found",
   NULL
   };

   ...

   LogSmbiosData (
   (EFI_SMBIOS_TABLE_HEADER*)&gSmbiosType12,
   gSmbiosType12Strings
   );

   @param  Template    Fixed SMBIOS structure, required.
   @param  StringPack  Array of strings to convert to an SMBIOS string pack.
   NULL is OK.
   @param  DataSmbiosHandle  The new SMBIOS record handle.
   NULL is OK.
**/

STATIC
EFI_STATUS
LogSmbiosData(
  IN EFI_SMBIOS_TABLE_HEADER *Template,
  IN CHAR8 **StringPack,
  OUT EFI_SMBIOS_HANDLE *DataSmbiosHandle
  )
{
  EFI_STATUS               Status;
  EFI_SMBIOS_PROTOCOL *    Smbios;
  EFI_SMBIOS_HANDLE        SmbiosHandle;
  EFI_SMBIOS_TABLE_HEADER *Record;
  UINTN                    Index;
  UINTN                    StringSize;
  UINTN                    Size;
  CHAR8 *                  Str;

  //
  // Locate Smbios protocol.
  //
  Status = gBS->LocateProtocol(&gEfiSmbiosProtocolGuid, NULL, (VOID **)&Smbios);

  if (EFI_ERROR(Status)) {
    return Status;
  }

  // Calculate the size of the fixed record and optional string pack

  Size = Template->Length;
  if (StringPack == NULL) {
    // At least a double null is required
    Size += 2;
  }
  else {
    for (Index = 0; StringPack[Index] != NULL; Index++) {
      StringSize = AsciiStrSize(StringPack[Index]);
      Size += StringSize;
    }
    if (StringPack[0] == NULL) {
      // At least a double null is required
      Size += 1;
    }

    // Don't forget the terminating double null
    Size += 1;
  }

  // Copy over Template
  Record = (EFI_SMBIOS_TABLE_HEADER *)AllocateZeroPool(Size);
  if (Record == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }
  CopyMem(Record, Template, Template->Length);

  // Append string pack
  Str = ((CHAR8 *)Record) + Record->Length;

  if (StringPack != NULL) {
    for (Index = 0; StringPack[Index] != NULL; Index++) {
      StringSize = AsciiStrSize(StringPack[Index]);
      CopyMem(Str, StringPack[Index], StringSize);
      Str += StringSize;
    }
  }

  *Str         = 0;
  SmbiosHandle = SMBIOS_HANDLE_PI_RESERVED;
  Status       = Smbios->Add(Smbios, gImageHandle, &SmbiosHandle, Record);

  if ((Status == EFI_SUCCESS) && (DataSmbiosHandle != NULL)) {
    *DataSmbiosHandle = SmbiosHandle;
  }

  ASSERT_EFI_ERROR(Status);
  FreePool(Record);
  return Status;
}

/**
  Estimate the CPU frequency in MHz using the PMU cycle counter (PMCCNTR_EL0)
  and the ARM generic system counter (CNTPCT_EL0).

  The function enables the PMU cycle counter, waits for approximately 10 ms
  as measured by the system counter, then computes:
    CPU MHz = DeltaCycles * CntFreq / (DeltaTicks * 1,000,000)

  @return  Estimated CPU frequency in MHz, or 0 if measurement failed.
**/
STATIC
UINT32
EstimateCpuFrequencyMHz (
  VOID
  )
{
  UINT64  StartTicks, EndTicks, WaitTicks;
  UINT64  StartCycles, EndCycles;
  UINT64  DeltaTicks, DeltaCycles;
  UINT64  PmcrVal, FreqMHz, Dfr0, CntFreq;

  CntFreq = ArmGenericTimerGetTimerFreq ();
  if (CntFreq == 0) {
    return 0;
  }

  // Check PMUVer in ID_AA64DFR0_EL1 bits[11:8]; 0 means PMU is not implemented
  // (e.g. disabled by the hypervisor via crosvm --no-pmu).
  asm volatile ("mrs %0, id_aa64dfr0_el1" : "=r" (Dfr0));
  if (((Dfr0 >> 8) & 0xFULL) == 0) {
    DEBUG ((DEBUG_INFO, "%a: PMU not available, skipping CPU frequency estimation\n", __func__));
    return 0;
  }

  // Enable PMU cycle counter:
  //   PMCR_EL0 bit 0 (E) = enable all counters
  //   PMCR_EL0 bit 2 (C) = reset cycle counter
  asm volatile ("mrs %0, pmcr_el0" : "=r" (PmcrVal));
  PmcrVal |= (1ULL << 0) | (1ULL << 2);
  asm volatile ("msr pmcr_el0, %0" : : "r" (PmcrVal));
  // PMCNTENSET_EL0 bit 31 = enable cycle counter
  asm volatile ("msr pmcntenset_el0, %0" : : "r" (1ULL << 31));
  asm volatile ("isb");

  // Wait ~10 ms by spinning on the system counter
  WaitTicks = DivU64x32 (CntFreq, 100);

  asm volatile ("mrs %0, pmccntr_el0" : "=r" (StartCycles));
  StartTicks = ArmGenericTimerGetSystemCount ();

  do {
    EndTicks = ArmGenericTimerGetSystemCount ();
  } while ((EndTicks - StartTicks) < WaitTicks);

  asm volatile ("mrs %0, pmccntr_el0" : "=r" (EndCycles));

  DeltaTicks  = EndTicks  - StartTicks;
  DeltaCycles = EndCycles - StartCycles;

  if (DeltaTicks == 0 || DeltaCycles == 0) {
    return 0;
  }

  // CPU MHz = DeltaCycles * CntFreq / (DeltaTicks * 1,000,000)
  FreqMHz = DivU64x64Remainder (
              MultU64x64 (DeltaCycles, CntFreq),
              MultU64x64 (DeltaTicks, 1000000ULL),
              NULL
              );

  // Sanity-check: reject implausible values (< 100 MHz or > 10 GHz)
  if (FreqMHz < 100 || FreqMHz > 10000) {
    return 0;
  }

  return (UINT32)FreqMHz;
}

STATIC
UINT32
GetMaxCpuFreqMHzFromFdt (
  IN FDT_CLIENT_PROTOCOL  *FdtClient
  )
{
  VOID        *Hob;
  VOID        *Fdt;
  EFI_STATUS  Status;
  INT32       Node;
  INT32       Sub;
  CONST VOID  *Prop;
  INT32       Len;
  UINT64      MaxHz;
  UINT32      MaxMHz;

  Hob = GetFirstGuidHob (&gFdtHobGuid);
  if ((Hob == NULL) || (GET_GUID_HOB_DATA_SIZE (Hob) != sizeof (UINT64))) {
    return 0;
  }

  Fdt = (VOID *)(UINTN)(*(UINT64 *)GET_GUID_HOB_DATA (Hob));
  if ((Fdt == NULL) || (FdtCheckHeader (Fdt) != 0)) {
    return 0;
  }

  MaxHz = 0;

  Node = FdtPathOffset (Fdt, "/cpus");
  if (Node >= 0) {
    for (Sub = FdtFirstSubnode (Fdt, Node); Sub >= 0; Sub = FdtNextSubnode (Fdt, Sub)) {
      Prop = FdtGetProp (Fdt, Sub, "clock-frequency", &Len);
      if (Prop != NULL) {
        UINT64  Hz = 0;
        if (Len == 4) {
          Hz = (UINT64)Fdt32ToCpu (ReadUnaligned32 (Prop));
        } else if (Len == 8) {
          Hz = Fdt64ToCpu (ReadUnaligned64 (Prop));
        }

        if (Hz > MaxHz) {
          MaxHz = Hz;
        }
      }
    }
  }

  Status = FdtClient->FindCompatibleNode (FdtClient, "operating-points-v2", &Node);
  while (!EFI_ERROR (Status)) {
    for (Sub = FdtFirstSubnode (Fdt, Node); Sub >= 0; Sub = FdtNextSubnode (Fdt, Sub)) {
      Prop = FdtGetProp (Fdt, Sub, "opp-hz", &Len);
      if ((Prop != NULL) && (Len >= 8)) {
        UINT64  Hz = Fdt64ToCpu (ReadUnaligned64 (Prop));
        if (Hz > MaxHz) {
          MaxHz = Hz;
        }
      }
    }

    Status = FdtClient->FindNextCompatibleNode (FdtClient, "operating-points-v2", Node, &Node);
  }

  if (MaxHz == 0) {
    return 0;
  }

  MaxMHz = (UINT32)DivU64x32 (MaxHz, 1000000);
  if ((MaxMHz < 100) || (MaxMHz > 10000)) {
    return 0;
  }

  return MaxMHz;
}

STATIC
VOID
LogCpuInfo(
  IN FDT_CLIENT_PROTOCOL *FdtClient
  )
{
  EFI_STATUS  Status;
  INT32       Node;
  UINT32      Count = 0;
  UINT32      PmuMHz;
  UINT32      FdtMaxMHz;
  UINT32      MaxMHz;
  UINT32      CurMHz;
  UINT64      Midr;

  Status = FdtClient->FindCompatibleNode (
    FdtClient, "arm,armv8", &Node
  );
  while (!EFI_ERROR (Status)) {
    Count ++;
    Status = FdtClient->FindNextCompatibleNode (
      FdtClient, "arm,armv8", Node, &Node
    );
  }

  if (Count != 0) {
    UINT8  Count8 = (Count > 255) ? 0xFF : (UINT8)Count;
    DEBUG ((DEBUG_INFO, "%a: Found %u CPU nodes\n", __func__, Count));
    mProcessorInfoType4.CoreCount         = Count8;
    mProcessorInfoType4.EnabledCoreCount  = Count8;
    mProcessorInfoType4.ThreadCount       = Count8;
    mProcessorInfoType4.CoreCount2        = (UINT16)Count;
    mProcessorInfoType4.EnabledCoreCount2 = (UINT16)Count;
    mProcessorInfoType4.ThreadCount2      = (UINT16)Count;
  }

  Midr = (UINT64)ArmReadMidr ();
  CopyMem (
    &mProcessorInfoType4.ProcessorId,
    &Midr,
    sizeof (mProcessorInfoType4.ProcessorId)
    );

  PmuMHz    = EstimateCpuFrequencyMHz ();
  FdtMaxMHz = GetMaxCpuFreqMHzFromFdt (FdtClient);
  MaxMHz    = (FdtMaxMHz > PmuMHz) ? FdtMaxMHz : PmuMHz;
  CurMHz    = (PmuMHz != 0) ? PmuMHz : FdtMaxMHz;

  if (MaxMHz != 0) {
    DEBUG ((
      DEBUG_INFO,
      "%a: CPU frequency: current=%u MHz (PMU), max=%u MHz (FDT=%u MHz)\n",
      __func__,
      CurMHz,
      MaxMHz,
      FdtMaxMHz
      ));
    mProcessorInfoType4.CurrentSpeed = (UINT16)CurMHz;
    mProcessorInfoType4.MaxSpeed     = (UINT16)MaxMHz;
  }

  // TYPE4 Processor Information
  LogSmbiosData(
      (EFI_SMBIOS_TABLE_HEADER *)&mProcessorInfoType4,
      mProcessorInfoType4Strings, NULL);
}

STATIC
VOID
LogMemoryInfo(
  IN FDT_CLIENT_PROTOCOL *FdtClient
  )
{
  EFI_STATUS Status;
  INT32 Node;
  CONST UINT32 *Reg;
  UINT32 RegSize;
  UINTN AddressCells, SizeCells;
  UINT64 CurBase, CurSize;
  UINT64 TotalSize = 0;
  UINT64 TotalSizeInMB;

  Status = FdtClient->FindMemoryNodeReg (
    FdtClient, &Node, (CONST VOID **)&Reg,
    &AddressCells, &SizeCells, &RegSize
  );
  while (!EFI_ERROR (Status)) {
    ASSERT (AddressCells <= 2);
    ASSERT (SizeCells <= 2);
    
    while (RegSize > 0) {
      CurBase = SwapBytes32 (*Reg++);
      if (AddressCells > 1)
        CurBase = (CurBase << 32) | SwapBytes32 (*Reg++);
      CurSize = SwapBytes32 (*Reg++);
      if (SizeCells > 1)
        CurSize = (CurSize << 32) | SwapBytes32 (*Reg++);
      RegSize -= (AddressCells + SizeCells) * sizeof (UINT32);
      TotalSize += CurSize;

      DEBUG ((DEBUG_INFO,
        "%a: Found memory region: 0x%llx - 0x%llx (length: 0x%llx)\n",
        __func__, CurBase, CurBase + CurSize - 1, CurSize
      ));

      // TYPE19 Memory Array Map Information
      mMemArrMapInfoType19.StartingAddress = RShiftU64(CurBase, 10);
      mMemArrMapInfoType19.EndingAddress = RShiftU64(CurBase + CurSize - 1, 10);
      LogSmbiosData(
          (EFI_SMBIOS_TABLE_HEADER *)&mMemArrMapInfoType19,
          mMemArrMapInfoType19Strings, NULL);
    }

    Status = FdtClient->FindNextMemoryNodeReg (
      FdtClient, Node, &Node, (CONST VOID **)&Reg,
      &AddressCells, &SizeCells, &RegSize
    );
  }

  // TYPE17 Memory Device Information - update size from FDT then log
  if (TotalSize > 0) {
    TotalSizeInMB = RShiftU64(TotalSize, 20);
    if (TotalSizeInMB >= 0x7FFF) {
      // Size >= 32767 MB: use ExtendedSize field per SMBIOS spec
      mMemDevInfoType17.Size = 0x7FFF;
      mMemDevInfoType17.ExtendedSize = (UINT32)TotalSizeInMB;
    } else {
      mMemDevInfoType17.Size = (UINT16)TotalSizeInMB;
    }
    mMemDevInfoType17.VolatileSize = TotalSize;
  }
  LogSmbiosData(
      (EFI_SMBIOS_TABLE_HEADER *)&mMemDevInfoType17, mMemDevInfoType17Strings,
      NULL);
}

/**
  Override one of the static SMBIOS string buffers with a string property from the
  FDT /chosen node, when the VMM provided one. The property is expected to be a
  NUL-terminated devicetree string; the buffer keeps its built-in default otherwise.
**/
STATIC
VOID
OverrideFromChosenNode (
  IN FDT_CLIENT_PROTOCOL *FdtClient,
  IN CONST CHAR8         *PropertyName,
  OUT CHAR8              *Buffer,
  IN UINTN               BufferSize
  )
{
  EFI_STATUS  Status;
  INT32       Node;
  CONST VOID  *Prop;
  UINT32      PropSize;
  UINTN       Len;

  Status = FdtClient->GetOrInsertChosenNode (FdtClient, &Node);
  if (EFI_ERROR (Status)) {
    return;
  }

  Status = FdtClient->GetNodeProperty (FdtClient, Node, PropertyName, &Prop, &PropSize);
  if (EFI_ERROR (Status) || (PropSize == 0)) {
    return;
  }

  Len = AsciiStrnLenS ((CONST CHAR8 *)Prop, PropSize);
  if (Len == 0) {
    return;
  }
  if (Len >= BufferSize) {
    Len = BufferSize - 1;
  }

  CopyMem (Buffer, Prop, Len);
  Buffer[Len] = '\0';
  DEBUG ((DEBUG_INFO, "%a: %a = \"%a\"\n", __func__, PropertyName, Buffer));
}

EFI_STATUS
EFIAPI
SmbiosPlatformDriverEntryPoint(
  IN EFI_HANDLE ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  )
{
  EFI_STATUS Status;
  EFI_SMBIOS_HANDLE SmbiosHandle;
  FDT_CLIENT_PROTOCOL *FdtClient;

  Status = gBS->LocateProtocol (
                  &gFdtClientProtocolGuid,
                  NULL,
                  (VOID **)&FdtClient
                  );
  ASSERT_EFI_ERROR (Status);

  // Runtime SMBIOS identity overrides passed by the VMM via FDT /chosen (see crosvm --smbios).
  OverrideFromChosenNode (
      FdtClient, "droidvm,smbios-processor-version",
      mProcessorVersion, sizeof (mProcessorVersion));
  OverrideFromChosenNode (
      FdtClient, "droidvm,smbios-product-name",
      mSysInfoProductName, sizeof (mSysInfoProductName));
  OverrideFromChosenNode (
      FdtClient, "droidvm,smbios-manufacturer",
      mSysInfoManufName, sizeof (mSysInfoManufName));

  // TYPE0 BIOS Information
  AsciiSPrint(
      mBiosVersion, sizeof(mBiosVersion), "edk2-gunyah %s",
      (CHAR16 *)FixedPcdGetPtr(PcdFirmwareVersionString));
  LogSmbiosData(
      (EFI_SMBIOS_TABLE_HEADER *)&mBIOSInfoType0, mBIOSInfoType0Strings, NULL);

  // TYPE1 System Information
  LogSmbiosData(
      (EFI_SMBIOS_TABLE_HEADER *)&mSysInfoType1, mSysInfoType1Strings, NULL);

  // TYPE3 Enclosure Information
  LogSmbiosData(
      (EFI_SMBIOS_TABLE_HEADER *)&mEnclosureInfoType3,
      mEnclosureInfoType3Strings, &SmbiosHandle);
  mBoardInfoType2.ChassisHandle = (UINT16)SmbiosHandle;

  // TYPE2 Board Information
  LogSmbiosData(
      (EFI_SMBIOS_TABLE_HEADER *)&mBoardInfoType2, mBoardInfoType2Strings,
      NULL);

  // TYPE11 OEM Strings
  LogSmbiosData(
      (EFI_SMBIOS_TABLE_HEADER *)&mOemStringsType11, mOemStringsType11Strings,
      NULL);

  // TYPE16 Physical Memory Array Information
  LogSmbiosData(
      (EFI_SMBIOS_TABLE_HEADER *)&mPhyMemArrayInfoType16,
      mPhyMemArrayInfoType16Strings, &SmbiosHandle);
  mMemArrMapInfoType19.MemoryArrayHandle = SmbiosHandle;
  mMemDevInfoType17.MemoryArrayHandle    = SmbiosHandle;

  LogCpuInfo(FdtClient);
  LogMemoryInfo(FdtClient);

  // TYPE32 Boot Information
  LogSmbiosData(
      (EFI_SMBIOS_TABLE_HEADER *)&mBootInfoType32, mBootInfoType32Strings,
      NULL);

  return EFI_SUCCESS;
}
