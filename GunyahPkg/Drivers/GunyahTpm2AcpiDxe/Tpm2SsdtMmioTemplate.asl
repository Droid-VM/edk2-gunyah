/** @file
  ACPI SSDT template exposing TPM 2.0 CRB device (MSFT0101) for Start Method 7
  (direct MMIO CRB without ACPI Start _DSM / OperationRegion(TPMD)).

  At boot, GunyahTpm2AcpiDxe uses AmlLib to attach `_CRS` (Memory32Fixed) from
  FDT `tcg,tpm-crb`.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

DefinitionBlock ("Tpm2SsdtMmioTemplate.aml", "SSDT", 2, "DROIDV", "DVM-TPM2", 0x00001320)
{
  Scope (\_SB)
  {
    Device (TPM0)
    {
      Name (_HID, "MSFT0101")
      Name (_STR, Unicode ("TPM 2.0 Device"))
      Name (_UID, 1)

      Method (_STA, 0, NotSerialized)
      {
        Return (0x0F)
      }

      Method (_DSM, 4, Serialized)
      {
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
