#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <assert.h>
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>

#include "UsbfnMtu3Dxe.h"

// Include protocol wrappers so the public stall setter is exercised too.
#include "UsbfnMtu3Dxe.c"

static UINT32 Registers[0x4000 / 4];
static UINT8 Fifo[128];
static UINTN FifoRead, FifoWrite;
EFI_BOOT_SERVICES *gBS;

VOID EFIAPI DebugPrint (UINTN Level, CONST CHAR8 *Format, ...) {}
VOID EFIAPI DebugAssert (CONST CHAR8 *File, UINTN Line, CONST CHAR8 *Text) { abort (); }
BOOLEAN EFIAPI DebugAssertEnabled (VOID) { return TRUE; }
BOOLEAN EFIAPI DebugPrintEnabled (VOID) { return FALSE; }
BOOLEAN EFIAPI DebugPrintLevelEnabled (CONST UINTN Level) { return FALSE; }
VOID *EFIAPI ZeroMem (VOID *Buffer, UINTN Size) { return memset (Buffer, 0, Size); }
VOID *EFIAPI CopyMem (VOID *Dst, CONST VOID *Src, UINTN Size) { return memcpy (Dst, Src, Size); }
UINT16 EFIAPI ReadUnaligned16 (CONST VOID *P) { UINT16 V; memcpy (&V, P, 2); return V; }
UINT32 EFIAPI ReadUnaligned32 (CONST VOID *P) { UINT32 V; memcpy (&V, P, 4); return V; }
VOID EFIAPI MemoryFence (VOID) {}
UINTN EFIAPI MicroSecondDelay (UINTN Delay) { return Delay; }
VOID *EFIAPI WriteBackInvalidateDataCacheRange (VOID *Address, UINTN Length) { return Address; }
VOID *EFIAPI InvalidateDataCacheRange (VOID *Address, UINTN Length) { return Address; }
UINT32 EFIAPI MmioRead32 (UINTN Address)
{
  UINT32 Value;
  assert (Address < sizeof Registers);
  if (Address == MTU3_FIFO0) {
    memcpy (&Value, Fifo + FifoRead, 4); FifoRead += 4; return Value;
  }
  return Registers[Address / 4];
}
UINT32 EFIAPI MmioWrite32 (UINTN Address, UINT32 Value)
{
  assert (Address < sizeof Registers);
  if (Address == MTU3_FIFO0) {
    memcpy (Fifo + FifoWrite, &Value, 4); FifoWrite += 4;
  } else if (Address == MTU3_EP0CSR) {
    UINT32 Old = Registers[Address / 4];
    Registers[Address / 4] = (Value & ~MTU3_EP0_W1C) | (Old & MTU3_EP0_W1C & ~Value);
  } else if (Address == MTU3_COMMON_INTR || Address == MTU3_EPISR ||
             Address == MTU3_LINK_INTR || Address == MTU3_QISAR0 || Address == MTU3_QISAR1 ||
             Address == MTU3_TQERRIR0 || Address == MTU3_RQERRIR0 || Address == MTU3_RQERRIR1) {
    Registers[Address / 4] &= ~Value;
  } else {
    // The fake queue immediately acknowledges STOP. Completion is injected.
    Registers[Address / 4] = Value == MTU3_Q_STOP ? 0 : Value;
  }
  return Value;
}
UINT32 EFIAPI MmioAnd32 (UINTN A, UINT32 V) { return MmioWrite32 (A, MmioRead32 (A) & V); }
UINT32 EFIAPI MmioOr32 (UINTN A, UINT32 V) { return MmioWrite32 (A, MmioRead32 (A) | V); }
UINT32 EFIAPI MmioAndThenOr32 (UINTN A, UINT32 M, UINT32 V) { return MmioWrite32 (A, (MmioRead32 (A) & M) | V); }
UINT16 EFIAPI MmioWrite16 (UINTN A, UINT16 V) { assert(A==MTU3_FIFO0); memcpy(Fifo+FifoWrite,&V,2); FifoWrite+=2; return V; }
UINT8 EFIAPI MmioWrite8 (UINTN A, UINT8 V) { assert(A==MTU3_FIFO0); Fifo[FifoWrite++]=V; return V; }

static void Reset (MTU3_DEV *Dev)
{
  memset (Dev, 0, sizeof *Dev);
  memset (Registers, 0, sizeof Registers);
  memset (Fifo, 0, sizeof Fifo);
  FifoRead = FifoWrite = 0;
  Dev->NumIn = Dev->NumOut = 1;
  Dev->Ep0State = Mtu3Ep0Setup;
}

static void CompleteChunk (MTU3_DEV *Dev, UINT8 Dir, UINTN Actual)
{
  MTU3_ENDPOINT *Ep = &Dev->Endpoints[1][Dir];
  Ep->Gpd->Info0 &= ~MTU3_GPD_HWO;
  Ep->Gpd->Info3 = (UINT32)Actual;
  Registers[(Dir ? MTU3_TXQCPR (1) : MTU3_RXQCPR (1)) / 4] = (UINT32)(UINTN)(Ep->Gpd + 1);
  Mtu3Poll (Dev);
}

int main (void)
{
  MTU3_DEV Dev;
  MTU3_GPD *Gpd = mmap (NULL, EFI_PAGE_SIZE, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT, -1, 0);
  UINT8 *Bounce = mmap (NULL, MTU3_DMA_CHUNK, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT, -1, 0);
  UINT8 *Buffer = malloc (MTU3_MAX_TRANSFER);
  UINT8 Guard[33];
  UINTN Remaining;
  MTU3_ENDPOINT *Ep;
  EFI_USB_DEVICE_REQUEST Setup = { 0x80, USB_REQ_GET_DESCRIPTOR, 0x100, 0, 64 };
  assert (Gpd != MAP_FAILED && Bounce != MAP_FAILED && Buffer != NULL);

  // Both QMU formats must segment a 128 KiB caller request, completing once.
  for (unsigned Gen2=0; Gen2<2; Gen2++) {
    Reset (&Dev); Dev.Gen2 = Gen2;
    Ep = &Dev.Endpoints[1][1]; Ep->Gpd=Gpd; Ep->Bounce=Bounce; Ep->MaxPacket=512;
    memset (Buffer, 0xA5, MTU3_MAX_TRANSFER);
    assert (Mtu3Submit (&Dev,1,1,Buffer,MTU3_MAX_TRANSFER)==EFI_SUCCESS);
    assert (Ep->Chunk==MTU3_DMA_CHUNK && Gpd->Info3==MTU3_DMA_CHUNK);
    assert (Gpd->Next==(UINT32)(UINTN)(Gpd+1) && (Gpd+1)->Info0==0);
    assert (Mtu3Submit (&Dev,1,1,Buffer,1)==EFI_NOT_READY);
    // Ownership alone is insufficient while QMU still references this GPD.
    Gpd->Info0 &= ~MTU3_GPD_HWO;
    Registers[MTU3_TXQCPR(1)/4] = (UINT32)(UINTN)Gpd;
    Mtu3Poll (&Dev);
    assert (Ep->Active && Ep->Actual==0 && Dev.Tail==0);
    Remaining=MTU3_MAX_TRANSFER;
    while (Remaining) {
      UINTN Count=MIN(Remaining,MTU3_DMA_CHUNK);
      CompleteChunk (&Dev,1,Count); Remaining-=Count;
      assert (Ep->Active==(Remaining!=0));
    }
    assert (Dev.Tail==1 && Dev.Messages[0].Payload.utr.BytesTransferred==MTU3_MAX_TRANSFER);

    // A rounded 512 byte RX DMA allocation must copy only a 31 byte CBW.
    Reset (&Dev); Dev.Gen2=Gen2;
    Ep=&Dev.Endpoints[1][0]; Ep->Gpd=Gpd; Ep->Bounce=Bounce; Ep->MaxPacket=512;
    memset (Guard,0xCC,sizeof Guard); memset(Bounce,0x5A,512);
    assert (Mtu3Submit(&Dev,1,0,Guard+1,31)==EFI_SUCCESS);
    assert ((Gpd->Info0 >> (Gen2 ? 12 : 16))==512);
    CompleteChunk(&Dev,0,31);
    assert (Guard[0]==0xCC && Guard[32]==0xCC && Guard[1]==0x5A);
    assert (Dev.Messages[0].Payload.utr.BytesTransferred==31);

    // Oversized host data is aborted without copying beyond the request.
    Reset (&Dev); Dev.Gen2=Gen2;
    Ep=&Dev.Endpoints[1][0]; Ep->Gpd=Gpd; Ep->Bounce=Bounce; Ep->MaxPacket=512;
    memset(Guard,0xCC,sizeof Guard);
    assert(Mtu3Submit(&Dev,1,0,Guard+1,31)==EFI_SUCCESS);
    CompleteChunk(&Dev,0,512);
    assert(Guard[1]==0xCC && !Ep->Active);
    assert(Dev.Messages[0].Payload.utr.TransferStatus==UsbTransferStatusAborted);
  }

  // SETUP is forwarded, data completes after the TX handshake, then DATAEND.
  Reset (&Dev); memcpy(Fifo,&Setup,8);
  Registers[MTU3_RXCOUNT0/4]=8; Registers[MTU3_EP0CSR/4]=MTU3_EP0_SETUPPKTRDY;
  Mtu3Ep0Poll(&Dev,MTU3_EP0_INTR);
  assert(Dev.Tail==1 && Dev.Messages[0].Message==EfiUsbMsgSetupPacket);
  assert(Dev.Ep0State==Mtu3Ep0DataIn);
  assert(Mtu3Submit(&Dev,0,1,Buffer,18)==EFI_SUCCESS);
  assert(Dev.Ep0State==Mtu3Ep0TxEnd && Dev.Endpoints[0][1].Active);
  Registers[MTU3_EP0CSR/4]&=~MTU3_EP0_TXPKTRDY;
  Mtu3Ep0Poll(&Dev,MTU3_EP0_INTR);
  assert(Dev.Ep0State==Mtu3Ep0Setup && !Dev.Endpoints[0][1].Active);

  // A response exactly one packet long but shorter than wLength needs a ZLP.
  Reset(&Dev); Dev.Setup.Length=128; Dev.Setup.RequestType=0x80; Dev.Ep0State=Mtu3Ep0DataIn;
  assert(Mtu3Submit(&Dev,0,1,Buffer,64)==EFI_SUCCESS);
  assert(Dev.Ep0State==Mtu3Ep0DataIn);
  Registers[MTU3_EP0CSR/4]&=~MTU3_EP0_TXPKTRDY;
  Mtu3Ep0Poll(&Dev,MTU3_EP0_INTR);
  assert(Dev.Ep0State==Mtu3Ep0TxEnd && Dev.Endpoints[0][1].Actual==64);

  // SET_ADDRESS is absorbed and does not become a client setup message.
  Reset(&Dev); Setup.RequestType=0; Setup.Request=USB_REQ_SET_ADDRESS; Setup.Value=7; Setup.Length=0;
  memcpy(Fifo,&Setup,8); Registers[MTU3_RXCOUNT0/4]=8;
  Registers[MTU3_EP0CSR/4]=MTU3_EP0_SETUPPKTRDY;
  Mtu3Ep0Poll(&Dev,MTU3_EP0_INTR);
  assert(Dev.Tail==0 && (Registers[MTU3_DEVICE_CONF/4]>>24)==7);
  assert((Registers[MTU3_EP0CSR/4]&MTU3_EP0_DATAEND)!=0);

  // No-data requests are forwarded before the protocol wrapper acknowledges.
  Reset(&Dev); Setup.Request=USB_REQ_SET_CONFIG; Setup.Value=1;
  memcpy(Fifo,&Setup,8); Registers[MTU3_RXCOUNT0/4]=8;
  Registers[MTU3_EP0CSR/4]=MTU3_EP0_SETUPPKTRDY;
  Mtu3Ep0Poll(&Dev,MTU3_EP0_INTR);
  assert(Dev.Tail==1 && Dev.Ep0StatusPending);
  assert((Registers[MTU3_EP0CSR/4]&MTU3_EP0_DATAEND)==0);
  Mtu3SetStall(&Dev,0,0,TRUE);
  assert(!Dev.Ep0StatusPending);

  // Explicit bulk ZLP bypasses the older QMU zero-length restriction.
  Reset(&Dev); Ep=&Dev.Endpoints[1][1];
  Ep->Gpd=Gpd; Ep->Bounce=Bounce; Ep->MaxPacket=512;
  assert(Mtu3Submit(&Dev,1,1,NULL,0)==EFI_SUCCESS);
  assert(Ep->ZlpPending && Ep->Active);
  Registers[MTU3_TXCSR(1)/4]&=~MTU3_EP_PKTRDY;
  Mtu3Poll(&Dev);
  assert(!Ep->Active && Dev.Tail==1);

  // A QMU error aborts the caller's transfer, never reports success.
  Reset(&Dev); Ep=&Dev.Endpoints[1][0];
  Ep->Gpd=Gpd; Ep->Bounce=Bounce; Ep->MaxPacket=512;
  assert(Mtu3Submit(&Dev,1,0,Buffer,512)==EFI_SUCCESS);
  Registers[MTU3_RQERRIR0/4]=MTU3_BIT(17);
  Mtu3Poll(&Dev);
  assert(!Ep->Active && Dev.Messages[0].Payload.utr.TransferStatus==UsbTransferStatusAborted);

  // UFP uses immediate booleans; conforming clients pass BOOLEAN pointers.
  Reset(&Dev); Dev.Signature=MTU3_SIGNATURE; Dev.Started=TRUE;
  Dev.Endpoints[1][1].Enabled=TRUE;
  assert(Mtu3SetEndpointStallState(&Dev.UsbfnIo,1,EfiUsbEndpointDirectionDeviceTx,(BOOLEAN *)(UINTN)1)==EFI_SUCCESS);
  assert(Dev.Endpoints[1][1].Stalled && (Registers[MTU3_TXCSR(1)/4]&MTU3_EP_SENDSTALL));
  assert(Mtu3SetEndpointStallState(&Dev.UsbfnIo,1,EfiUsbEndpointDirectionDeviceTx,NULL)==EFI_SUCCESS);
  assert(!Dev.Endpoints[1][1].Stalled && !(Registers[MTU3_TXCSR(1)/4]&MTU3_EP_SENDSTALL));
  {
    BOOLEAN State=TRUE;
    assert(Mtu3SetEndpointStallState(&Dev.UsbfnIo,1,EfiUsbEndpointDirectionDeviceTx,&State)==EFI_SUCCESS);
    assert(State && Dev.Endpoints[1][1].Stalled);
    State=FALSE;
    assert(Mtu3SetEndpointStallState(&Dev.UsbfnIo,1,EfiUsbEndpointDirectionDeviceTx,&State)==EFI_SUCCESS);
    assert(!State && !Dev.Endpoints[1][1].Stalled);
    assert(Mtu3GetEndpointStallState(&Dev.UsbfnIo,1,EfiUsbEndpointDirectionDeviceTx,NULL)==EFI_INVALID_PARAMETER);
  }
  assert(Mtu3SetEndpointStallState(NULL,1,EfiUsbEndpointDirectionDeviceTx,(BOOLEAN *)(UINTN)1)==EFI_INVALID_PARAMETER);

  munmap(Gpd,EFI_PAGE_SIZE); munmap(Bounce,MTU3_DMA_CHUNK); free(Buffer);
  puts("MTU3 mocked MMIO tests passed: QMU formats/chunking, RX bounds, EP0 setup/data/ZLP/address.");
  return 0;
}
