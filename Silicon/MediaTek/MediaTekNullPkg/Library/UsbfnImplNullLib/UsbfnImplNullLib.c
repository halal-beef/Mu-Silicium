#include <Library/UsbfnImplLib.h>

EFI_STATUS EFIAPI
MtkUsbfnGetPlatform (MTK_USBFN_PLATFORM *Platform)
{
  return Platform == NULL ? EFI_INVALID_PARAMETER : EFI_UNSUPPORTED;
}

EFI_STATUS EFIAPI
MtkUsbfnPhyInit (VOID)
{
  return EFI_UNSUPPORTED;
}

VOID EFIAPI
MtkUsbfnPhyExit (VOID)
{
}
