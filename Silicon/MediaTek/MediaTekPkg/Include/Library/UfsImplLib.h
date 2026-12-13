#ifndef __MTK_UFS_IMPL_LIB_H__
#define __MTK_UFS_IMPL_LIB_H__

typedef
EFI_STATUS
(*MTK_UFS_UIC) (UINT32 Command, UINT32 Argument, UINT32 *Value);

EFI_STATUS 
EFIAPI MtkUfsInitialize (UINTN *Base);

VOID
EFIAPI MtkUfsPostHceEnable (VOID);

EFI_STATUS
EFIAPI MtkUfsPreLink (MTK_UFS_UIC Uic);

#endif // __MTK_UFS_IMPL_LIB_H__