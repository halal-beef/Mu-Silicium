#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include "UsbfnMtu3Dxe.h"

VOID *
Mtu3AllocateDma (UINTN Size)
{
  EFI_PHYSICAL_ADDRESS Address = MAX_UINT32;
  EFI_STATUS Status;

  // The legacy QMU descriptor has a 32 bit buffer address. Keep both formats
  // below 4 GiB so the extension address fields can remain zero.
  Status = gBS->AllocatePages (AllocateMaxAddress, EfiBootServicesData,
                              EFI_SIZE_TO_PAGES (Size), &Address);
  return EFI_ERROR (Status) ? NULL : (VOID *)(UINTN)Address;
}

VOID
Mtu3QueueMessage (MTU3_DEV *Dev, EFI_USBFN_MESSAGE Message, EFI_USBFN_MESSAGE_PAYLOAD *Payload)
{
  UINTN Next = (Dev->Tail + 1) % MTU3_MESSAGE_COUNT;

  if (Next == Dev->Head) {
    DEBUG ((EFI_D_ERROR, "MTU3: event queue overflow, disconnecting\n"));
    MmioAnd32 (Dev->Base + MTU3_POWER_MANAGEMENT, ~(UINT32)MTU3_SOFT_CONN);
    Dev->Failed = TRUE;
    return;
  }

  Dev->Messages[Dev->Tail].Message = Message;
  ZeroMem (&Dev->Messages[Dev->Tail].Payload, sizeof (*Payload));
  if (Payload != NULL) {
    CopyMem (&Dev->Messages[Dev->Tail].Payload, Payload, sizeof (*Payload));
  }

  Dev->Tail = Next;
}

VOID
Mtu3Complete (MTU3_DEV *Dev, UINT8 Ep, UINT8 Dir, EFI_USBFN_TRANSFER_STATUS Status)
{
  MTU3_ENDPOINT *Endpoint = &Dev->Endpoints[Ep][Dir];
  EFI_USBFN_MESSAGE_PAYLOAD Payload;

  ZeroMem (&Payload, sizeof Payload);
  Payload.utr.BytesTransferred = Endpoint->Actual;
  Payload.utr.TransferStatus   = Status;
  Payload.utr.EndpointIndex    = Ep;
  Payload.utr.Direction        = (EFI_USBFN_ENDPOINT_DIRECTION)Dir;
  Payload.utr.Buffer           = Endpoint->Buffer;

  Endpoint->Active = FALSE;
  Endpoint->Buffer = NULL;
  Mtu3QueueMessage (Dev, Dir ? EfiUsbMsgEndpointStatusChangedTx : EfiUsbMsgEndpointStatusChangedRx, &Payload);
}

STATIC EFI_STATUS
Mtu3Wait (UINTN Address, UINT32 Mask, UINT32 Value)
{
  UINTN Count;

  for (Count = 0; Count < MTU3_POLL_US; Count++) {
    if ((MmioRead32 (Address) & Mask) == Value) {
      return EFI_SUCCESS;
    }

    MicroSecondDelay (1);
  }

  DEBUG ((EFI_D_ERROR, "MTU3: timeout address=%lx value=%x mask=%x expected=%x\n",
          Address, MmioRead32 (Address), Mask, Value));
  return EFI_TIMEOUT;
}

EFI_STATUS
Mtu3Cancel (MTU3_DEV *Dev, UINT8 Ep, UINT8 Dir, BOOLEAN Notify)
{
  MTU3_ENDPOINT *Endpoint = &Dev->Endpoints[Ep][Dir];
  EFI_STATUS Status;
  UINTN Queue;

  if (Ep != 0) {
    Queue = Dev->Base + (Dir ? MTU3_TXQCSR (Ep) : MTU3_RXQCSR (Ep));
    if ((MmioRead32 (Queue) & MTU3_Q_ACTIVE) != 0) {
      MmioWrite32 (Queue, MTU3_Q_STOP);
      Status = Mtu3Wait (Queue, MTU3_Q_ACTIVE, 0);
      if (EFI_ERROR (Status)) {
        Dev->Failed = TRUE;
        return Status;
      }
    }
  }

  if (Endpoint->Active && Notify) {
    Mtu3Complete (Dev, Ep, Dir, UsbTransferStatusAborted);
  } else {
    Endpoint->Active = FALSE;
    Endpoint->Buffer = NULL;
  }

  return EFI_SUCCESS;
}

EFI_STATUS
Mtu3EnableEndpoint (MTU3_DEV *Dev, UINT8 Ep, UINT8 Dir, UINT16 Packet)
{
  MTU3_ENDPOINT *Endpoint = &Dev->Endpoints[Ep][Dir];
  UINTN Csr = Dev->Base + (Dir ? MTU3_TXCSR (Ep) : MTU3_RXCSR (Ep));
  EFI_STATUS Status;

  Status = Mtu3Cancel (Dev, Ep, Dir, TRUE);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Endpoint->Enabled   = TRUE;
  Endpoint->Stalled   = FALSE;
  Endpoint->MaxPacket = Packet;
  if (Ep == 0) {
    return EFI_SUCCESS;
  }

  // One 512 byte slot per endpoint. FIFO address units are 16 bytes;
  // segment size is log2(bytes). No burst/mult/extra slots for USB2 bulk.
  MmioWrite32 (Csr, Packet | MTU3_EP_DMAREQEN);
  MmioWrite32 (Csr + 4, 0);
  MmioWrite32 (Csr + 8, (9U << MTU3_EP_FIFO_SEG_SHIFT) |
               (((Dir ? Dev->TxFifoBase : Dev->RxFifoBase) +
                 (Ep - 1) * MTU3_FIFO_SEGMENT) >> MTU3_EP_FIFO_ADDR_SHIFT));
  return EFI_SUCCESS;
}

EFI_STATUS
Mtu3SetStall (MTU3_DEV *Dev, UINT8 Ep, UINT8 Dir, BOOLEAN Stall)
{
  UINTN Address;
  UINT32 Value;
  UINT32 Reset;

  if (Ep == 0) {
    Address = Dev->Base + MTU3_EP0CSR;
    Value = MmioRead32 (Address) & ~MTU3_EP0_W1C;
    if (Stall) {
      if (Dev->Setup.Length == 0) {
        Value |= MTU3_EP0_SETUPPKTRDY;
      }

      Value |= MTU3_EP0_SENDSTALL;
    } else {
      Value = (Value & ~MTU3_EP0_SENDSTALL) | MTU3_EP0_SENTSTALL;
    }

    MmioWrite32 (Address, Value);
    Dev->Ep0State = Mtu3Ep0Setup;
    Dev->Ep0StatusPending = FALSE;
  } else {
    Address = Dev->Base + (Dir ? MTU3_TXCSR (Ep) : MTU3_RXCSR (Ep));
    Value = MmioRead32 (Address) & ~MTU3_EP_SENTSTALL;
    if (!Dir) {
      Value &= ~MTU3_EP_PKTRDY;
    }

    Value = Stall ? Value | MTU3_EP_SENDSTALL : (Value & ~MTU3_EP_SENDSTALL) | MTU3_EP_SENTSTALL;
    MmioWrite32 (Address, Value);
    if (!Stall) {
      Reset = MTU3_BIT (Ep + (Dir ? 16 : 0));
      MmioOr32 (Dev->Base + MTU3_EP_RST, Reset);
      MmioAnd32 (Dev->Base + MTU3_EP_RST, ~Reset);
    }
  }

  Dev->Endpoints[Ep][Dir].Stalled = Stall;
  return EFI_SUCCESS;
}

STATIC EFI_STATUS
Mtu3StartChunk (MTU3_DEV *Dev, UINT8 Ep, UINT8 Dir)
{
  MTU3_ENDPOINT *Endpoint = &Dev->Endpoints[Ep][Dir];
  MTU3_GPD *Gpd = Endpoint->Gpd;
  UINTN Length = MIN (Endpoint->Length - Endpoint->Actual, MTU3_DMA_CHUNK);
  UINTN Queue;
  UINTN DmaLength;
  EFI_STATUS Status;

  Queue = Dev->Base + (Dir ? MTU3_TXQCSR (Ep) : MTU3_RXQCSR (Ep));
  if ((MmioRead32 (Queue) & MTU3_Q_ACTIVE) != 0) {
    MmioWrite32 (Queue, MTU3_Q_STOP);
    Status = Mtu3Wait (Queue, MTU3_Q_ACTIVE, 0);
    if (EFI_ERROR (Status)) {
      Dev->Failed = TRUE;
      return Status;
    }
  }

  Endpoint->Chunk = Length;
  ZeroMem (Gpd, EFI_PAGE_SIZE);
  Gpd->Next   = (UINT32)(UINTN)(Gpd + 1);
  Gpd->Buffer = (UINT32)(UINTN)Endpoint->Bounce;

  if (Dir) {
    // An explicit zero-length bulk IN uses the FIFO. Older QMU revisions
    // reject a zero-length GPD with a length error (mtu3_qmu.c).
    if (Length == 0) {
      UINTN Csr = Dev->Base + MTU3_TXCSR (Ep);
      Endpoint->ZlpPending = TRUE;
      MmioAnd32 (Csr, ~(UINT32)(MTU3_EP_DMAREQEN | MTU3_EP_SENTSTALL));
      MmioOr32 (Csr, MTU3_EP_PKTRDY);
      return EFI_SUCCESS;
    }

    if (Length != 0) {
      CopyMem (Endpoint->Bounce, (UINT8 *)Endpoint->Buffer + Endpoint->Actual, Length);
    }
    Gpd->Info3 = (UINT32)Length;
    if (Endpoint->ZeroLengthTermination && Length != 0 &&
        Endpoint->Actual + Length == Endpoint->Length && Length % Endpoint->MaxPacket == 0) {
      if (Dev->Gen2) {
        Gpd->Info0 |= MTU3_GPD_ZLP;
      } else {
        Gpd->Info3 |= MTU3_GPD_OLD_ZLP;
      }
    }

    MmioOr32 (Dev->Base + MTU3_QCR1, MTU3_BIT (Ep));
  } else {
    // DMA into a private rounded buffer; never let QMU overrun a caller's
    // short request (for example the 31 byte mass storage command wrapper).
    DmaLength = ALIGN_VALUE (MAX (Length, 1), Endpoint->MaxPacket);
    Gpd->Info0 = (UINT32)DmaLength << (Dev->Gen2 ? MTU3_GPD_RX_LEN_GEN2_SHIFT : MTU3_GPD_RX_LEN_SHIFT);
    MmioAnd32 (Dev->Base + MTU3_QCR3, ~MTU3_BIT (Ep));
    MmioOr32 (Dev->Base + MTU3_QCR3, MTU3_BIT (Ep + 16));
  }

  WriteBackInvalidateDataCacheRange (Endpoint->Bounce, MTU3_DMA_CHUNK);
  Gpd->Info0 |= MTU3_GPD_HWO | MTU3_GPD_IOC;
  WriteBackInvalidateDataCacheRange (Gpd, EFI_PAGE_SIZE);
  MemoryFence ();
  MmioWrite32 (Dev->Base + (Dir ? MTU3_TXQHIAR (Ep) : MTU3_RXQHIAR (Ep)), 0);
  MmioWrite32 (Queue + 4, (UINT32)(UINTN)Gpd);
  MmioWrite32 (Queue, MTU3_Q_START);
  return EFI_SUCCESS;
}

EFI_STATUS
Mtu3Submit (MTU3_DEV *Dev, UINT8 Ep, UINT8 Dir, VOID *Buffer, UINTN Length)
{
  MTU3_ENDPOINT *Endpoint = &Dev->Endpoints[Ep][Dir];
  EFI_STATUS Status;

  if (Endpoint->Active || Endpoint->Stalled) {
    return EFI_NOT_READY;
  }

  if (Ep == 0 && ((Dev->Ep0State != Mtu3Ep0DataIn && Dev->Ep0State != Mtu3Ep0DataOut) ||
                 Dir != ((Dev->Setup.RequestType & USB_ENDPOINT_DIR_IN) != 0))) {
    return EFI_NOT_READY;
  }

  if (Ep != 0) {
    Status = Mtu3Cancel (Dev, Ep, Dir, FALSE);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }

  Endpoint->Buffer = Buffer;
  Endpoint->Length = Length;
  Endpoint->Actual = 0;
  Endpoint->Active = TRUE;
  Endpoint->ZlpPending = FALSE;

  if (Ep == 0) {
    Endpoint->ZlpPending = Dir && Length < Dev->Setup.Length && Length % MTU3_EP0_PACKET == 0;
    if (Dir) {
      Mtu3Ep0Tx (Dev);
    }

    return EFI_SUCCESS;
  }

  Status = Mtu3StartChunk (Dev, Ep, Dir);
  if (EFI_ERROR (Status)) {
    Endpoint->Active = FALSE;
    Endpoint->Buffer = NULL;
  }

  return Status;
}

EFI_STATUS
Mtu3CoreInit (MTU3_DEV *Dev)
{
  UINTN Ippc = Dev->Platform.IppcBase;
  EFI_STATUS Status;
  UINT32 Capability;

  MmioOr32 (Ippc + MTU3_IP_HOST_POWER, MTU3_IP_POWER_DOWN);
  MmioAnd32 (Ippc + MTU3_IP_DEV_POWER, ~MTU3_IP_POWER_DOWN);
  MmioOr32 (Ippc + MTU3_IP_U3_PORT, MTU3_PORT_DISABLE | MTU3_PORT_POWER_DOWN);
  MmioAndThenOr32 (Ippc + MTU3_IP_U2_PORT,
                   ~(UINT32)(MTU3_PORT_DISABLE | MTU3_PORT_POWER_DOWN | MTU3_PORT_HOST | MTU3_PORT_VBUS_VALID),
                   MTU3_PORT_FORCE_IDDIG | MTU3_PORT_IDDIG);

  Status = Mtu3Wait (Ippc + MTU3_IP_STATUS1, MTU3_IP_CLOCK_READY, MTU3_IP_CLOCK_READY);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = Mtu3Wait (Ippc + MTU3_IP_STATUS2, MTU3_IP_U2_READY, MTU3_IP_U2_READY);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  MmioOr32 (Ippc + MTU3_IP_DEV_RESET, BIT0);
  MicroSecondDelay (1);
  MmioAnd32 (Ippc + MTU3_IP_DEV_RESET, ~BIT0);

  Dev->Gen2 = (MmioRead32 (Ippc + MTU3_IP_VERSION) >> 16) >= MTU3_GEN2_VERSION;
  Capability = MmioRead32 (Dev->Base + MTU3_CAP_EPINFO);
  Dev->NumIn  = (UINT8)MIN ((Capability & 0x1F), MTU3_MAX_EP - 1);
  Dev->NumOut = (UINT8)MIN (((Capability >> 8) & 0x1F), MTU3_MAX_EP - 1);
  Dev->TxFifoSize = MmioRead32 (Dev->Base + MTU3_CAP_TXFIFO);
  Dev->RxFifoSize = MmioRead32 (Dev->Base + MTU3_CAP_RXFIFO);
  Dev->TxFifoBase = 0;
  Dev->RxFifoBase = 0;
  if ((MmioRead32 (Ippc + MTU3_IP_DEV_CAP) & 0xFF) == 0) {
    Dev->TxFifoBase = MTU3_EP0_PACKET;
    Dev->TxFifoSize = (Dev->TxFifoSize / MTU3_FIFO_SEGMENT / 2) * MTU3_FIFO_SEGMENT;
    Dev->RxFifoBase = Dev->TxFifoBase + Dev->TxFifoSize;
    Dev->RxFifoSize = Dev->TxFifoSize;
  }

  if (Dev->NumIn == 0 || Dev->NumOut == 0 || Dev->TxFifoSize < MTU3_FIFO_SEGMENT || Dev->RxFifoSize < MTU3_FIFO_SEGMENT) {
    return EFI_DEVICE_ERROR;
  }

  MmioWrite32 (Dev->Base + MTU3_LV1IECR, MAX_UINT32);
  MmioWrite32 (Dev->Base + MTU3_EPIECR, MAX_UINT32);
  MmioWrite32 (Dev->Base + MTU3_COMMON_INTR_ENABLE, 0);
  MmioWrite32 (Dev->Base + MTU3_LINK_INTR_ENABLE, 0);
  MmioWrite32 (Dev->Base + MTU3_EPISR, MAX_UINT32);
  MmioWrite32 (Dev->Base + MTU3_COMMON_INTR, MAX_UINT32);
  MmioWrite32 (Dev->Base + MTU3_LINK_INTR, MAX_UINT32);
  MmioWrite32 (Dev->Base + MTU3_QISAR0, MAX_UINT32);
  MmioWrite32 (Dev->Base + MTU3_QISAR1, MAX_UINT32);
  MmioWrite32 (Dev->Base + MTU3_QCR0, 0); // GPD checksum disabled, as in Linux.
  MmioWrite32 (Dev->Base + MTU3_QFCR, Dev->Gen2 ? MAX_UINT32 : 0);
  MmioWrite32 (Dev->Base + MTU3_DEVICE_CONF, 0);
  MmioAnd32 (Dev->Base + MTU3_USB3_CONFIG, ~BIT0);
  MmioAnd32 (Dev->Base + MTU3_USB2_TEST_MODE, ~(UINT32)(MTU3_FORCE_FS | MTU3_FORCE_HS));
  MmioAnd32 (Dev->Base + MTU3_LINK_RESET_INFO, ~(0xFU << 16));
  MmioWrite32 (Dev->Base + MTU3_POWER_MANAGEMENT, MTU3_HS_ENABLE);
  MmioOr32 (Dev->Base + MTU3_MISC_CTRL, MTU3_VBUS_FORCE | MTU3_VBUS_ON);
  MmioWrite32 (Dev->Base + MTU3_EP0CSR, MTU3_EP0_PACKET);
  // Endpoint status must be latched for polling; CPU interrupt delivery stays
  // masked at level 1. No GIC handler is installed.
  MmioWrite32 (Dev->Base + MTU3_EPIESR, MTU3_EP0_INTR | MTU3_SETUPEND_INTR);
  MmioWrite32 (Dev->Base + MTU3_COMMON_INTR_ENABLE,
               MTU3_INTR_RESET | MTU3_INTR_CONNECT | MTU3_INTR_DISCONNECT |
               MTU3_INTR_SUSPEND | MTU3_INTR_RESUME | MTU3_INTR_LPM_RESUME);
  MmioWrite32 (Dev->Base + MTU3_LINK_INTR_ENABLE, BIT0);
  Dev->Ep0State = Mtu3Ep0Setup;
  Dev->Speed = UsbBusSpeedUnknown;
  Dev->Failed = FALSE;
  DEBUG ((EFI_D_INFO, "MTU3: MAC=%lx IPPC=%lx gen2=%u endpoints in=%u out=%u FIFO=%u/%u\n",
          Dev->Base, Ippc, Dev->Gen2, Dev->NumIn, Dev->NumOut, Dev->TxFifoSize, Dev->RxFifoSize));
  return EFI_SUCCESS;
}

VOID
Mtu3CoreStop (MTU3_DEV *Dev)
{
  UINTN Ippc = Dev->Platform.IppcBase;
  UINTN Ep, Dir;

  MmioAnd32 (Dev->Base + MTU3_POWER_MANAGEMENT, ~(UINT32)MTU3_SOFT_CONN);
  for (Ep = 0; Ep < MTU3_MAX_EP; Ep++) {
    for (Dir = 0; Dir < 2; Dir++) {
      if (Ep <= (Dir ? Dev->NumIn : Dev->NumOut)) {
        Mtu3Cancel (Dev, (UINT8)Ep, (UINT8)Dir, FALSE);
      }

      Dev->Endpoints[Ep][Dir].Enabled = FALSE;
    }
  }

  // Reset also quiesces a QMU which did not acknowledge STOP.
  MmioOr32 (Ippc + MTU3_IP_DEV_RESET, BIT0);
  MicroSecondDelay (1);
  MmioAnd32 (Ippc + MTU3_IP_DEV_RESET, ~BIT0);
  MmioOr32 (Ippc + MTU3_IP_U2_PORT, MTU3_PORT_DISABLE | MTU3_PORT_POWER_DOWN);
  MmioOr32 (Ippc + MTU3_IP_DEV_POWER, MTU3_IP_POWER_DOWN);
  Dev->Configured = FALSE;
  Dev->Connected = FALSE;
}

VOID
Mtu3Poll (MTU3_DEV *Dev)
{
  UINT32 Interrupts, EpInterrupts, Errors, TxErrors, RxErrors, RxZlpErrors;
  UINT32 RawSpeed;
  UINTN Ep, Dir, Actual;
  MTU3_ENDPOINT *Endpoint;
  EFI_USBFN_MESSAGE_PAYLOAD Payload;
  EFI_USB_BUS_SPEED Speed;

  Interrupts = MmioRead32 (Dev->Base + MTU3_COMMON_INTR);
  MmioWrite32 (Dev->Base + MTU3_COMMON_INTR, Interrupts);
  if ((Interrupts & (MTU3_INTR_RESET | MTU3_INTR_DISCONNECT)) != 0) {
    for (Ep = 0; Ep < MTU3_MAX_EP; Ep++) {
      for (Dir = 0; Dir < 2; Dir++) {
        if (Ep <= (Dir ? Dev->NumIn : Dev->NumOut)) {
          if (EFI_ERROR (Mtu3Cancel (Dev, (UINT8)Ep, (UINT8)Dir, TRUE))) {
            return;
          }

          Dev->Endpoints[Ep][Dir].Stalled = FALSE;
        }
      }
    }

    Dev->Ep0State = Mtu3Ep0Setup;
    Dev->Ep0StatusPending = FALSE;
    MmioAnd32 (Dev->Base + MTU3_DEVICE_CONF, ~MTU3_DEV_ADDR_MASK);
    Mtu3QueueMessage (Dev, (Interrupts & MTU3_INTR_RESET) ? EfiUsbMsgBusEventReset : EfiUsbMsgBusEventDetach, NULL);
    if ((Interrupts & MTU3_INTR_DISCONNECT) != 0) {
      Dev->Connected = FALSE;
      Dev->Speed = UsbBusSpeedUnknown;
    }
  }

  RawSpeed = MmioRead32 (Dev->Base + MTU3_DEVICE_CONF) & MTU3_SPEED_MASK;
  Speed = RawSpeed == MTU3_SPEED_HIGH ? UsbBusSpeedHigh :
          (RawSpeed == MTU3_SPEED_FULL ? UsbBusSpeedFull : UsbBusSpeedUnknown);
  if (Speed != UsbBusSpeedUnknown && (Interrupts & MTU3_INTR_DISCONNECT) == 0) {
    if (!Dev->Connected) {
      Dev->Connected = TRUE;
      Mtu3QueueMessage (Dev, EfiUsbMsgBusEventAttach, NULL);
    }

    if (Speed != Dev->Speed || (Interrupts & MTU3_INTR_RESET) != 0) {
      Dev->Speed = Speed;
      ZeroMem (&Payload, sizeof Payload);
      Payload.ubs = Speed;
      Mtu3QueueMessage (Dev, EfiUsbMsgBusEventSpeed, &Payload);
      // FIFO segmentation stays 512 bytes; only max packet changes on FS.
      for (Ep = 1; Ep < MTU3_MAX_EP; Ep++) {
        for (Dir = 0; Dir < 2; Dir++) {
          Endpoint = &Dev->Endpoints[Ep][Dir];
          if (Endpoint->Enabled) {
            Endpoint->MaxPacket = Speed == UsbBusSpeedHigh ? 512 : 64;
            MmioAndThenOr32 (Dev->Base + (Dir ? MTU3_TXCSR (Ep) : MTU3_RXCSR (Ep)),
                             ~MTU3_EP_MAX_PACKET_MASK, Endpoint->MaxPacket);
          }
        }
      }

      DEBUG ((EFI_D_INFO, "MTU3: bus speed=%u reset=%u\n", Speed, (Interrupts & MTU3_INTR_RESET) != 0));
    }
  }

  if ((Interrupts & MTU3_INTR_SUSPEND) != 0) {
    Mtu3QueueMessage (Dev, EfiUsbMsgBusEventSuspend, NULL);
  }

  if ((Interrupts & (MTU3_INTR_RESUME | MTU3_INTR_LPM_RESUME)) != 0) {
    Mtu3QueueMessage (Dev, EfiUsbMsgBusEventResume, NULL);
  }

  MmioWrite32 (Dev->Base + MTU3_LINK_INTR, MmioRead32 (Dev->Base + MTU3_LINK_INTR));
  EpInterrupts = MmioRead32 (Dev->Base + MTU3_EPISR);
  MmioWrite32 (Dev->Base + MTU3_EPISR, EpInterrupts);
  Mtu3Ep0Poll (Dev, EpInterrupts);

  Errors = MmioRead32 (Dev->Base + MTU3_QISAR1);
  TxErrors = MmioRead32 (Dev->Base + MTU3_TQERRIR0);
  RxErrors = MmioRead32 (Dev->Base + MTU3_RQERRIR0);
  RxZlpErrors = MmioRead32 (Dev->Base + MTU3_RQERRIR1);
  MmioWrite32 (Dev->Base + MTU3_TQERRIR0, TxErrors);
  MmioWrite32 (Dev->Base + MTU3_RQERRIR0, RxErrors);
  MmioWrite32 (Dev->Base + MTU3_RQERRIR1, RxZlpErrors);
  MmioWrite32 (Dev->Base + MTU3_QISAR1, Errors);
  MmioWrite32 (Dev->Base + MTU3_QISAR0, MmioRead32 (Dev->Base + MTU3_QISAR0));

  for (Ep = 1; Ep < MTU3_MAX_EP; Ep++) {
    for (Dir = 0; Dir < 2; Dir++) {
      Endpoint = &Dev->Endpoints[Ep][Dir];
      if (!Endpoint->Active) {
        continue;
      }

      if (((Dir ? TxErrors : RxErrors) & (MTU3_BIT (Ep) | MTU3_BIT (Ep + 16))) != 0 ||
          (!Dir && (RxZlpErrors & MTU3_BIT (Ep + 16)) != 0)) {
        DEBUG ((EFI_D_ERROR, "MTU3: QMU error ep=%u dir=%u summary=%x tx=%x rx=%x zlp=%x\n",
                Ep, Dir, Errors, TxErrors, RxErrors, RxZlpErrors));
        Mtu3Cancel (Dev, (UINT8)Ep, (UINT8)Dir, TRUE);
        continue;
      }

      if (Dir && Endpoint->ZlpPending) {
        UINTN Csr = Dev->Base + MTU3_TXCSR (Ep);
        if ((MmioRead32 (Csr) & MTU3_EP_PKTRDY) == 0) {
          Endpoint->ZlpPending = FALSE;
          MmioOr32 (Csr, MTU3_EP_DMAREQEN);
          Mtu3Complete (Dev, (UINT8)Ep, (UINT8)Dir, UsbTransferStatusComplete);
        }

        continue;
      }

      InvalidateDataCacheRange (Endpoint->Gpd, EFI_PAGE_SIZE);
      if ((Endpoint->Gpd->Info0 & MTU3_GPD_HWO) != 0) {
        continue;
      }

      // Ownership can clear before QMU advances its current descriptor. As
      // in Linux qmu_done_tx/rx(), retire only after both conditions hold.
      // The next submission stops and reuses this descriptor and bounce buffer.
      if (MmioRead32 (Dev->Base + (Dir ? MTU3_TXQCPR (Ep) : MTU3_RXQCPR (Ep))) !=
          (UINT32)(UINTN)(Endpoint->Gpd + 1)) {
        continue;
      }

      Actual = Endpoint->Gpd->Info3 & (Dev->Gen2 ? MTU3_GPD_GEN2_LEN_MASK : MTU3_GPD_OLD_LEN_MASK);
      if (Actual > Endpoint->Chunk) {
        DEBUG ((EFI_D_ERROR, "MTU3: oversized completion ep=%u length=%u expected=%u\n", Ep, Actual, Endpoint->Chunk));
        Mtu3Cancel (Dev, (UINT8)Ep, (UINT8)Dir, TRUE);
        continue;
      }

      if (!Dir && Actual != 0) {
        InvalidateDataCacheRange (Endpoint->Bounce, MTU3_DMA_CHUNK);
        CopyMem ((UINT8 *)Endpoint->Buffer + Endpoint->Actual, Endpoint->Bounce, Actual);
      }

      Endpoint->Actual += Actual;
      if (Endpoint->Actual < Endpoint->Length && Actual == Endpoint->Chunk) {
        if (EFI_ERROR (Mtu3StartChunk (Dev, (UINT8)Ep, (UINT8)Dir))) {
          Mtu3Complete (Dev, (UINT8)Ep, (UINT8)Dir, UsbTransferStatusAborted);
        }

        continue;
      }

      Mtu3Complete (Dev, (UINT8)Ep, (UINT8)Dir, UsbTransferStatusComplete);
    }
  }
}
