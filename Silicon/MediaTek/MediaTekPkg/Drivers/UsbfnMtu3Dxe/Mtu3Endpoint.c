#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>

#include "UsbfnMtu3Dxe.h"

STATIC VOID
Mtu3ReadFifo (MTU3_DEV *Dev, VOID *Buffer, UINTN Length)
{
  UINT8 *Bytes = Buffer;
  UINT32 Value;
  UINTN Count;

  while (Length != 0) {
    Value = MmioRead32 (Dev->Base + MTU3_FIFO0);
    Count = MIN (Length, sizeof Value);
    CopyMem (Bytes, &Value, Count);
    Bytes += Count;
    Length -= Count;
  }
}

STATIC VOID
Mtu3WriteFifo (MTU3_DEV *Dev, CONST VOID *Buffer, UINTN Length)
{
  CONST UINT8 *Bytes = Buffer;

  while (Length >= sizeof (UINT32)) {
    MmioWrite32 (Dev->Base + MTU3_FIFO0, ReadUnaligned32 ((CONST UINT32 *)Bytes));
    Bytes += sizeof (UINT32);
    Length -= sizeof (UINT32);
  }

  if ((Length & 2) != 0) {
    MmioWrite16 (Dev->Base + MTU3_FIFO0, ReadUnaligned16 ((CONST UINT16 *)Bytes));
    Bytes += sizeof (UINT16);
  }

  if ((Length & 1) != 0) {
    MmioWrite8 (Dev->Base + MTU3_FIFO0, *Bytes);
  }
}

VOID
Mtu3Ep0Tx (MTU3_DEV *Dev)
{
  MTU3_ENDPOINT *Endpoint = &Dev->Endpoints[0][1];
  UINTN Count;
  UINT32 Csr;

  if (!Endpoint->Active) {
    return;
  }

  Count = MIN (Endpoint->Length - Endpoint->Actual, MTU3_EP0_PACKET);
  if (Count != 0) {
    Mtu3WriteFifo (Dev, (UINT8 *)Endpoint->Buffer + Endpoint->Actual, Count);
  }

  Endpoint->Actual += Count;
  if (Count < MTU3_EP0_PACKET ||
      (Endpoint->Actual == Endpoint->Length && !Endpoint->ZlpPending)) {
    Dev->Ep0State = Mtu3Ep0TxEnd;
  }

  Csr = MmioRead32 (Dev->Base + MTU3_EP0CSR) & ~MTU3_EP0_W1C;
  MmioWrite32 (Dev->Base + MTU3_EP0CSR, Csr | MTU3_EP0_TXPKTRDY);
}

STATIC VOID
Mtu3HandleSetup (MTU3_DEV *Dev)
{
  UINT32 Csr;
  EFI_USBFN_MESSAGE_PAYLOAD Payload;

  if (MmioRead32 (Dev->Base + MTU3_RXCOUNT0) != sizeof Dev->Setup) {
    Mtu3SetStall (Dev, 0, 0, TRUE);
    return;
  }

  Mtu3Cancel (Dev, 0, 0, TRUE);
  Mtu3Cancel (Dev, 0, 1, TRUE);
  Dev->Ep0StatusPending = FALSE;
  Dev->Endpoints[0][0].Stalled = FALSE;
  Dev->Endpoints[0][1].Stalled = FALSE;
  Mtu3ReadFifo (Dev, &Dev->Setup, sizeof Dev->Setup);
  Csr = MmioRead32 (Dev->Base + MTU3_EP0CSR) & ~MTU3_EP0_W1C;

  DEBUG ((EFI_D_INFO, "MTU3: setup %02x/%02x value=%04x index=%04x length=%u\n",
          Dev->Setup.RequestType, Dev->Setup.Request, Dev->Setup.Value,
          Dev->Setup.Index, Dev->Setup.Length));

  // Function clients do not receive SET_ADDRESS. MTU3 accepts the address
  // before DATAEND, as in the kernel's ep0_set_address(). The status handshake
  // remains at the old address in hardware.
  if (Dev->Setup.RequestType == 0 && Dev->Setup.Request == USB_REQ_SET_ADDRESS) {
    if (Dev->Setup.Value > 127 || Dev->Setup.Index != 0 || Dev->Setup.Length != 0) {
      Mtu3SetStall (Dev, 0, 0, TRUE);
      return;
    }

    MmioAndThenOr32 (Dev->Base + MTU3_DEVICE_CONF, ~MTU3_DEV_ADDR_MASK,
                     (UINT32)Dev->Setup.Value << MTU3_DEV_ADDR_SHIFT);
    MmioWrite32 (Dev->Base + MTU3_EP0CSR, Csr | MTU3_EP0_SETUPPKTRDY | MTU3_EP0_DATAEND);
    Dev->Ep0State = Mtu3Ep0Setup;
    return;
  }

  if (Dev->Setup.Length != 0) {
    if ((Dev->Setup.RequestType & USB_ENDPOINT_DIR_IN) != 0) {
      Csr |= MTU3_EP0_DPHTX;
      Dev->Ep0State = Mtu3Ep0DataIn;
    } else {
      Csr &= ~MTU3_EP0_DPHTX;
      Dev->Ep0State = Mtu3Ep0DataOut;
    }

    MmioWrite32 (Dev->Base + MTU3_EP0CSR, Csr | MTU3_EP0_SETUPPKTRDY);
  }

  // For requests without a data stage, leave SETUPPKTRDY pending until the
  // caller has consumed the setup event and had an opportunity to stall.
  Dev->Ep0StatusPending = Dev->Setup.Length == 0;
  ZeroMem (&Payload, sizeof Payload);
  CopyMem (&Payload.udr, &Dev->Setup, sizeof Dev->Setup);
  Mtu3QueueMessage (Dev, EfiUsbMsgSetupPacket, &Payload);
}

VOID
Mtu3Ep0Poll (MTU3_DEV *Dev, UINT32 Interrupts)
{
  UINT32 Csr;
  UINTN Count;
  MTU3_ENDPOINT *Endpoint;
  UINT8 Packet[MTU3_EP0_PACKET];

  Csr = MmioRead32 (Dev->Base + MTU3_EP0CSR);
  if ((Interrupts & MTU3_SETUPEND_INTR) != 0) {
    Mtu3Cancel (Dev, 0, 0, TRUE);
    Mtu3Cancel (Dev, 0, 1, TRUE);
    Dev->Ep0State = Mtu3Ep0Setup;
  }

  if ((Csr & MTU3_EP0_SENTSTALL) != 0) {
    Mtu3SetStall (Dev, 0, 0, FALSE);
    Csr = MmioRead32 (Dev->Base + MTU3_EP0CSR);
  }

  switch (Dev->Ep0State) {
    case Mtu3Ep0Setup:
      if ((Csr & MTU3_EP0_SETUPPKTRDY) != 0) {
        Mtu3HandleSetup (Dev);
      }
      break;

    case Mtu3Ep0DataIn:
      if ((Interrupts & MTU3_EP0_INTR) != 0 && (Csr & MTU3_EP0_TXPKTRDY) == 0) {
        Mtu3Ep0Tx (Dev);
      }
      break;

    case Mtu3Ep0TxEnd:
      if ((Interrupts & MTU3_EP0_INTR) != 0 && (Csr & MTU3_EP0_TXPKTRDY) == 0) {
        MmioWrite32 (Dev->Base + MTU3_EP0CSR, (Csr & ~MTU3_EP0_W1C) | MTU3_EP0_DATAEND);
        Dev->Ep0State = Mtu3Ep0Setup;
        Mtu3Complete (Dev, 0, 1, UsbTransferStatusComplete);
      }
      break;

    case Mtu3Ep0DataOut:
      Endpoint = &Dev->Endpoints[0][0];
      if ((Csr & MTU3_EP0_RXPKTRDY) == 0 || !Endpoint->Active) {
        break;
      }

      Count = MmioRead32 (Dev->Base + MTU3_RXCOUNT0);
      if (Count > sizeof Packet || Count > Endpoint->Length - Endpoint->Actual) {
        Mtu3Cancel (Dev, 0, 0, TRUE);
        Mtu3SetStall (Dev, 0, 0, TRUE);
        break;
      }

      Mtu3ReadFifo (Dev, Packet, Count);
      if (Count != 0) {
        CopyMem ((UINT8 *)Endpoint->Buffer + Endpoint->Actual, Packet, Count);
      }

      Endpoint->Actual += Count;
      Csr = (Csr & ~MTU3_EP0_W1C) | MTU3_EP0_RXPKTRDY;
      if (Count < MTU3_EP0_PACKET || Endpoint->Actual == Endpoint->Length) {
        Csr |= MTU3_EP0_DATAEND;
        Dev->Ep0State = Mtu3Ep0Setup;
        MmioWrite32 (Dev->Base + MTU3_EP0CSR, Csr);
        Mtu3Complete (Dev, 0, 0, UsbTransferStatusComplete);
      } else {
        MmioWrite32 (Dev->Base + MTU3_EP0CSR, Csr);
      }
      break;
  }
}
