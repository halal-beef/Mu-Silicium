// SPDX-License-Identifier: BSD-2-Clause-Patent
#include <Library/UfsImplLib.h>

EFI_STATUS
EFIAPI
MtkUfsInitialize (UINTN *Base)
{
  if (Base == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Base = 0;

  return EFI_UNSUPPORTED;
}

VOID
EFIAPI
MtkUfsPostHceEnable (VOID) {}

EFI_STATUS
EFIAPI
MtkUfsPreLink (MTK_UFS_UIC Uic)
{
  return EFI_UNSUPPORTED;
}
