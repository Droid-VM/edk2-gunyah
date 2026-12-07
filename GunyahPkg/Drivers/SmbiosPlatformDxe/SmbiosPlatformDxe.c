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
    0xFF,   // BiosSize (in 64KB) = 16 MiB SPI flash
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
        0x83, //  AcpiIsSupported | UsbLegacyIsSupported | SmartBatteryIsSupported
        0x0F, //  BiosBootSpec | FunctionKeyNetworkBoot | TargetContentDistribution | UefiSpec (VM bit=0)
    },
    1,    // SystemBiosMajorRelease
    32,   // SystemBiosMinorRelease
    1,    // EmbeddedControllerFirmwareMajorRelease
    18,   // EmbeddedControllerFirmwareMinorRelease
};

CHAR8 mBiosVendor[128]  = "LENOVO";
CHAR8 mBiosVersion[128] = "N42ET46W (1.32 )";
CHAR8 mBiosDate[12]     = "09/18/2026";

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
    {0x4E2A91C7, 0x3F84, 0x4B6D, { 0x92, 0x1E, 0x7A, 0x54, 0xC8, 0x09, 0x63, 0xB2}},
    SystemWakeupTypePowerSwitch,
    5, // SKUNumber String
    6, // Family String
};

CHAR8 mSysInfoManufName[128]                 = "LENOVO";
CHAR8 mSysInfoProductName[128]               = "21N1CTO1WW";
CHAR8 mSysInfoVersionName[128]               = "ThinkPad T14s Gen 6";
CHAR8 mSysInfoSerial[sizeof(UINT64) * 2 + 1] = "PF4K92M8";
CHAR8 mSysInfoSKU[64]                        = "LENOVO_MT_21N1_BU_Think_FM_ThinkPad T14s Gen 6";
CHAR8 mBoardProductName[128]                 = "21N1CTO1WW";
CHAR8 mBoardVersionName[64]                  = "SDK0T76463 WIN";

CHAR8 *mSysInfoType1Strings[] = {
    mSysInfoManufName,
    mSysInfoProductName,
    mSysInfoVersionName,
    mSysInfoSerial,
    mSysInfoSKU,
    "ThinkPad T14s Gen 6",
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

CHAR8 mChassisAssetTag[128] = "No Asset Information";

CHAR8 *mBoardInfoType2Strings[] = {
    mSysInfoManufName,
    mBoardProductName,
    mBoardVersionName,
    mSysInfoSerial,
    mChassisAssetTag,
    "Mainboard",
    NULL
};

/***********************************************************************
        SMBIOS data definition  TYPE3  Enclosure Information
************************************************************************/
SMBIOS_TABLE_TYPE3 mEnclosureInfoType3 = {
    {EFI_SMBIOS_TYPE_SYSTEM_ENCLOSURE, sizeof(SMBIOS_TABLE_TYPE3), 0},
    1,                         // Manufacturer String
    MiscChassisTypeNotebook,   // Type;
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
    3000,                  // MaxSpeed; (auto-detected from FDT OPP / PMU at runtime)
    3000,                  // CurrentSpeed; (auto-detected at runtime)
    0x41,                  // Status;
    ProcessorUpgradeNone,  // ProcessorUpgrade;
    0xFFFF,                // L1CacheHandle; (populated at runtime from Type 7)
    0xFFFF,                // L2CacheHandle; (populated at runtime from Type 7)
    0xFFFF,                // L3CacheHandle; (populated at runtime from Type 7)
    5,                     // SerialNumber;
    6,                     // AssetTag;
    4,                     // PartNumber;
    1,                     // CoreCount;
    1,                     // EnabledCoreCount;
    0,                     // ThreadCount;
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

// ProcessorVersion is what Windows Task Manager shows as the CPU name.
// Auto-detected from FDT /chosen "droidvm,smbios-processor-version" or MIDR_EL1.
CHAR8 mProcessorVersion[128]    = "Qualcomm Snapdragon Processor";
CHAR8 mProcessorPartNumber[64]  = "Snapdragon";
CHAR8 mProcessorSerial[24]      = "0000000000000000";

CHAR8 *mProcessorInfoType4Strings[] = {
    "FP-BGA", "Qualcomm Technologies Inc", mProcessorVersion,
    mProcessorPartNumber, mProcessorSerial, "None", NULL
};

/***********************************************************************
        SMBIOS data definition  TYPE 7  Cache Information (L1, L2, L3)
************************************************************************/
SMBIOS_TABLE_TYPE7 mCacheL1Type7 = {
    {EFI_SMBIOS_TYPE_CACHE_INFORMATION, sizeof(SMBIOS_TABLE_TYPE7), 0},
    1,                                  // SocketDesignation
    0x0180,                             // Write-Back, Enabled, Internal, L1
    { 384, 0 },                         // MaximumCacheSize = 384 KB
    { 384, 0 },                         // InstalledSize = 384 KB
    { 0, 0, 0, 0, 0, 1, 0 },            // Synchronous SRAM
    { 0, 0, 0, 0, 0, 1, 0 },            // Synchronous SRAM
    0,                                  // CacheSpeed
    0x05,                               // Single-bit ECC
    CacheTypeUnified,                   // SystemCacheType
    CacheAssociativity4Way,             // Associativity
    { 384, 0 },                         // MaximumCacheSize2
    { 384, 0 }                          // InstalledSize2
};
CHAR8 *mCacheL1Strings[] = { "L1 Cache", NULL };

SMBIOS_TABLE_TYPE7 mCacheL2Type7 = {
    {EFI_SMBIOS_TYPE_CACHE_INFORMATION, sizeof(SMBIOS_TABLE_TYPE7), 0},
    1,                                  // SocketDesignation
    0x0181,                             // Write-Back, Enabled, Internal, L2
    { 6144, 0 },                        // MaximumCacheSize = 6 MB
    { 6144, 0 },                        // InstalledSize = 6 MB
    { 0, 0, 0, 0, 0, 1, 0 },            // Synchronous SRAM
    { 0, 0, 0, 0, 0, 1, 0 },            // Synchronous SRAM
    0,                                  // CacheSpeed
    0x05,                               // Single-bit ECC
    CacheTypeUnified,                   // SystemCacheType
    CacheAssociativity8Way,             // Associativity
    { 6144, 0 },                        // MaximumCacheSize2
    { 6144, 0 }                         // InstalledSize2
};
CHAR8 *mCacheL2Strings[] = { "L2 Cache", NULL };

SMBIOS_TABLE_TYPE7 mCacheL3Type7 = {
    {EFI_SMBIOS_TYPE_CACHE_INFORMATION, sizeof(SMBIOS_TABLE_TYPE7), 0},
    1,                                  // SocketDesignation
    0x0182,                             // Write-Back, Enabled, Internal, L3
    { 12288, 0 },                       // MaximumCacheSize = 12 MB
    { 12288, 0 },                       // InstalledSize = 12 MB
    { 0, 0, 0, 0, 0, 1, 0 },            // Synchronous SRAM
    { 0, 0, 0, 0, 0, 1, 0 },            // Synchronous SRAM
    0,                                  // CacheSpeed
    0x05,                               // Single-bit ECC
    CacheTypeUnified,                   // SystemCacheType
    CacheAssociativity16Way,            // Associativity
    { 12288, 0 },                       // MaximumCacheSize2
    { 12288, 0 }                        // InstalledSize2
};
CHAR8 *mCacheL3Strings[] = { "L3 Cache", NULL };

/***********************************************************************
        SMBIOS data definition  TYPE 11  OEM Strings
************************************************************************/

SMBIOS_TABLE_TYPE11 mOemStringsType11 = {
    {EFI_SMBIOS_TYPE_OEM_STRINGS, sizeof(SMBIOS_TABLE_TYPE11), 0},
    1 // StringCount
};
CHAR8 *mOemStringsType11Strings[] = {
    "LENOVO_BIOS_N42ET46W", NULL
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
    MemoryFormFactorRowOfChips, // FormFactor;                     ///< The
                                // enumeration value from MEMORY_FORM_FACTOR.
    0,                          // DeviceSet;
    1,                          // DeviceLocator String
    2,                          // BankLocator String
    MemoryTypeLpddr5, // MemoryType;                     ///< The enumeration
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
    6400,                 // Speed (LPDDR5X-6400)
    3,                    // Manufacturer String
    4,                    // SerialNumber String
    5,                    // AssetTag String
    6,                    // PartNumber String
    2,                    // Attributes; (dual rank)
    0,                    // ExtendedSize; (since Size < 32GB-1)
    6400,                 // ConfiguredMemoryClockSpeed;
    500,                  // MinimumVoltage;
    1050,                 // MaximumVoltage;
    500,                  // ConfiguredVoltage;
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
CHAR8 *mMemDevInfoType17Strings[] = {
    "Controller0-ChannelA", "BANK 0", "Samsung", "00000000", "None", "K3KL9L90CM-MGCT", NULL
};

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
  VOID          *Hob;
  VOID          *Fdt;
  EFI_STATUS    Status;
  INT32         Node;
  INT32         Sub;
  CONST VOID    *Prop;
  INT32         Len;
  UINT64        MaxHz;
  UINT32        MaxMHz;

  Hob = GetFirstGuidHob (&gFdtHobGuid);
  if ((Hob == NULL) || (GET_GUID_HOB_DATA_SIZE (Hob) != sizeof (UINT64))) {
    return 0;
  }

  Fdt = (VOID *)(UINTN)(*(UINT64 *)GET_GUID_HOB_DATA (Hob));
  if ((Fdt == NULL) || (FdtCheckHeader (Fdt) != 0)) {
    return 0;
  }

  MaxHz = 0;

  // 1. Scan /cpus/cpu@* for clock-frequency
  Node = FdtPathOffset (Fdt, "/cpus");
  if (Node >= 0) {
    for (Sub = FdtFirstSubnode (Fdt, Node); Sub >= 0; Sub = FdtNextSubnode (Fdt, Sub)) {
      Prop = FdtGetProp (Fdt, Sub, "clock-frequency", &Len);
      if (Prop != NULL) {
        UINT64 Hz = 0;
        if (Len == 4) {
          Hz = (UINT64)Fdt32ToCpu (*(CONST UINT32 *)Prop);
        } else if (Len == 8) {
          Hz = Fdt64ToCpu (*(CONST UINT64 *)Prop);
        }
        if (Hz > MaxHz) {
          MaxHz = Hz;
        }
      }
    }
  }

  // 2. Scan all operating-points-v2 tables for opp-hz (64-bit big-endian)
  Status = FdtClient->FindCompatibleNode (FdtClient, "operating-points-v2", &Node);
  while (!EFI_ERROR (Status)) {
    for (Sub = FdtFirstSubnode (Fdt, Node); Sub >= 0; Sub = FdtNextSubnode (Fdt, Sub)) {
      Prop = FdtGetProp (Fdt, Sub, "opp-hz", &Len);
      if ((Prop != NULL) && (Len >= 8)) {
        UINT64 Hz = Fdt64ToCpu (*(CONST UINT64 *)Prop);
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
DetectProcessorIdentity (
  IN BOOLEAN  VersionOverridden,
  IN UINT64   Midr,
  IN UINT32   MaxFreqMHz
  )
{
  UINT32  Implementer = (UINT32)((Midr >> 24) & 0xFF);
  UINT32  PartNum     = (UINT32)((Midr >> 4) & 0xFFF);

  AsciiSPrint (mProcessorSerial, sizeof (mProcessorSerial), "%016llX", Midr);

  if (!VersionOverridden) {
    if (Implementer == 0x51) {
      // Qualcomm Oryon custom cores
      if ((PartNum == 0x002) || (MaxFreqMHz >= 4450)) {
        AsciiStrCpyS (mProcessorVersion, sizeof (mProcessorVersion), "Qualcomm Snapdragon 8 Elite Gen 5");
        AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "SM8850");
      } else if (PartNum == 0x001) {
        AsciiStrCpyS (mProcessorVersion, sizeof (mProcessorVersion), "Qualcomm Snapdragon 8 Elite");
        AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "SM8750");
      } else {
        AsciiStrCpyS (mProcessorVersion, sizeof (mProcessorVersion), "Qualcomm Snapdragon Oryon");
        AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "QCOM-ORYON");
      }
    } else if (Implementer == 0x41) {
      // ARM Cortex cores (Kryo-branded on Snapdragon)
      if ((PartNum == 0xD82) || (PartNum == 0xD81) || (PartNum == 0xD80)) {
        AsciiStrCpyS (mProcessorVersion, sizeof (mProcessorVersion), "Qualcomm Snapdragon 8 Gen 3");
        AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "SM8650");
      } else if ((PartNum == 0xD4E) || (PartNum == 0xD4D) || (PartNum == 0xD47) || (PartNum == 0xD46)) {
        AsciiStrCpyS (mProcessorVersion, sizeof (mProcessorVersion), "Qualcomm Snapdragon 8 Gen 2");
        AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "SM8550");
      } else if ((PartNum == 0xD85) || (PartNum == 0xD87)) {
        AsciiStrCpyS (mProcessorVersion, sizeof (mProcessorVersion), "Qualcomm Snapdragon Processor");
        AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "ARMv9.2");
      } else {
        AsciiStrCpyS (mProcessorVersion, sizeof (mProcessorVersion), "Qualcomm Snapdragon Processor");
        AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "ARMv8-A");
      }
    } else {
      AsciiStrCpyS (mProcessorVersion, sizeof (mProcessorVersion), "ARM64 Processor");
      AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "ARMv8-A");
    }
    return;
  }

  // Version was provided by VMM via FDT /chosen: derive matching PartNumber dynamically
  if ((AsciiStrStr (mProcessorVersion, "8850") != NULL) ||
      (AsciiStrStr (mProcessorVersion, "Elite Gen 5") != NULL)) {
    AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "SM8850");
  } else if ((AsciiStrStr (mProcessorVersion, "8845") != NULL) ||
             (AsciiStrStr (mProcessorVersion, "8 Gen 5") != NULL)) {
    AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "SM8845");
  } else if ((AsciiStrStr (mProcessorVersion, "8750") != NULL) ||
             (AsciiStrStr (mProcessorVersion, "8 Elite") != NULL)) {
    AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "SM8750");
  } else if ((AsciiStrStr (mProcessorVersion, "8735") != NULL) ||
             (AsciiStrStr (mProcessorVersion, "8s Gen 4") != NULL)) {
    AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "SM8735");
  } else if ((AsciiStrStr (mProcessorVersion, "8650") != NULL) ||
             (AsciiStrStr (mProcessorVersion, "8 Gen 3") != NULL)) {
    AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "SM8650");
  } else if ((AsciiStrStr (mProcessorVersion, "8635") != NULL) ||
             (AsciiStrStr (mProcessorVersion, "8s Gen 3") != NULL)) {
    AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "SM8635");
  } else if ((AsciiStrStr (mProcessorVersion, "8550") != NULL) ||
             (AsciiStrStr (mProcessorVersion, "8 Gen 2") != NULL)) {
    AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "SM8550");
  } else if (Implementer == 0x51) {
    AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "QCOM-ORYON");
  } else {
    AsciiStrCpyS (mProcessorPartNumber, sizeof (mProcessorPartNumber), "ARMv8-A");
  }
}

STATIC
VOID
LogCpuInfo(
  IN FDT_CLIENT_PROTOCOL *FdtClient,
  IN BOOLEAN             VersionOverridden
  )
{
  EFI_STATUS Status;
  INT32 Node;
  UINT32 Count = 0;
  UINT32 PmuMHz;
  UINT32 FdtMaxMHz;
  UINT32 MaxMHz;
  UINT32 CurMHz;
  UINT64 Midr = 0;
  UINT32 Implementer;

  asm volatile ("mrs %0, midr_el1" : "=r" (Midr));
  Implementer = (UINT32)((Midr >> 24) & 0xFF);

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
    DEBUG((DEBUG_INFO, "%a: Found %u CPU nodes\n", __func__, Count));
    mProcessorInfoType4.CoreCount = Count;
    mProcessorInfoType4.EnabledCoreCount = Count;
    mProcessorInfoType4.ThreadCount = Count;
  }

  FdtMaxMHz = GetMaxCpuFreqMHzFromFdt (FdtClient);
  PmuMHz    = EstimateCpuFrequencyMHz ();
  MaxMHz    = (FdtMaxMHz != 0) ? FdtMaxMHz : ((PmuMHz != 0) ? PmuMHz : 3000);
  CurMHz    = (PmuMHz != 0) ? PmuMHz : MaxMHz;
  if (CurMHz > MaxMHz) {
    MaxMHz = CurMHz;
  }

  DEBUG ((DEBUG_INFO, "%a: CPU freq FDT max=%u MHz, PMU=%u MHz -> Max=%u Cur=%u\n",
          __func__, FdtMaxMHz, PmuMHz, MaxMHz, CurMHz));
  mProcessorInfoType4.MaxSpeed     = (UINT16)MaxMHz;
  mProcessorInfoType4.CurrentSpeed = (UINT16)CurMHz;

  DetectProcessorIdentity (VersionOverridden, Midr, MaxMHz);

  // Dynamically size TYPE7 L1/L2 caches from detected vCPU count & core microarchitecture
  if (Count != 0) {
    UINT32 L1Kb = Count * ((Implementer == 0x51) ? 160 : 128);
    UINT32 L2Kb = (Implementer == 0x51) ? 24576 : (Count * 1024);
    mCacheL1Type7.MaximumCacheSize.Size  = (UINT16)L1Kb;
    mCacheL1Type7.InstalledSize.Size     = (UINT16)L1Kb;
    mCacheL1Type7.MaximumCacheSize2.Size = L1Kb;
    mCacheL1Type7.InstalledSize2.Size    = L1Kb;
    mCacheL2Type7.MaximumCacheSize.Size  = (UINT16)L2Kb;
    mCacheL2Type7.InstalledSize.Size     = (UINT16)L2Kb;
    mCacheL2Type7.MaximumCacheSize2.Size = L2Kb;
    mCacheL2Type7.InstalledSize2.Size    = L2Kb;
  }

  // TYPE7 Cache Information (L1/L2/L3) linked to TYPE4 Processor
  {
    EFI_SMBIOS_HANDLE L1Handle = 0xFFFF;
    EFI_SMBIOS_HANDLE L2Handle = 0xFFFF;
    EFI_SMBIOS_HANDLE L3Handle = 0xFFFF;
    LogSmbiosData ((EFI_SMBIOS_TABLE_HEADER *)&mCacheL1Type7, mCacheL1Strings, &L1Handle);
    LogSmbiosData ((EFI_SMBIOS_TABLE_HEADER *)&mCacheL2Type7, mCacheL2Strings, &L2Handle);
    LogSmbiosData ((EFI_SMBIOS_TABLE_HEADER *)&mCacheL3Type7, mCacheL3Strings, &L3Handle);
    mProcessorInfoType4.L1CacheHandle = (UINT16)L1Handle;
    mProcessorInfoType4.L2CacheHandle = (UINT16)L2Handle;
    mProcessorInfoType4.L3CacheHandle = (UINT16)L3Handle;
  }

  CopyMem (&mProcessorInfoType4.ProcessorId, &Midr, sizeof (mProcessorInfoType4.ProcessorId));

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
BOOLEAN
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
    return FALSE;
  }

  Status = FdtClient->GetNodeProperty (FdtClient, Node, PropertyName, &Prop, &PropSize);
  if (EFI_ERROR (Status) || (PropSize == 0)) {
    return FALSE;
  }

  Len = AsciiStrnLenS ((CONST CHAR8 *)Prop, PropSize);
  if (Len == 0) {
    return FALSE;
  }
  if (Len >= BufferSize) {
    Len = BufferSize - 1;
  }

  CopyMem (Buffer, Prop, Len);
  Buffer[Len] = '\0';
  DEBUG ((DEBUG_INFO, "%a: %a = \"%a\"\n", __func__, PropertyName, Buffer));
  return TRUE;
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
  BOOLEAN VersionOverridden;

  Status = gBS->LocateProtocol (
                  &gFdtClientProtocolGuid,
                  NULL,
                  (VOID **)&FdtClient
                  );
  ASSERT_EFI_ERROR (Status);

  // Keep processor-version override (real SoC name), but preserve authentic OEM
  // product/manufacturer identity (LENOVO / ThinkPad T14s Gen 6) so the VMM cannot
  // overwrite SMBIOS with generic strings.
  VersionOverridden = OverrideFromChosenNode (
      FdtClient, "droidvm,smbios-processor-version",
      mProcessorVersion, sizeof (mProcessorVersion));

  // TYPE0 BIOS Information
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

  LogCpuInfo(FdtClient, VersionOverridden);
  LogMemoryInfo(FdtClient);

  // TYPE32 Boot Information
  LogSmbiosData(
      (EFI_SMBIOS_TABLE_HEADER *)&mBootInfoType32, mBootInfoType32Strings,
      NULL);

  return EFI_SUCCESS;
}
