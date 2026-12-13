#ifndef _USBFN_IMPL_LIB_H_
#define _USBFN_IMPL_LIB_H_

// SoC integration only: clocks, power, USB2 PHY and controller resources.
// Maximum speed is high speed; SuperSpeed is not initialized by this library.
typedef struct {
  UINTN  MacBase;
  UINTN  IppcBase;
  UINT16 VendorId;
  UINT16 ProductId;
} MTK_USBFN_PLATFORM;

EFI_STATUS EFIAPI
MtkUsbfnGetPlatform (MTK_USBFN_PLATFORM *Platform);

EFI_STATUS EFIAPI
MtkUsbfnPhyInit (VOID);

VOID EFIAPI
MtkUsbfnPhyExit (VOID);

#endif
