#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Guid/EventGroup.h>

#include "UsbfnMtu3Dxe.h"

STATIC CHAR16 mManufacturerName[] = L"Mu-Silicium";
STATIC CHAR16 mProductName[]      = L"MediaTek MTU3 Device";
STATIC CHAR16 mSerialNumber[]     = L"0123456789ABCDEF";

STATIC EFI_STATUS
Mtu3ValidateEndpoint (MTU3_DEV *Dev, UINT8 Ep, EFI_USBFN_ENDPOINT_DIRECTION Dir)
{
  if (Ep >= MTU3_MAX_EP || (Dir != EfiUsbEndpointDirectionDeviceRx && Dir != EfiUsbEndpointDirectionDeviceTx)) {
    return EFI_INVALID_PARAMETER;
  }

  if (Dev->Started && Ep > (Dir ? Dev->NumIn : Dev->NumOut)) {
    return EFI_INVALID_PARAMETER;
  }

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
Mtu3GetDeviceInfo (
  IN     EFI_USBFN_IO_PROTOCOL    *This,
  IN     EFI_USBFN_DEVICE_INFO_ID  Id,
  IN OUT UINTN                    *BufferSize,
  OUT    VOID                     *Buffer OPTIONAL)
{
  CHAR16 *String;
  UINTN   Size;

  if (This == NULL || BufferSize == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (*BufferSize != 0 && Buffer == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  switch (Id) {
    case EfiUsbDeviceInfoSerialNumber:
      String = mSerialNumber;
      break;
    case EfiUsbDeviceInfoManufacturerName:
      String = mManufacturerName;
      break;
    case EfiUsbDeviceInfoProductName:
      String = mProductName;
      break;
    default:
      return EFI_INVALID_PARAMETER;
  }

  Size = StrSize (String);

  if (*BufferSize < Size) {
    *BufferSize = Size;
    return EFI_BUFFER_TOO_SMALL;
  }

  CopyMem (Buffer, String, Size);
  *BufferSize = Size;

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
Mtu3GetVendorIdProductId (
  IN  EFI_USBFN_IO_PROTOCOL *This,
  OUT UINT16                *Vid,
  OUT UINT16                *Pid)
{
  MTU3_DEV *Dev;

  if (This == NULL || Vid == NULL || Pid == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Dev = MTU3_FROM_IO (This);

  *Vid = Dev->Platform.VendorId;
  *Pid = Dev->Platform.ProductId;

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
Mtu3GetMaxTransferSize (
  IN  EFI_USBFN_IO_PROTOCOL *This,
  OUT UINTN                 *MaxTransferSize)
{
  if (This == NULL || MaxTransferSize == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *MaxTransferSize = MTU3_MAX_TRANSFER;

  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
EFIAPI
Mtu3SetEndpointPolicy (
  IN EFI_USBFN_IO_PROTOCOL        *This,
  IN UINT8                         EndpointIndex,
  IN EFI_USBFN_ENDPOINT_DIRECTION  Direction,
  IN EFI_USBFN_POLICY_TYPE         PolicyType,
  IN UINTN                         BufferSize,
  IN VOID                         *Buffer)
{
  MTU3_DEV  *Dev;
  EFI_STATUS Status;

  if (This == NULL || Buffer == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Dev = MTU3_FROM_IO (This);

  Status = Mtu3ValidateEndpoint (Dev, EndpointIndex, Direction);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  switch (PolicyType) {
    case EfiUsbPolicyZeroLengthTermination:
      if (BufferSize < sizeof (BOOLEAN)) {
        return EFI_INVALID_PARAMETER;
      }

      Dev->Endpoints[EndpointIndex][Direction].ZeroLengthTermination = *(BOOLEAN *)Buffer;
      return EFI_SUCCESS;

    case EfiUsbPolicyMaxTransactionSize:
    case EfiUsbPolicyZeroLengthTerminationSupport:
      return EFI_UNSUPPORTED;

    default:
      return EFI_INVALID_PARAMETER;
  }
}

STATIC
EFI_STATUS
EFIAPI
Mtu3GetEndpointPolicy (
  IN     EFI_USBFN_IO_PROTOCOL        *This,
  IN     UINT8                         EndpointIndex,
  IN     EFI_USBFN_ENDPOINT_DIRECTION  Direction,
  IN     EFI_USBFN_POLICY_TYPE         PolicyType,
  IN OUT UINTN                        *BufferSize,
  IN OUT VOID                         *Buffer)
{
  MTU3_DEV  *Dev;
  EFI_STATUS Status;

  if (This == NULL || BufferSize == NULL || Buffer == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Dev = MTU3_FROM_IO (This);

  Status = Mtu3ValidateEndpoint (Dev, EndpointIndex, Direction);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  switch (PolicyType) {
    case EfiUsbPolicyMaxTransactionSize:
      if (*BufferSize < sizeof (UINTN)) {
        *BufferSize = sizeof (UINTN);
        return EFI_BUFFER_TOO_SMALL;
      }

      *(UINTN *)Buffer = MTU3_MAX_TRANSFER;
      *BufferSize      = sizeof (UINTN);
      return EFI_SUCCESS;

    case EfiUsbPolicyZeroLengthTerminationSupport:
      if (*BufferSize < sizeof (BOOLEAN)) {
        *BufferSize = sizeof (BOOLEAN);
        return EFI_BUFFER_TOO_SMALL;
      }

      *(BOOLEAN *)Buffer = TRUE;
      *BufferSize        = sizeof (BOOLEAN);
      return EFI_SUCCESS;

    case EfiUsbPolicyZeroLengthTermination:
      if (*BufferSize < sizeof (BOOLEAN)) {
        *BufferSize = sizeof (BOOLEAN);
        return EFI_BUFFER_TOO_SMALL;
      }

      *(BOOLEAN *)Buffer = Dev->Endpoints[EndpointIndex][Direction].ZeroLengthTermination;
      *BufferSize        = sizeof (BOOLEAN);
      return EFI_SUCCESS;

    default:
      return EFI_INVALID_PARAMETER;
  }
}
STATIC EFI_STATUS EFIAPI
Mtu3DetectPort (EFI_USBFN_IO_PROTOCOL *This, EFI_USBFN_PORT_TYPE *PortType)
{
  MTU3_DEV *Dev;

  if (This == NULL || PortType == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Dev = MTU3_FROM_IO (This);
  // No BC1.2 charger detection is claimed. Report a data port after attach.
  *PortType = Dev->Started && Dev->Connected ? EfiUsbStandardDownstreamPort : EfiUsbUnknownPort;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI
Mtu3GetEndpointMaxPacketSize (EFI_USBFN_IO_PROTOCOL *This, EFI_USB_ENDPOINT_TYPE Type,
                              EFI_USB_BUS_SPEED Speed, UINT16 *Size)
{
  if (This == NULL || Size == NULL || (Type != UsbEndpointControl && Type != UsbEndpointBulk)) {
    return EFI_INVALID_PARAMETER;
  }

  if (Speed == UsbBusSpeedUnknown) {
    Speed = UsbBusSpeedHigh;
  }

  if (Speed != UsbBusSpeedFull && Speed != UsbBusSpeedHigh) {
    return EFI_UNSUPPORTED;
  }

  *Size = Type == UsbEndpointControl || Speed == UsbBusSpeedFull ? 64 : 512;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI
Mtu3ConfigureEnableEndpoints (EFI_USBFN_IO_PROTOCOL *This, EFI_USB_DEVICE_INFO *Info)
{
  MTU3_DEV *Dev;
  EFI_USB_CONFIG_INFO *Config;
  EFI_USB_INTERFACE_INFO *Interface;
  EFI_USB_ENDPOINT_DESCRIPTOR *Descriptor;
  UINTN Index, Ep, Dir;
  BOOLEAN Used[MTU3_MAX_EP][2];
  EFI_STATUS Status;
  UINT16 Packet;

  if (This == NULL || Info == NULL || Info->DeviceDescriptor == NULL || Info->ConfigInfoTable == NULL ||
      Info->ConfigInfoTable[0] == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Dev = MTU3_FROM_IO (This);
  if (!Dev->Started || Dev->Failed) {
    return EFI_NOT_READY;
  }

  Config = Info->ConfigInfoTable[0];
  if (Config->ConfigDescriptor == NULL || Config->InterfaceInfoTable == NULL || Config->InterfaceInfoTable[0] == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (Info->DeviceDescriptor->NumConfigurations != 1 || Config->ConfigDescriptor->NumInterfaces != 1) {
    return EFI_UNSUPPORTED;
  }

  Interface = Config->InterfaceInfoTable[0];
  if (Interface->InterfaceDescriptor == NULL || Interface->EndpointDescriptorTable == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  ZeroMem (Used, sizeof Used);
  for (Index = 0; Index < Interface->InterfaceDescriptor->NumEndpoints; Index++) {
    Descriptor = Interface->EndpointDescriptorTable[Index];
    if (Descriptor == NULL) {
      return EFI_INVALID_PARAMETER;
    }

    Ep  = Descriptor->EndpointAddress & 0x0F;
    Dir = (Descriptor->EndpointAddress & USB_ENDPOINT_DIR_IN) != 0;
    if ((Descriptor->Attributes & USB_ENDPOINT_TYPE_MASK) != USB_ENDPOINT_BULK) {
      return EFI_UNSUPPORTED;
    }

    if (Ep == 0 || Used[Ep][Dir] || Ep > (Dir ? Dev->NumIn : Dev->NumOut) ||
        Ep * MTU3_FIFO_SEGMENT > (Dir ? Dev->TxFifoSize : Dev->RxFifoSize)) {
      return EFI_INVALID_PARAMETER;
    }

    Used[Ep][Dir] = TRUE;
  }

  if (Dev->Configured) {
    // Disable pullup before altering FIFO or queue configuration.
    MmioAnd32 (Dev->Base + MTU3_POWER_MANAGEMENT, ~(UINT32)MTU3_SOFT_CONN);
  }

  for (Ep = 0; Ep < MTU3_MAX_EP; Ep++) {
    for (Dir = 0; Dir < 2; Dir++) {
      if (Ep == 0 || Used[Ep][Dir] || Dev->Endpoints[Ep][Dir].Enabled) {
        if (Ep != 0 && Used[Ep][Dir]) {
          if (Dev->Endpoints[Ep][Dir].Gpd == NULL) {
            Dev->Endpoints[Ep][Dir].Gpd = Mtu3AllocateDma (EFI_PAGE_SIZE);
          }

          if (Dev->Endpoints[Ep][Dir].Bounce == NULL) {
            Dev->Endpoints[Ep][Dir].Bounce = Mtu3AllocateDma (MTU3_DMA_CHUNK);
          }
          if (Dev->Endpoints[Ep][Dir].Gpd == NULL || Dev->Endpoints[Ep][Dir].Bounce == NULL) {
            return EFI_OUT_OF_RESOURCES;
          }
        }

        Packet = Ep == 0 || Dev->Speed == UsbBusSpeedFull ? 64 : 512;
        Status = Mtu3EnableEndpoint (Dev, (UINT8)Ep, (UINT8)Dir, Packet);
        if (EFI_ERROR (Status)) {
          return Status;
        }

        if (Ep != 0 && !Used[Ep][Dir]) {
          Dev->Endpoints[Ep][Dir].Enabled = FALSE;
          MmioWrite32 (Dev->Base + (Dir ? MTU3_TXCSR (Ep) : MTU3_RXCSR (Ep)), 0);
        }
      }
    }
  }

  Dev->Configured = TRUE;
  MmioOr32 (Dev->Base + MTU3_POWER_MANAGEMENT, MTU3_SOFT_CONN | MTU3_SUSPENDM_ENABLE);
  DEBUG ((EFI_D_INFO, "MTU3: USB2 function connected\n"));
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI
Mtu3AbortTransfer (EFI_USBFN_IO_PROTOCOL *This, UINT8 Ep, EFI_USBFN_ENDPOINT_DIRECTION Dir)
{
  MTU3_DEV *Dev;
  EFI_STATUS Status;

  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Dev = MTU3_FROM_IO (This);
  Status = Mtu3ValidateEndpoint (Dev, Ep, Dir);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (!Dev->Started || !Dev->Endpoints[Ep][Dir].Enabled) {
    return EFI_NOT_READY;
  }

  return Mtu3Cancel (Dev, Ep, (UINT8)Dir, TRUE);
}

STATIC EFI_STATUS EFIAPI
Mtu3GetEndpointStallState (EFI_USBFN_IO_PROTOCOL *This, UINT8 Ep,
                          EFI_USBFN_ENDPOINT_DIRECTION Dir, BOOLEAN *State)
{
  MTU3_DEV *Dev;
  EFI_STATUS Status;

  if (This == NULL || State == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Dev = MTU3_FROM_IO (This);
  Status = Mtu3ValidateEndpoint (Dev, Ep, Dir);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  *State = Dev->Endpoints[Ep][Dir].Stalled;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI
Mtu3SetEndpointStallState (EFI_USBFN_IO_PROTOCOL *This, UINT8 Ep,
                          EFI_USBFN_ENDPOINT_DIRECTION Dir, BOOLEAN *State)
{
  MTU3_DEV *Dev;
  EFI_STATUS Status;
  BOOLEAN Stall;

  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Dev = MTU3_FROM_IO (This);
  Status = Mtu3ValidateEndpoint (Dev, Ep, Dir);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (!Dev->Started || !Dev->Endpoints[Ep][Dir].Enabled) {
    return EFI_NOT_READY;
  }

  // The bundled UFP firmware passes literal FALSE/TRUE in this argument
  // (ufpdevicefw.efi RVAs 0x18910, 0x1894C and 0x18AE4). Preserve standard
  // BOOLEAN pointers while accepting its two immediate values without a load.
  Stall = (UINTN)State <= 1 ? (BOOLEAN)(UINTN)State : *State;
  return Mtu3SetStall (Dev, Ep, (UINT8)Dir, Stall);
}

STATIC EFI_STATUS EFIAPI
Mtu3Transfer (EFI_USBFN_IO_PROTOCOL *This, UINT8 Ep, EFI_USBFN_ENDPOINT_DIRECTION Dir,
               UINTN *Size, VOID *Buffer)
{
  MTU3_DEV *Dev;
  EFI_STATUS Status;

  if (This == NULL || Size == NULL || (*Size != 0 && Buffer == NULL) || *Size > MTU3_MAX_TRANSFER) {
    return EFI_INVALID_PARAMETER;
  }

  Dev = MTU3_FROM_IO (This);
  Status = Mtu3ValidateEndpoint (Dev, Ep, Dir);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (!Dev->Started || Dev->Failed || !Dev->Endpoints[Ep][Dir].Enabled) {
    return EFI_NOT_READY;
  }

  if (Ep == 0 && *Size > Dev->Setup.Length) {
    *Size = Dev->Setup.Length;
  }

  return Mtu3Submit (Dev, Ep, (UINT8)Dir, Buffer, *Size);
}

STATIC EFI_STATUS EFIAPI
Mtu3EventHandler (EFI_USBFN_IO_PROTOCOL *This, EFI_USBFN_MESSAGE *Message,
                  UINTN *PayloadSize, EFI_USBFN_MESSAGE_PAYLOAD *Payload)
{
  MTU3_DEV *Dev;
  UINT32 Csr;

  if (This == NULL || Message == NULL || PayloadSize == NULL || Payload == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (*PayloadSize < sizeof (*Payload)) {
    *PayloadSize = sizeof (*Payload);
    return EFI_BUFFER_TOO_SMALL;
  }

  Dev = MTU3_FROM_IO (This);
  if (!Dev->Started || Dev->Failed) {
    return EFI_NOT_READY;
  }

  if (Dev->Head == Dev->Tail) {
    // The preceding setup event was consumed by the function client. Complete
    // a no-data status stage now unless it requested a stall in the meantime.
    if (Dev->Ep0StatusPending && Dev->Ep0State == Mtu3Ep0Setup) {
      Dev->Ep0StatusPending = FALSE;
      Csr = MmioRead32 (Dev->Base + MTU3_EP0CSR);
      if ((Csr & MTU3_EP0_SETUPPKTRDY) != 0 && (Csr & MTU3_EP0_SENDSTALL) == 0) {
        MmioWrite32 (Dev->Base + MTU3_EP0CSR,
                     (Csr & ~MTU3_EP0_W1C) | MTU3_EP0_SETUPPKTRDY | MTU3_EP0_DATAEND);
      }
    }

    Mtu3Poll (Dev);
  }

  if (Dev->Head == Dev->Tail) {
    *Message = EfiUsbMsgNone;
    *PayloadSize = 0;
    return EFI_SUCCESS;
  }

  *Message = Dev->Messages[Dev->Head].Message;
  CopyMem (Payload, &Dev->Messages[Dev->Head].Payload, sizeof (*Payload));
  *PayloadSize = sizeof (*Payload);
  Dev->Head = (Dev->Head + 1) % MTU3_MESSAGE_COUNT;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI
Mtu3AllocateTransferBuffer (EFI_USBFN_IO_PROTOCOL *This, UINTN Size, VOID **Buffer)
{
  MTU3_DEV *Dev;
  UINTN Index;

  if (This == NULL || Buffer == NULL || Size == 0 || Size > MAX_UINTN - EFI_PAGE_SIZE) {
    return EFI_INVALID_PARAMETER;
  }

  *Buffer = NULL;
  Dev = MTU3_FROM_IO (This);
  for (Index = 0; Index < MTU3_MAX_BUFFERS; Index++) {
    if (Dev->Buffers[Index].Buffer == NULL) {
      *Buffer = Mtu3AllocateDma (Size);
      if (*Buffer == NULL) {
        return EFI_OUT_OF_RESOURCES;
      }

      Dev->Buffers[Index].Buffer = *Buffer;
      Dev->Buffers[Index].Pages = EFI_SIZE_TO_PAGES (Size);
      return EFI_SUCCESS;
    }
  }

  return EFI_OUT_OF_RESOURCES;
}

STATIC EFI_STATUS EFIAPI
Mtu3FreeTransferBuffer (EFI_USBFN_IO_PROTOCOL *This, VOID *Buffer)
{
  MTU3_DEV *Dev;
  UINTN Index, Ep, Dir;

  if (This == NULL || Buffer == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Dev = MTU3_FROM_IO (This);
  for (Ep = 0; Ep < MTU3_MAX_EP; Ep++) {
    for (Dir = 0; Dir < 2; Dir++) {
      if (Dev->Endpoints[Ep][Dir].Active && Dev->Endpoints[Ep][Dir].Buffer == Buffer) {
        return EFI_NOT_READY;
      }
    }
  }

  for (Index = 0; Index < MTU3_MAX_BUFFERS; Index++) {
    if (Dev->Buffers[Index].Buffer == Buffer) {
      FreePages (Buffer, Dev->Buffers[Index].Pages);
      ZeroMem (&Dev->Buffers[Index], sizeof Dev->Buffers[Index]);
      return EFI_SUCCESS;
    }
  }

  return EFI_INVALID_PARAMETER;
}

STATIC EFI_STATUS EFIAPI
Mtu3StartController (EFI_USBFN_IO_PROTOCOL *This)
{
  MTU3_DEV *Dev;
  EFI_STATUS Status;

  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Dev = MTU3_FROM_IO (This);
  if (Dev->Started) {
    return Dev->Failed ? EFI_DEVICE_ERROR : EFI_SUCCESS;
  }

  Status = MtkUsbfnPhyInit ();
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "MTU3: PHY initialization failed: %r\n", Status));
    return Status;
  }

  Status = Mtu3CoreInit (Dev);
  if (EFI_ERROR (Status)) {
    Mtu3CoreStop (Dev);
    MtkUsbfnPhyExit ();
    return Status;
  }

  Dev->Head = Dev->Tail = 0;
  Dev->Started = TRUE;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI
Mtu3StopController (EFI_USBFN_IO_PROTOCOL *This)
{
  MTU3_DEV *Dev;

  if (This == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Dev = MTU3_FROM_IO (This);
  if (Dev->Started) {
    Mtu3CoreStop (Dev);
    MtkUsbfnPhyExit ();
    Dev->Started = FALSE;
    Dev->Speed = UsbBusSpeedUnknown;
    Dev->Head = Dev->Tail = 0;
  }

  return EFI_SUCCESS;
}

STATIC VOID EFIAPI
Mtu3ExitBootServices (EFI_EVENT Event, VOID *Context)
{
  MTU3_DEV *Dev = Context;

  Mtu3StopController (&Dev->UsbfnIo);
}

EFI_STATUS EFIAPI
InitUsbfnMtu3Driver (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  MTU3_DEV *Dev;
  EFI_STATUS Status;

  Dev = AllocateZeroPool (sizeof *Dev);
  if (Dev == NULL) {
    return EFI_OUT_OF_RESOURCES;
  }

  Status = MtkUsbfnGetPlatform (&Dev->Platform);
  if (EFI_ERROR (Status)) {
    FreePool (Dev);
    return Status;
  }

  Dev->Signature = MTU3_SIGNATURE;
  Dev->Base = Dev->Platform.MacBase;
  Dev->UsbfnIo.Revision                 = EFI_USBFN_IO_PROTOCOL_REVISION;
  Dev->UsbfnIo.DetectPort               = Mtu3DetectPort;
  Dev->UsbfnIo.ConfigureEnableEndpoints = Mtu3ConfigureEnableEndpoints;
  Dev->UsbfnIo.GetEndpointMaxPacketSize = Mtu3GetEndpointMaxPacketSize;
  Dev->UsbfnIo.GetDeviceInfo            = Mtu3GetDeviceInfo;
  Dev->UsbfnIo.GetVendorIdProductId     = Mtu3GetVendorIdProductId;
  Dev->UsbfnIo.AbortTransfer            = Mtu3AbortTransfer;
  Dev->UsbfnIo.GetEndpointStallState    = Mtu3GetEndpointStallState;
  Dev->UsbfnIo.SetEndpointStallState    = Mtu3SetEndpointStallState;
  Dev->UsbfnIo.EventHandler             = Mtu3EventHandler;
  Dev->UsbfnIo.Transfer                 = Mtu3Transfer;
  Dev->UsbfnIo.GetMaxTransferSize       = Mtu3GetMaxTransferSize;
  Dev->UsbfnIo.AllocateTransferBuffer   = Mtu3AllocateTransferBuffer;
  Dev->UsbfnIo.FreeTransferBuffer       = Mtu3FreeTransferBuffer;
  Dev->UsbfnIo.StartController          = Mtu3StartController;
  Dev->UsbfnIo.StopController           = Mtu3StopController;
  Dev->UsbfnIo.SetEndpointPolicy        = Mtu3SetEndpointPolicy;
  Dev->UsbfnIo.GetEndpointPolicy        = Mtu3GetEndpointPolicy;

  Status = gBS->CreateEventEx (EVT_NOTIFY_SIGNAL, TPL_CALLBACK,
                              Mtu3ExitBootServices, Dev, &gEfiEventExitBootServicesGuid, &Dev->ExitEvent);
  if (EFI_ERROR (Status)) {
    FreePool (Dev);
    return Status;
  }

  Status = gBS->InstallMultipleProtocolInterfaces (&Dev->Handle,
                                                   &gEfiUsbFunctionIoProtocolGuid, &Dev->UsbfnIo, NULL);
  if (EFI_ERROR (Status)) {
    gBS->CloseEvent (Dev->ExitEvent);
    FreePool (Dev);
    return Status;
  }

  DEBUG ((EFI_D_INFO, "MTU3: USB Function IO protocol installed\n"));
  return EFI_SUCCESS;
}
