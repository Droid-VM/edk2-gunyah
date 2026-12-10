/** @file
  ACPI SSDT template exposing TPM 2.0 CRB device (MSFT0101) to Windows-on-ARM.

  Supports both Start Method 7 (direct MMIO CRB) and Start Method 8 (CRB in
  Gunyah-shared RAM with ACPI _DSM doorbell to avoid ARM64 ISV=0 LDP/LDAPR
  Stage-2 faults in Windows tpm.sys).

  At boot, GunyahTpm2AcpiDxe uses AmlLib to update DBAS to the FDT `reg`
  doorbell address and to attach `_CRS` (Memory32Fixed) from FDT `tcg,tpm-crb`.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

DefinitionBlock ("Tpm2SsdtTemplate.aml", "SSDT", 2, "DROIDV", "DVM-TPM2", 0x00001320)
{
  Scope (\_SB)
  {
    Device (TPM0)
    {
      Name (_HID, "MSFT0101")
      Name (_STR, Unicode ("TPM 2.0 Device"))
      Name (_UID, 1)

      // Patched at runtime by GunyahTpm2AcpiDxe via AmlNameOpUpdateInteger()
      // from the FDT `tcg,tpm-crb` `reg` property.
      Name (DBAS, 0x00000000)

      Method (_STA, 0, NotSerialized)
      {
        Return (0x0F)
      }

      OperationRegion (TPMD, SystemMemory, DBAS, 0x00000004)
      Field (TPMD, DWordAcc, NoLock, Preserve)
      {
        TRIG, 32
      }

      Method (_DSM, 4, Serialized)
      {
        // TCG ACPI TPM 2.0 Start Method 8 (_DSM Start Function)
        If (LEqual (Arg0, ToUUID ("6bbf6cab-5463-4714-b7cd-f0203c0368d4")))
        {
          If (LEqual (Arg2, 0))
          {
            Return (Buffer () { 0x03 })
          }
          If (LEqual (Arg2, 1))
          {
            Store (0x00000001, TRIG)
            Return (0x00000000)
          }
          Return (0x00000001)
        }

        // TCG Physical Presence Interface (PPI)
        If (LEqual (Arg0, ToUUID ("3dddfaa6-361b-4eb4-a424-8d10089d1653")))
        {
          If (LEqual (Arg2, 0))
          {
            Return (Buffer () { 0x01 })
          }
          Return (0)
        }

        Return (Buffer () { 0x00 })
      }
    }
  }
}
