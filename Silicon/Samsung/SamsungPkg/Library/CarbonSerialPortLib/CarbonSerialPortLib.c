/** @file
  Bounded polled serial output through Carbon's virtual UART. Available after
  ReadyToBoot; never probe vendor SMCs from firmware before the handoff.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include <Library/ArmSmcLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CarbonUsbDebug.h>
#include <Library/FrameBufferSerialMirrorLib.h>
#include <Library/SerialPortLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>

STATIC
BOOLEAN
Active (VOID)
{
  if (gST == NULL || gST->ConfigurationTable == NULL) return FALSE;
  for (UINTN I = 0; I < gST->NumberOfTableEntries; I++) {
    EFI_CONFIGURATION_TABLE *Entry = &gST->ConfigurationTable[I];
    if (CompareGuid (&Entry->VendorGuid, &gCarbonUsbDebugInfoGuid)) {
      CARBON_USB_DEBUG_INFO *Info = Entry->VendorTable;
      return Info != NULL && Info->Signature == CARBON_DEBUG_INFO_SIGNATURE &&
             Info->Version == CARBON_DEBUG_VERSION && (Info->Flags & 1) != 0;
    }
  }
  return FALSE;
}

UINTN
EFIAPI
SerialPortWrite (IN UINT8 *Buffer, IN UINTN NumberOfBytes)
{
  UINTN Written = 0;
  UINTN Waited = 0;
  UINTN DisplayWritten;
  if (Buffer == NULL) return 0;
  DisplayWritten = FrameBufferSerialPortWrite (Buffer, NumberOfBytes);
  if (!Active ()) return DisplayWritten;
  while (Written < NumberOfBytes) {
    ARM_SMC_ARGS Args = { 0 };
    UINTN Count = MIN ((UINTN)8, NumberOfBytes - Written);
    Args.Arg0 = CARBON_DEBUG_UART_WRITE;
    for (UINTN I = 0; I < Count; I++) Args.Arg1 |= (UINT64)Buffer[Written + I] << (8 * I);
    Args.Arg2 = Count;
    ArmCallSmc (&Args);
    if (Args.Arg0 > Count) break;
    Written += Args.Arg0;
    if (Args.Arg0 == 0) {
      // No PC connected must never stop firmware boot indefinitely.
      if (Waited >= 5000) break;
      MicroSecondDelay (10);
      Waited += 10;
    }
  }
  return MAX (Written, DisplayWritten);
}

UINTN
EFIAPI
SerialPortRead (OUT UINT8 *Buffer, IN UINTN NumberOfBytes)
{
  UINTN Read = 0;
  if (Buffer == NULL || !Active ()) return 0;
  while (Read < NumberOfBytes) {
    ARM_SMC_ARGS Args = { 0 };
    UINTN Count = MIN ((UINTN)8, NumberOfBytes - Read);
    Args.Arg0 = CARBON_DEBUG_UART_READ;
    Args.Arg1 = Count;
    ArmCallSmc (&Args);
    if (Args.Arg0 == 0 || Args.Arg0 > Count) break;
    for (UINTN I = 0; I < Args.Arg0; I++) Buffer[Read++] = (UINT8)(Args.Arg1 >> (8 * I));
  }
  return Read;
}

BOOLEAN
EFIAPI
SerialPortPoll (VOID)
{
  ARM_SMC_ARGS Args = { 0 };
  if (!Active ()) return FALSE;
  Args.Arg0 = CARBON_DEBUG_UART_STATUS;
  ArmCallSmc (&Args);
  return Args.Arg0 != MAX_UINT64 && (Args.Arg0 & 1) != 0;
}

EFI_STATUS
EFIAPI
SerialPortInitialize (VOID)
{
  // Framebuffer output also works before the ReadyToBoot USB handoff.
  return FrameBufferSerialPortInitialize ();
}

EFI_STATUS
EFIAPI
SerialPortSetControl (IN UINT32 Control)
{
  (VOID)Control;
  return EFI_UNSUPPORTED;
}

EFI_STATUS
EFIAPI
SerialPortGetControl (OUT UINT32 *Control)
{
  if (Control == NULL) return EFI_INVALID_PARAMETER;
  *Control = EFI_SERIAL_CLEAR_TO_SEND | EFI_SERIAL_DATA_SET_READY |
             EFI_SERIAL_CARRIER_DETECT;
  if (!SerialPortPoll ()) *Control |= EFI_SERIAL_INPUT_BUFFER_EMPTY;
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
SerialPortSetAttributes (
  IN OUT UINT64 *BaudRate, IN OUT UINT32 *ReceiveFifoDepth,
  IN OUT UINT32 *Timeout, IN OUT EFI_PARITY_TYPE *Parity,
  IN OUT UINT8 *DataBits, IN OUT EFI_STOP_BITS_TYPE *StopBits)
{
  (VOID)BaudRate; (VOID)ReceiveFifoDepth; (VOID)Timeout;
  (VOID)Parity; (VOID)DataBits; (VOID)StopBits;
  // Virtual UART settings are programmed through its MMIO registers by KD.
  return EFI_UNSUPPORTED;
}
