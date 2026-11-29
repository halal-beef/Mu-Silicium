/** @file
  Transfer exclusive USB ownership to Carbon at ReadyToBoot and publish a
  polled MMIO 16550 debug port. USB remains available in the UEFI menu before
  the handoff; subsequent USB function starts are rejected.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#include <Guid/EventGroup.h>
#include <IndustryStandard/DebugPort2Table.h>
#include <Library/ArmSmcLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CarbonUsbDebug.h>
#include <Library/DebugLib.h>
#include <Library/PcdLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/AcpiTable.h>
#include <Protocol/UsbFunctionIo.h>

#pragma pack(1)
typedef struct {
  EFI_ACPI_DEBUG_PORT_2_DESCRIPTION_TABLE Header;
  EFI_ACPI_DBG2_DEBUG_DEVICE_INFORMATION_STRUCT Device;
  EFI_ACPI_5_0_GENERIC_ADDRESS_STRUCTURE Address;
  UINT32 AddressSize;
  CHAR8 Namespace[2];
} CARBON_DBG2;
#pragma pack()

STATIC BOOLEAN mStarted;
STATIC BOOLEAN mHasStats;
STATIC EFI_EVENT mUsbPollEvent;

STATIC
VOID
EFIAPI
CarbonUsbDebugPoll (IN EFI_EVENT Event, IN VOID *Context)
{
  ARM_SMC_ARGS Args = { 0 };
  (VOID)Event;
  (VOID)Context;
  if (!mStarted) return;
  Args.Arg0 = CARBON_DEBUG_POLL;
  ArmCallSmc (&Args);
}

STATIC
VOID
EFIAPI
CarbonUsbDebugExit (IN EFI_EVENT Event, IN VOID *Context)
{
  (VOID)Context;
  if (mUsbPollEvent != NULL) {
    gBS->SetTimer (mUsbPollEvent, TimerCancel, 0);
    gBS->CloseEvent (mUsbPollEvent);
    mUsbPollEvent = NULL;
  }
  gBS->CloseEvent (Event);
  // After ExitBootServices Carbon services USB from its own EL2 entries.
}

STATIC
VOID
CarbonUsbDebugStartPolling (VOID)
{
  EFI_STATUS Status;
  EFI_EVENT ExitEvent;
  Status = gBS->CreateEvent (EVT_TIMER | EVT_NOTIFY_SIGNAL, TPL_NOTIFY,
                            CarbonUsbDebugPoll, NULL, &mUsbPollEvent);
  if (EFI_ERROR (Status)) {
    mUsbPollEvent = NULL;
    return;
  }
  Status = gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_NOTIFY, CarbonUsbDebugExit,
                             NULL, &gEfiEventExitBootServicesGuid, &ExitEvent);
  if (EFI_ERROR (Status)) {
    gBS->CloseEvent (mUsbPollEvent);
    mUsbPollEvent = NULL;
    return;
  }
  Status = gBS->SetTimer (mUsbPollEvent, TimerPeriodic, 10000); // 1 ms.
  if (EFI_ERROR (Status)) {
    gBS->CloseEvent (mUsbPollEvent);
    mUsbPollEvent = NULL;
  }
}

STATIC
VOID
CarbonUsbDebugEnumeration (VOID)
{
  ARM_SMC_ARGS Args = { 0 };
  if (!mHasStats) return;
  // ReadyToBoot may be followed by long boot-manager work without one of
  // Carbon's trapped accesses. Service EP0 explicitly during enumeration.
  // This is bounded: an unplugged cable must still allow firmware to boot.
  for (UINTN I = 0; I < 5000; I++) {
    Args.Arg0 = CARBON_DEBUG_USB_STATS;
    ArmCallSmc (&Args);
    if ((Args.Arg0 & (BIT1 | BIT2)) != 0) break; // Failed or configured.
    gBS->Stall (1000);
  }
  Print (L"Carbon USB: state=%lx polls=%lu events=%lu last=%08lx\r\n",
         Args.Arg0, Args.Arg1, Args.Arg2, Args.Arg3);
  Print (L" setup=%016lx cmd/error=%016lx result/trb=%016lx hw=%016lx\r\n",
         Args.Arg4, Args.Arg5, Args.Arg6, Args.Arg7);
  if ((Args.Arg0 & BIT2) == 0) {
    Print (L"USB not configured yet; capture these Carbon USB status lines.\r\n");
    // Keep them visible while continuing EP0 servicing for a retry/photo.
    for (UINTN I = 0; I < 3000; I++) {
      CarbonUsbDebugPoll (NULL, NULL);
      gBS->Stall (1000);
    }
  }
}

STATIC
VOID
EFIAPI
CarbonUsbDebugReady (IN EFI_EVENT Event, IN VOID *Context)
{
  EFI_STATUS Status;
  EFI_ACPI_TABLE_PROTOCOL *Acpi;
  EFI_USBFN_IO_PROTOCOL *Usb;
  EFI_PHYSICAL_ADDRESS InfoAddress = 0;
  CARBON_USB_DEBUG_INFO *Info;
  ARM_SMC_ARGS Args = { 0 };
  CARBON_DBG2 Table;
  UINTN TableKey;

  (VOID)Context;
  if (mStarted) return;
  gBS->CloseEvent (Event);
  Status = gBS->LocateProtocol (&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "Carbon USB: ACPI protocol unavailable: %r\n", Status));
    return;
  }
  Status = gBS->AllocatePages (AllocateAnyPages, EfiReservedMemoryType, 1, &InfoAddress);
  if (EFI_ERROR (Status)) return;
  Info = (CARBON_USB_DEBUG_INFO *)(UINTN)InfoAddress;
  ZeroMem (Info, EFI_PAGE_SIZE);

  // Stop the UEFI function before Carbon touches endpoint/DMA state.
  Status = gBS->LocateProtocol (&gEfiUsbFunctionIoProtocolGuid, NULL, (VOID **)&Usb);
  if (!EFI_ERROR (Status)) {
    Status = Usb->StopController (Usb);
    if (EFI_ERROR (Status)) {
      gBS->FreePages (InfoAddress, 1);
      DEBUG ((DEBUG_ERROR, "Carbon USB: could not stop UEFI USB: %r\n", Status));
      return;
    }
  }
  // Reserve ownership before START. A zero signature prevents the serial
  // library from making SMCs until activation has actually completed.
  Status = gBS->InstallConfigurationTable (&gCarbonUsbDebugInfoGuid, Info);
  if (EFI_ERROR (Status)) {
    gBS->FreePages (InfoAddress, 1);
    return;
  }
  Print (L"Carbon USB: activating EL2 transport...\r\n");
  Args.Arg0 = CARBON_DEBUG_START;
  ArmCallSmc (&Args);
  if (Args.Arg0 != 0) {
    Status = gBS->InstallConfigurationTable (&gCarbonUsbDebugInfoGuid, NULL);
    if (!EFI_ERROR (Status)) gBS->FreePages (InfoAddress, 1);
    Print (L"Carbon USB: EL2 transport initialization failed.\r\n");
    DEBUG ((DEBUG_ERROR, "Carbon USB: EL2 transport initialization failed\n"));
    return;
  }
  mStarted = TRUE;

  Info->Version = CARBON_DEBUG_VERSION;
  Info->Flags = 1;
  Info->UartBase = CARBON_DEBUG_UART_BASE;
  Info->Signature = CARBON_DEBUG_INFO_SIGNATURE;
  CarbonUsbDebugStartPolling ();
  CarbonUsbDebugEnumeration ();

  ZeroMem (&Table, sizeof (Table));
  Table.Header.Header.Signature = SIGNATURE_32 ('D','B','G','2');
  Table.Header.Header.Length = sizeof (Table);
  Table.Header.Header.Revision = EFI_ACPI_DEBUG_PORT_2_TABLE_REVISION;
  CopyMem (Table.Header.Header.OemId, "CARBON", 6);
  CopyMem (&Table.Header.Header.OemTableId, "USB16550", 8);
  Table.Header.Header.OemRevision = 1;
  Table.Header.Header.CreatorId = SIGNATURE_32 ('C','A','R','B');
  Table.Header.Header.CreatorRevision = 1;
  Table.Header.OffsetDbgDeviceInfo = OFFSET_OF (CARBON_DBG2, Device);
  Table.Header.NumberDbgDeviceInfo = 1;
  Table.Device.Revision = EFI_ACPI_DBG2_DEBUG_DEVICE_INFORMATION_STRUCT_REVISION;
  Table.Device.Length = sizeof (Table) - OFFSET_OF (CARBON_DBG2, Device);
  Table.Device.NumberofGenericAddressRegisters = 1;
  Table.Device.NameSpaceStringLength = sizeof (Table.Namespace);
  Table.Device.NameSpaceStringOffset = OFFSET_OF (CARBON_DBG2, Namespace) - OFFSET_OF (CARBON_DBG2, Device);
  Table.Device.PortType = EFI_ACPI_DBG2_PORT_TYPE_SERIAL;
  Table.Device.PortSubtype = EFI_ACPI_DBG2_PORT_SUBTYPE_SERIAL_16550_WITH_GAS;
  Table.Device.BaseAddressRegisterOffset = OFFSET_OF (CARBON_DBG2, Address) - OFFSET_OF (CARBON_DBG2, Device);
  Table.Device.AddressSizeOffset = OFFSET_OF (CARBON_DBG2, AddressSize) - OFFSET_OF (CARBON_DBG2, Device);
  Table.Address.AddressSpaceId = 0; // System memory.
  Table.Address.RegisterBitWidth = 32; // Four-byte register stride.
  Table.Address.AccessSize = 3; // DWORD, not a literal bit width.
  Table.Address.Address = CARBON_DEBUG_UART_BASE;
  Table.AddressSize = CARBON_DEBUG_UART_SIZE;
  Table.Namespace[0] = '.'; // Debug-only device, no normal serial driver/IRQ.
  Status = Acpi->InstallAcpiTable (Acpi, &Table, sizeof (Table), &TableKey);
  DEBUG ((DEBUG_WARN, "Carbon USB: exclusive transport active; DBG2 install: %r\n", Status));
}

EFI_STATUS
CarbonUsbDebugPrepare (VOID)
{
  ARM_SMC_ARGS Args = { 0 };
  EFI_EVENT Event;
  if (!FixedPcdGetBool (PcdCarbonUsbDebugEnable)) return EFI_SUCCESS;
  // Called only after the hypervisor start has succeeded, never probe an
  // unknown vendor SMC from early SEC/DXE debug output.
  Args.Arg0 = CARBON_DEBUG_QUERY;
  ArmCallSmc (&Args);
  if (Args.Arg0 != CARBON_DEBUG_VERSION || !(Args.Arg1 & 1) ||
      Args.Arg2 != CARBON_DEBUG_UART_BASE || Args.Arg3 != 4) {
    DEBUG ((DEBUG_ERROR, "Carbon USB: import a USB_UART=1 hypervisor first\n"));
    return EFI_UNSUPPORTED;
  }
  mHasStats = (Args.Arg1 & CARBON_DEBUG_CAP_USB_STATS) != 0;
  return gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK, CarbonUsbDebugReady,
                           NULL, &gEfiEventReadyToBootGuid, &Event);
}
