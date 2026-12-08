/** @file
  ACPI SSDT template exposing TPM 2.0 CRB device (MSFT0101) to Windows-on-ARM.

  TPM0._CRS is patched at runtime from the FDT `tcg,tpm-crb` node by
  GunyahTpm2AcpiDxe.

  SPDX-License-Identifier: BSD-2-Clause-Patent
**/

DefinitionBlock ("Tpm2SsdtTemplate.aml", "SSDT", 2, "LENOVO", "TP-N42  ", 0x00001320)
{
  Scope (\_SB)
  {
    Device (TPM0)
    {
      Name (_HID, "MSFT0101")
      Name (_CID, "MSFT0101")
      Name (_STR, Unicode ("TPM 2.0 Device"))
      Name (_UID, 1)

      Method (_STA, 0, NotSerialized)
      {
        Return (0x0F)
      }

      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x00008000, 0x00001000)
      })

      Method (_DSM, 4, Serialized)
      {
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
