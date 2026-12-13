#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/ArmSmcLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UfsImplLib.h>
#include <Library/MemoryMapHelperLib.h>

#include <Protocol/MtkClock.h>
#include <Protocol/MtkPmic.h>

#include "UfsImplLib.h"

STATIC EFI_STATUS
UfsSendSipCommand (UINTN Command, UINTN A, UINTN B)
{
  ARM_SMC_ARGS Args;

  ZeroMem (&Args, sizeof Args);
  Args.Arg0 = 0xC2000276;
  Args.Arg1 = Command;
  Args.Arg2 = A;
  Args.Arg3 = B;
  ArmCallSmc (&Args);

  return Args.Arg0 == 0 ? EFI_SUCCESS : EFI_DEVICE_ERROR;
}

EFI_STATUS EFIAPI
MtkUfsInitialize (UINTN *Base)
{
  EFI_STATUS                    Status;
  MTK_CLOCK_PROTOCOL           *Clock;
  UINT32                        Id;
  MTK_PMIC_PROTOCOL            *Pmic;
  UINTN                         Index;
  EFI_MEMORY_REGION_DESCRIPTOR  UfsAoRegion;
  EFI_MEMORY_REGION_DESCRIPTOR  UfsPdnRegion;
  EFI_MEMORY_REGION_DESCRIPTOR  UfsHciRegion;

  CONST CHAR8        *Names[] = { "ufs_sel",
                                  "aes_ufsfde_sel",
                                  "ufsao_unipro_tx_sym",
                                  "ufsao_unipro_rx_sym0",
                                  "ufsao_unipro_rx_sym1",
                                  "ufsao_unipro_sys",
                                  "ufsao_unipro_phy_sap",
                                  "ufspdn_ufshci_ufs",
                                  "ufspdn_ufshci_aes" };

  if (Base == NULL)
    return EFI_INVALID_PARAMETER;

  Status = LocateMemoryRegionByName ("UFS AO", &UfsAoRegion);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "Failed to Locate UFS AO Memory Region! Status = %r\n", Status));
    return Status;
  }

  Status = LocateMemoryRegionByName ("UFS PDN", &UfsPdnRegion);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "Failed to Locate UFS PDN Memory Region! Status = %r\n", Status));
    return Status;
  }

  Status = LocateMemoryRegionByName ("UFS HCI", &UfsHciRegion);
  if (EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "Failed to Locate UFS HCI Memory Region! Status = %r\n", Status));
    return Status;
  }

  *Base = UfsHciRegion.Address;
  Status = gBS->LocateProtocol (&gMediaTekClockProtocolGuid, NULL, (VOID **)&Clock);
  if (EFI_ERROR (Status))
    return Status;

  Status = gBS->LocateProtocol (&gMediaTekPmicProtocolGuid, NULL, (VOID **)&Pmic);
  if (EFI_ERROR (Status))
    return Status;

  Status = Pmic->RegulatorSetEnable ("vemc", TRUE);
  if (EFI_ERROR (Status))
    return Status;

  Status = UfsSendSipCommand (BIT5, 0, 1);
  if (EFI_ERROR (Status))
    return Status;

  Status = UfsSendSipCommand (BIT5, 1, 1);
  if (EFI_ERROR (Status))
    return Status;

  for (Index = 0; Index < ARRAY_SIZE (Names); Index++)
  {
    Status = Clock->GetId (Names[Index], &Id);
    if (EFI_ERROR (Status))
      return Status;

    if (Index < 2)
    {
      Status = Clock->SetParent (Id, 0);
      if (EFI_ERROR (Status))
        return Status;
    }

    Status = Clock->SetEnable (Id, TRUE);
    if (EFI_ERROR (Status))
      return Status;
  }

  Status = UfsSendSipCommand (BIT1, 0, 0);
  if (EFI_ERROR (Status))
    return Status;

  MmioWrite32 (*Base + 0x34, 0);
  gBS->Stall (10);

  MmioWrite32 (UfsPdnRegion.Address + UFS_RESET_ASSERT, UFS_PDN_RESET_HCI | UFS_PDN_RESET_CRYPTO);
  MmioWrite32 (UfsAoRegion.Address + UFS_RESET_ASSERT, UFS_AO_RESET_UNIPRO);
  gBS->Stall (100);

  MmioWrite32 (UfsAoRegion.Address + UFS_RESET_DEASSERT, UFS_AO_RESET_UNIPRO);
  MmioWrite32 (UfsPdnRegion.Address + UFS_RESET_DEASSERT, UFS_PDN_RESET_CRYPTO | UFS_PDN_RESET_HCI);

  Status = UfsSendSipCommand (BIT1, 1, 0);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  gBS->Stall (10000);

  Status = UfsSendSipCommand (UFS_SIP_REFCLK_NOTIFY, UFS_REFCLK_ON, UFS_REFCLK_PRE_CHANGE);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  MmioWrite32 (*Base + UFS_REFCLK_CTRL, UFS_REFCLK_REQUEST);

  for (Index = 0; Index < 3000; Index++) {
    if ((MmioRead32 (*Base + UFS_REFCLK_CTRL) & (UFS_REFCLK_REQUEST | UFS_REFCLK_ACK)) == (UFS_REFCLK_REQUEST | UFS_REFCLK_ACK))
      break;

    gBS->Stall (1);
  }

  if (Index == 3000)
    return EFI_TIMEOUT;

  gBS->Stall (32);

  Status = UfsSendSipCommand (UFS_SIP_REFCLK_NOTIFY, UFS_REFCLK_ON, UFS_REFCLK_POST_CHANGE);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  MmioOr32 (*Base + UFS_XOUFS_CTRL, BIT7);

  return EFI_SUCCESS;
}

VOID EFIAPI
MtkUfsPostHceEnable (VOID)
{
  gBS->Stall (600);
}

EFI_STATUS EFIAPI
MtkUfsPreLink (MTK_UFS_UIC Uic)
{
  EFI_STATUS Status;
  UINT32     Value = 0;

  Status = Uic (2, 0xD0A80000, &Value);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = Uic (2, 0x155E0000, &Value);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = Uic (1, 0xD0A60000, &Value);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Value &= ~BIT6;

  return Uic (2, 0xD0A60000, &Value);
}
