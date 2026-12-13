#ifndef _USBFN_MTU3_DXE_H_
#define _USBFN_MTU3_DXE_H_

#include <Protocol/UsbFunctionIo.h>
#include <Library/UsbfnImplLib.h>
#include "Mtu3Registers.h"

#define MTU3_MAX_EP                  16
#define MTU3_MAX_BUFFERS             16
#define MTU3_MESSAGE_COUNT           64
#define MTU3_MAX_TRANSFER            SIZE_128KB
#define MTU3_DMA_CHUNK               0xFE00
#define MTU3_EP0_PACKET              64
#define MTU3_FIFO_SEGMENT            512
#define MTU3_POLL_US                 20000
#define MTU3_SIGNATURE               SIGNATURE_32 ('M', 'T', 'U', '3')
#define MTU3_FROM_IO(This)           CR (This, MTU3_DEV, UsbfnIo, MTU3_SIGNATURE)

// GPD format is four little endian words, 16 byte aligned in DMA memory.
typedef struct {
  UINT32 Info0;
  UINT32 Next;
  UINT32 Buffer;
  UINT32 Info3;
} MTU3_GPD;

typedef struct {
  BOOLEAN Enabled;
  BOOLEAN Stalled;
  BOOLEAN Active;
  BOOLEAN ZeroLengthTermination;
  BOOLEAN ZlpPending;
  UINT16  MaxPacket;
  VOID   *Buffer;
  UINTN   Length;
  UINTN   Actual;
  UINTN   Chunk;
  MTU3_GPD *Gpd;
  UINT8    *Bounce;
} MTU3_ENDPOINT;

typedef struct {
  EFI_USBFN_MESSAGE Message;
  EFI_USBFN_MESSAGE_PAYLOAD Payload;
} MTU3_MESSAGE;

typedef struct {
  VOID  *Buffer;
  UINTN  Pages;
} MTU3_BUFFER;

typedef enum {
  Mtu3Ep0Setup,
  Mtu3Ep0DataIn,
  Mtu3Ep0DataOut,
  Mtu3Ep0TxEnd
} MTU3_EP0_STATE;

typedef struct {
  UINT32 Signature;
  EFI_USBFN_IO_PROTOCOL UsbfnIo;
  EFI_HANDLE Handle;
  EFI_EVENT ExitEvent;
  MTK_USBFN_PLATFORM Platform;
  UINTN Base;
  BOOLEAN Started;
  BOOLEAN Connected;
  BOOLEAN Configured;
  BOOLEAN Gen2;
  BOOLEAN Failed;
  UINT8 NumIn;
  UINT8 NumOut;
  EFI_USB_BUS_SPEED Speed;
  UINT32 TxFifoBase;
  UINT32 RxFifoBase;
  UINT32 TxFifoSize;
  UINT32 RxFifoSize;
  MTU3_EP0_STATE Ep0State;
  BOOLEAN Ep0StatusPending;
  EFI_USB_DEVICE_REQUEST Setup;
  MTU3_ENDPOINT Endpoints[MTU3_MAX_EP][2];
  MTU3_MESSAGE Messages[MTU3_MESSAGE_COUNT];
  UINTN Head;
  UINTN Tail;
  MTU3_BUFFER Buffers[MTU3_MAX_BUFFERS];
} MTU3_DEV;

EFI_STATUS Mtu3CoreInit (MTU3_DEV *Dev);
VOID Mtu3CoreStop (MTU3_DEV *Dev);
VOID Mtu3Poll (MTU3_DEV *Dev);
VOID Mtu3QueueMessage (MTU3_DEV *Dev, EFI_USBFN_MESSAGE Message, EFI_USBFN_MESSAGE_PAYLOAD *Payload);
EFI_STATUS Mtu3EnableEndpoint (MTU3_DEV *Dev, UINT8 Ep, UINT8 Dir, UINT16 Packet);
EFI_STATUS Mtu3Submit (MTU3_DEV *Dev, UINT8 Ep, UINT8 Dir, VOID *Buffer, UINTN Length);
EFI_STATUS Mtu3Cancel (MTU3_DEV *Dev, UINT8 Ep, UINT8 Dir, BOOLEAN Notify);
EFI_STATUS Mtu3SetStall (MTU3_DEV *Dev, UINT8 Ep, UINT8 Dir, BOOLEAN Stall);
VOID *Mtu3AllocateDma (UINTN Size);
VOID Mtu3Complete (MTU3_DEV *Dev, UINT8 Ep, UINT8 Dir, EFI_USBFN_TRANSFER_STATUS Status);
VOID Mtu3Ep0Poll (MTU3_DEV *Dev, UINT32 Interrupts);
VOID Mtu3Ep0Tx (MTU3_DEV *Dev);

#endif
