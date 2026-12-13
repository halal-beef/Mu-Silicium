#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryMapHelperLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UsbfnImplLib.h>
#include <Protocol/MtkClock.h>
#include <Protocol/MtkPmic.h>

#include "UsbfnImplLib.h"

STATIC UINTN mPhyBase;
STATIC UINTN mIppcBase;
STATIC BOOLEAN mPowered;

EFI_STATUS EFIAPI
MtkUsbfnGetPlatform (MTK_USBFN_PLATFORM *Platform)
{
  EFI_MEMORY_REGION_DESCRIPTOR Region;
  EFI_STATUS Status;

  if (Platform == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Status = LocateMemoryRegionByName ("USB MAC", &Region);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Platform->MacBase   = Region.Address;
  Platform->IppcBase  = Region.Address + USB_IPPC_OFFSET;
  Platform->VendorId  = 0x0E8D;
  Platform->ProductId = 0x2001;
  mIppcBase = Platform->IppcBase;

  Status = LocateMemoryRegionByName ("USB2 PHY", &Region);
  if (!EFI_ERROR (Status)) {
    mPhyBase = Region.Address;
  }

  return Status;
}

STATIC EFI_STATUS
UsbWaitPower (VOID)
{
  UINTN Count;

  MmioOr32 (mIppcBase + USB_SPM_CONTROL, USB_SPM_REQUESTS);
  for (Count = 0; Count < USB_POWER_TIMEOUT_US; Count++) {
    if ((MmioRead32 (mIppcBase + USB_SPM_ACK) & USB_SPM_REQUESTS) == USB_SPM_REQUESTS) {
      MicroSecondDelay (2000);
      return EFI_SUCCESS;
    }

    MicroSecondDelay (1);
  }

  DEBUG ((EFI_D_ERROR, "MTU3: SPM resource acknowledgement timeout, ack=%x\n",
          MmioRead32 (mIppcBase + USB_SPM_ACK)));
  return EFI_TIMEOUT;
}

STATIC VOID
UsbCalibrateSlew (VOID)
{
  UINT32 Value;
  UINT32 Output;
  UINTN Count;

  MmioOr32 (mPhyBase + PHY_ACR5, PHY_SLEW_CALIBRATE);
  MicroSecondDelay (1);
  MmioOr32 (mPhyBase + PHY_FREQ_STATUS, PHY_FREQ_FREE_RUN);
  MmioAndThenOr32 (mPhyBase + PHY_FREQ_CONTROL, ~PHY_FREQ_CYCLES_MASK, PHY_FREQ_CYCLES);
  MmioOr32 (mPhyBase + PHY_FREQ_CONTROL, PHY_FREQ_ENABLE);
  for (Count = 0; Count < 200; Count++) {
    if ((MmioRead32 (mPhyBase + PHY_FREQ_STATUS) & PHY_FREQ_VALID) != 0) {
      break;
    }

    MicroSecondDelay (1);
  }

  Output = MmioRead32 (mPhyBase + PHY_FREQ_OUTPUT);
  MmioAnd32 (mPhyBase + PHY_FREQ_CONTROL, ~PHY_FREQ_ENABLE);
  MmioAnd32 (mPhyBase + PHY_FREQ_STATUS, ~PHY_FREQ_FREE_RUN);
  if (Count == 200 || Output == 0) {
    Value = 3; // Kernel fallback when the frequency meter has no result.
    DEBUG ((EFI_D_WARN, "MTU3: PHY frequency meter unavailable, using slew=3\n"));
  } else {
    Value = ((PHY_REF_MHZ * PHY_SLEW_COEFFICIENT * PHY_FREQ_CYCLES / Output) +
             PHY_SLEW_DIVISOR / 2) / PHY_SLEW_DIVISOR;
    Value = MIN (Value, 7);
  }

  MmioAndThenOr32 (mPhyBase + PHY_ACR5, ~(UINT32)(PHY_SLEW_MASK | PHY_SLEW_CALIBRATE), Value << 12);
}

EFI_STATUS EFIAPI
MtkUsbfnPhyInit (VOID)
{
  MTK_CLOCK_PROTOCOL *Clock;
  MTK_PMIC_PROTOCOL *Pmic;
  EFI_STATUS Status;
  UINT32 Id, Parent;
  UINTN Index;
  CONST CHAR8 *Names[] = { "perao_usb_sys", "perao_usb_xhci", "perao_usb_bus" };

  if (mPowered) {
    return EFI_SUCCESS;
  }

  if (mPhyBase == 0 || mIppcBase == 0) {
    return EFI_NOT_READY;
  }

  Status = gBS->LocateProtocol (&gMediaTekClockProtocolGuid, NULL, (VOID **)&Clock);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gBS->LocateProtocol (&gMediaTekPmicProtocolGuid, NULL, (VOID **)&Pmic);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = Pmic->RegulatorSetEnable ("vusb", TRUE);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  MicroSecondDelay (1000);
  // Select the 124.8 MHz USB source derived from the shared UNIVPLL.
  // ClockDxe owns all clock gating and mux writes.
  Status = Clock->GetId ("univpll_d5_d4", &Parent);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  for (Index = 0; Index < 2; Index++) {
    Status = Clock->GetId (Index == 0 ? "usb_sel" : "ssusb_xhci_sel", &Id);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    Status = Clock->SetParent (Id, Parent);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }

  for (Index = 0; Index < ARRAY_SIZE (Names); Index++) {
    Status = Clock->GetId (Names[Index], &Id);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    Status = Clock->SetEnable (Id, TRUE);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }

  // Reset the controller and obtain DDR, VRF18, APSRC, infra and refclock
  // resources before accessing the PHY (mtu3_plat.c hwrscs version 1).
  MmioOr32 (mIppcBase + USB_IP_RESET, USB_IP_RESET_ASSERT);
  MicroSecondDelay (1);
  MmioAnd32 (mIppcBase + USB_IP_RESET, ~USB_IP_RESET_ASSERT);
  Status = UsbWaitPower ();
  if (EFI_ERROR (Status)) {
    return Status;
  }

  MmioAnd32 (mPhyBase + PHY_ACR6, ~PHY_BC11_ENABLE);
  MmioOr32 (mPhyBase + PHY_ACR0, PHY_INTR_ENABLE);
  MmioOr32 (mPhyBase + PHY_DTM0, PHY_FORCE_SUSPEND);
  MmioAnd32 (mPhyBase + PHY_DTM0, ~PHY_SUSPEND);
  MmioOr32 (mPhyBase + PHY_DTM0, PHY_SUSPEND);
  MicroSecondDelay (30);
  MmioAnd32 (mPhyBase + PHY_DTM0, ~PHY_FORCE_SUSPEND);
  MmioAnd32 (mPhyBase + PHY_DTM0, ~PHY_SUSPEND);
  MmioAnd32 (mPhyBase + PHY_DTM0, ~PHY_DTM0_CLEAR);
  MmioAnd32 (mPhyBase + PHY_ACR4, ~PHY_GPIO_MODE);
  MmioAndThenOr32 (mPhyBase + PHY_DTM1, ~(UINT32)(PHY_UART | PHY_SESSION_END),
                   PHY_FORCE_IDDIG | PHY_IDDIG | PHY_VBUS_VALID | PHY_A_VALID);
  MmioAnd32 (mPhyBase + PHY_ACR0, ~PHY_PHASE_MASK);
  MmioAndThenOr32 (mPhyBase + PHY_ACR6,
                   ~(UINT32)(PHY_BC11_ENABLE | PHY_REV6_MASK | PHY_REV1 | PHY_DISCONNECT_MASK | PHY_SQUELCH_MASK),
                   PHY_VBUS_COMPARE | PHY_REV6_DEVICE | PHY_DISCONNECT_VALUE | PHY_SQUELCH_VALUE);
  // mt6886.dts specifies intr_cal=0x23; leave the independent per-die
  // termination calibration field intact.
  MmioAndThenOr32 (mPhyBase + PHY_CALIBRATION, ~PHY_INTR_CAL_MASK, PHY_INTR_CAL_VALUE);
  MmioAndThenOr32 (mPhyBase + PHY_ACR1, ~(UINT32)(PHY_VRT_MASK | PHY_TERM_MASK), PHY_VRT_VALUE | PHY_TERM_VALUE);
  MmioAnd32 (mPhyBase + PHY_PLL0, ~PHY_PLL_FBKSEL);
  MmioAnd32 (mPhyBase + PHY_PLL1, ~PHY_PLL_POSDIV);
  MicroSecondDelay (800);
  MmioAndThenOr32 (mPhyBase + PHY_DCR1, ~PHY_PLL_MODE_MASK, PHY_PLL_MODE_SW);
  MmioOr32 (mPhyBase + PHY_MISC1, PHY_PLL_STABLE_SELECT);
  MmioAndThenOr32 (mPhyBase + PHY_MISC0, 0xFF, PHY_LPM_TIMERS);
  UsbCalibrateSlew ();
  mPowered = TRUE;
  DEBUG ((EFI_D_INFO, "MTU3: MT6886 USB2 PHY initialized\n"));
  return EFI_SUCCESS;
}

VOID EFIAPI
MtkUsbfnPhyExit (VOID)
{
  if (!mPowered) {
    return;
  }

  // Return UTMI to suspend after the MAC and all DMA queues have stopped.
  // VUSB and shared clocks are left enabled for other platform consumers.
  MmioAndThenOr32 (mPhyBase + PHY_DTM0, ~PHY_SUSPEND, PHY_FORCE_SUSPEND);
  MmioAnd32 (mPhyBase + PHY_ACR6, ~PHY_VBUS_COMPARE);
  MmioAndThenOr32 (mPhyBase + PHY_DTM1, ~(UINT32)(PHY_VBUS_VALID | PHY_A_VALID), PHY_SESSION_END);
  MmioAnd32 (mIppcBase + USB_SPM_CONTROL, ~USB_SPM_REQUESTS);
  mPowered = FALSE;
}
