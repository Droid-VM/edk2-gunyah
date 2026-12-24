/** @file
  ACPI SSDT template exposing crosvm's Goldfish Battery to ACPI-only guests
  (Windows-on-ARM) via standard in-box drivers:
    - AC0  (ACPI0003): AC Adapter
    - BAT0 (PNP0C0A):  Control Method Battery (CmBatt.sys)
    - BTR0 (PNP0C02):  Motherboard Resource reserving the MMIO page
    - GEDB (ACPI0013): Generic Event Device delivering live battery/AC alerts

  BABS, BASZ, BTR0._CRS, and GEDB._CRS are patched at runtime from the FDT
  `google,goldfish-battery` node by GunyahBatteryAcpiDxe.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

DefinitionBlock ("BatterySsdtTemplate.aml", "SSDT", 2, "DRVM  ", "BATTERY ", 1)
{
  Scope (\_SB)
  {
    // Patched at runtime by GunyahBatteryAcpiDxe from FDT reg = <base size>.
    Name (BABS, 0x02078000)
    Name (BASZ, 0x00001000)

    OperationRegion (GBAT, SystemMemory, BABS, BASZ)
    Field (GBAT, DWordAcc, NoLock, Preserve)
    {
      ISTS, 32,   // 0x00: BATTERY_INT_STATUS (read clears)
      IENA, 32,   // 0x04: BATTERY_INT_ENABLE (write 0x03 starts host monitor)
      ACON, 32,   // 0x08: BATTERY_AC_ONLINE (0 = offline, 1 = online)
      BSTS, 32,   // 0x0C: BATTERY_STATUS (0 = unk, 1 = chg, 2 = dischg, 3 = not_chg/full)
      HLTH, 32,   // 0x10: BATTERY_HEALTH
      PRES, 32,   // 0x14: BATTERY_PRESENT (0/1)
      CAPA, 32,   // 0x18: BATTERY_CAPACITY (0..100 %)
      VOLT, 32,   // 0x1C: BATTERY_VOLTAGE (uV)
      TEMP, 32,   // 0x20: BATTERY_TEMP
      CHGC, 32,   // 0x24: BATTERY_CHARGE_COUNTER (uAh)
      VMAX, 32,   // 0x28: BATTERY_VOLTAGE_MAX
      CMAX, 32,   // 0x2C: BATTERY_CURRENT_MAX
      CURR, 32,   // 0x30: BATTERY_CURRENT_NOW (uA magnitude)
      CAVG, 32,   // 0x34: BATTERY_CURRENT_AVG
      CHGF, 32,   // 0x38: BATTERY_CHARGE_FULL_UAH (uAh)
      Offset (0x44),
      DCAP, 32,   // Design charge (uAh)
      DVOL, 32,   // Design voltage (uV)
    }

    // Reserve the Goldfish Battery MMIO page in Windows PnP resource management.
    Device (BTR0)
    {
      Name (_HID, EisaId ("PNP0C02"))
      Name (_UID, 0x42415430)
      Name (_STA, 0x0F)
      Name (_CRS, ResourceTemplate ()
      {
        QWordMemory (
          ResourceConsumer,
          PosDecode,
          MinFixed,
          MaxFixed,
          NonCacheable,
          ReadWrite,
          0x0000000000000000,
          0x0000000002078000,
          0x0000000002078FFF,
          0x0000000000000000,
          0x0000000000001000
        )
      })
    }

    // Standard ACPI AC Adapter (in-box Windows acpi.sys).
    Device (AC0)
    {
      Name (_HID, "ACPI0003")
      Name (_UID, Zero)
      Name (_STA, 0x0F)
      Name (_PCL, Package () { \_SB })

      Method (_PSR, 0, NotSerialized)
      {
        If (LNotEqual (\_SB.ACON, Zero))
        {
          Return (One)
        }
        Return (Zero)
      }
    }

    // Standard ACPI Control Method Battery (in-box Windows CmBatt.sys).
    Device (BAT0)
    {
      Name (_HID, EisaId ("PNP0C0A"))
      Name (_UID, Zero)
      Name (_PCL, Package () { \_SB })

      Method (_STA, 0, NotSerialized)
      {
        If (LNotEqual (\_SB.PRES, Zero))
        {
          Return (0x1F)
        }
        Return (0x0F)
      }

      Method (_INI, 0, NotSerialized)
      {
        // Ensure crosvm's GoldfishBattery monitor thread is activated.
        If (LEqual (\_SB.IENA, Zero))
        {
          Store (\_SB.ISTS, Local0)
          Store (0x03, \_SB.IENA)
        }
      }

      Name (PBIF, Package (13)
      {
        0x00000001, // 0: Power Unit = 1 (mAh / mA)
        0x00001388, // 1: Design Capacity (mAh)
        0x00001388, // 2: Last Full Charge Capacity (mAh)
        0x00000001, // 3: Battery Technology (1 = Secondary)
        0x00000F0A, // 4: Design Voltage (mV)
        0x000001F4, // 5: Design Capacity of Warning (10%)
        0x000000FA, // 6: Design Capacity of Low (5%)
        0x00000001, // 7: Capacity Granularity 1 (mAh)
        0x00000001, // 8: Capacity Granularity 2 (mAh)
        "Goldfish", // 9: Model Number
        "0001",     // 10: Serial Number
        "Li-Ion",   // 11: Battery Type
        "DroidVM"   // 12: OEM Information
      })

      Method (_BIF, 0, Serialized)
      {
        // Charge full in uAh -> mAh; fall back to 5000 mAh if host reports 0.
        Store (\_SB.CHGF, Local0)
        Divide (Local0, 1000, Local1, Local0)
        If (LEqual (Local0, Zero))
        {
          Store (5000, Local0)
        }
        Divide (\_SB.DCAP, 1000, Local1, Local5)
        If (LEqual (Local5, Zero)) { Store (Local0, Local5) }
        Store (Local5, Index (PBIF, 1))
        Store (Local0, Index (PBIF, 2))

        // Warning = 10%, Low = 5%.
        Divide (Local0, 10, Local1, Local2)
        Store (Local2, Index (PBIF, 5))
        Divide (Local0, 20, Local1, Local2)
        Store (Local2, Index (PBIF, 6))

        // Voltage in uV -> mV; fall back to 3850 mV if host reports 0.
        Store (\_SB.DVOL, Local3)
        If (LEqual (Local3, Zero)) { Store (\_SB.VOLT, Local3) }
        Divide (Local3, 1000, Local1, Local3)
        If (LEqual (Local3, Zero))
        {
          Store (3850, Local3)
        }
        Store (Local3, Index (PBIF, 4))

        Return (PBIF)
      }

      Name (PBST, Package (4)
      {
        0x00000000, // 0: Battery State
        0x00000000, // 1: Present Rate (mA)
        0x00001388, // 2: Remaining Capacity (mAh)
        0x00000F0A  // 3: Present Voltage (mV)
      })

      Method (_BST, 0, Serialized)
      {
        // Map Goldfish BATTERY_STATUS to ACPI _BST state bitfield:
        //   1 (Charging)     -> 0x02 (Charging)
        //   2 (Discharging)  -> 0x01 (Discharging)
        //   3 (NotCharging)  -> 0x00 (Idle/Full)
        //   0 (Unknown)      -> 0x01 if AC offline else 0x00
        Store (\_SB.BSTS, Local0)
        If (LEqual (Local0, 1))
        {
          Store (0x02, Local1)
        }
        ElseIf (LEqual (Local0, 2))
        {
          Store (0x01, Local1)
        }
        ElseIf (LEqual (Local0, 3))
        {
          Store (0x00, Local1)
        }
        Else
        {
          If (LEqual (\_SB.ACON, Zero))
          {
            Store (0x01, Local1)
          }
          Else
          {
            Store (0x00, Local1)
          }
        }
        Store (Local1, Index (PBST, 0))

        // Present Rate in mA (crosvm sysfs backend reports unsigned uA magnitude).
        Store (\_SB.CURR, Local2)
        Divide (Local2, 1000, Local3, Local2)
        Store (Local2, Index (PBST, 1))

        // Full capacity in mAh (matches _BIF so reported % equals Android capacity %).
        Store (\_SB.CHGF, Local4)
        Divide (Local4, 1000, Local3, Local4)
        If (LEqual (Local4, Zero))
        {
          Store (5000, Local4)
        }

        // Remaining Capacity = FullCap * CAPA / 100 (clamped to 0..100%).
        Store (\_SB.CAPA, Local5)
        If (LGreater (Local5, 100))
        {
          Store (100, Local5)
        }
        Multiply (Local4, Local5, Local6)
        Divide (Local6, 100, Local3, Local6)
        Store (Local6, Index (PBST, 2))

        // Present Voltage in mV.
        Store (\_SB.VOLT, Local7)
        Divide (Local7, 1000, Local3, Local7)
        If (LEqual (Local7, Zero))
        {
          Store (3850, Local7)
        }
        Store (Local7, Index (PBST, 3))

        Return (PBST)
      }
    }

    // Generic Event Device forwarding Goldfish Battery SPI interrupts to
    // BAT0 and AC0 so plug/unplug and charge-level changes update live.
    Device (GEDB)
    {
      Name (_HID, "ACPI0013")
      Name (_UID, 0x42415430)
      Name (_STA, 0x0F)
      Name (_CRS, ResourceTemplate ()
      {
        Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive)
        {
          0x00000023
        }
      })

      Method (_INI, 0, NotSerialized)
      {
        Store (\_SB.ISTS, Local0)
        Store (0x03, \_SB.IENA)
      }

      Method (_EVT, 1, Serialized)
      {
        Store (\_SB.ISTS, Local0)
        If (And (Local0, 0x01))
        {
          Notify (\_SB.BAT0, 0x80)
        }
        If (And (Local0, 0x02))
        {
          Notify (\_SB.AC0, 0x80)
        }
      }
    }
  }
}
