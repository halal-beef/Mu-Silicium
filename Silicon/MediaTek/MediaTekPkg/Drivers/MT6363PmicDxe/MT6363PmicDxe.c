#include <Library/BaseLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include <Protocol/MtkPmic.h>
#include <Protocol/MtkSpmi.h>

#include "MT6363PmicDxe.h"

STATIC MTK_SPMI_PROTOCOL *mSpmiProtocol;

STATIC
VOID
EFIAPI
PowerButtonPressed (
  OUT BOOLEAN  *Pressed
  )
{
  EFI_STATUS Status;
  UINT8      State;

  if (Pressed == NULL) {
    return;
  }

  *Pressed = FALSE;
  Status = mSpmiProtocol->Read8 (mSpmiProtocol, MT6363_SPMI_SLAVE_ID, MT6363_TOPSTATUS, &State);
  if (!EFI_ERROR (Status)) {
    *Pressed = (State & MT6363_PWRKEY_MASK) == 0;
  }
}

STATIC
VOID
EFIAPI
HomeButtonPressed (
  OUT BOOLEAN  *Pressed
  )
{
  EFI_STATUS Status;
  UINT8      State;

  if (Pressed == NULL) {
    return;
  }

  *Pressed = FALSE;
  Status = mSpmiProtocol->Read8 (mSpmiProtocol, MT6363_SPMI_SLAVE_ID, MT6363_TOPSTATUS, &State);
  if (!EFI_ERROR (Status)) {
    *Pressed = (State & MT6363_HOMEKEY_MASK) == 0;
  }
}

STATIC CONST MT6363_REGULATOR *
GetRegulatorByName (CONST CHAR8 *Name)
{
  UINTN Index;

  if (Name == NULL) {
    return NULL;
  }

  for (Index = 0; Index < ARRAY_SIZE (mRegulators); Index++) {
    if (AsciiStriCmp (Name, mRegulators[Index].Name) == 0) {
      return &mRegulators[Index];
    }
  }

  return NULL;
}

STATIC EFI_STATUS
PmicUpdateBits (UINT16 Register, UINT8 Mask, UINT8 Value)
{
  EFI_STATUS Status;
  UINT8      Current;

  Status = mSpmiProtocol->Read8 (mSpmiProtocol, MT6363_SPMI_SLAVE_ID, Register, &Current);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  return mSpmiProtocol->Write8 (mSpmiProtocol, MT6363_SPMI_SLAVE_ID, Register, (Current & ~Mask) | (Value & Mask));
}

STATIC EFI_STATUS
CompanionUpdateBits (UINT16 Register, UINT8 Mask, UINT8 Value)
{
  EFI_STATUS Status;
  UINT8 Current;

  Status = mSpmiProtocol->Read8 (mSpmiProtocol, MT6368_SPMI_SLAVE_ID, Register, &Current);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  return mSpmiProtocol->Write8 (mSpmiProtocol, MT6368_SPMI_SLAVE_ID,
                               Register, (Current & ~Mask) | (Value & Mask));
}

STATIC EFI_STATUS
PmicWriteKey (UINT16 Register, UINT16 Key)
{
  EFI_STATUS Status;
  EFI_STATUS HighStatus;

  Status = mSpmiProtocol->Write8 (mSpmiProtocol, MT6363_SPMI_SLAVE_ID, Register, (UINT8)Key);
  HighStatus = mSpmiProtocol->Write8 (mSpmiProtocol, MT6363_SPMI_SLAVE_ID,
                                     Register + 1, (UINT8)(Key >> 8));

  return EFI_ERROR (Status) ? Status : HighStatus;
}

STATIC EFI_STATUS
SetCurrentSinkEnable (BOOLEAN Enable)
{
  EFI_STATUS Status;

  // Match the kernel's ordered isink_load sequence.
  if (Enable) {
    Status = PmicUpdateBits (MT6363_ISINK_CTRL0, MT6363_ISINK_MASK0, MT6363_ISINK_MASK0);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    return PmicUpdateBits (MT6363_ISINK_CTRL1, MT6363_ISINK_MASK1, MT6363_ISINK_MASK1);
  }

  Status = PmicUpdateBits (MT6363_ISINK_CTRL1, MT6363_ISINK_MASK1, 0);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  return PmicUpdateBits (MT6363_ISINK_CTRL0, MT6363_ISINK_MASK0, 0);
}

STATIC EFI_STATUS EFIAPI
RegulatorSetEnable (CONST CHAR8 *Name, BOOLEAN Enable)
{
  CONST MT6363_REGULATOR *Regulator;
  EFI_STATUS             Status;
  UINT8                  Mask;
  UINT8                  Value;

  if (Name == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Regulator = GetRegulatorByName (Name);
  if (Regulator == NULL) {
    return EFI_NOT_FOUND;
  }

  if (Regulator->Kind == MT6368_VOLTAGE_STANDARD) {
    Mask = Regulator->EnableMask | (Enable ? MT6368_VUSB_LOW_POWER : 0);
    Status = CompanionUpdateBits (Regulator->EnableRegister, Mask, Enable ? Regulator->EnableMask : 0);
  }
  else if (Regulator->Kind == MT6363_CURRENT_SINK)
  {
    Status = SetCurrentSinkEnable (Enable);
  }
  else if (Regulator->EnableSetClear)
  {
    Status = mSpmiProtocol->Write8 (mSpmiProtocol, MT6363_SPMI_SLAVE_ID, Regulator->EnableRegister + (Enable ? MT6363_ENABLE_SET_OFFSET : MT6363_ENABLE_CLR_OFFSET), Regulator->EnableMask);
  }
  else
  {
    Mask  = Regulator->EnableMask;
    Value = Enable ? Mask : 0;
    if (Enable && Regulator->Kind == MT6363_VOLTAGE_VEMC)
      Mask |= MT6363_LDO_LOW_POWER;

    Status = PmicUpdateBits (Regulator->EnableRegister, Mask, Value);
  }

  if (!EFI_ERROR (Status) && Enable && Regulator->Kind == MT6363_VOLTAGE_VEMC)
  {
    MicroSecondDelay (680);
  }

  return Status;
}

STATIC EFI_STATUS EFIAPI
RegulatorIsEnabled (CONST CHAR8 *Name, BOOLEAN *Enabled)
{
  CONST MT6363_REGULATOR *Regulator;
  EFI_STATUS             Status;
  UINT8                  Value;

  if (Name == NULL || Enabled == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Enabled = FALSE;
  Regulator = GetRegulatorByName (Name);
  if (Regulator == NULL) {
    return EFI_NOT_FOUND;
  }

  Status = mSpmiProtocol->Read8 (mSpmiProtocol, Regulator->Kind == MT6368_VOLTAGE_STANDARD ? MT6368_SPMI_SLAVE_ID : MT6363_SPMI_SLAVE_ID, Regulator->EnableRegister, &Value);
  if (EFI_ERROR (Status))
  {
    return Status;
  }

  *Enabled = (Value & Regulator->EnableMask) == Regulator->EnableMask;

  return EFI_SUCCESS;
}

STATIC UINTN
GetVoltageShift (UINT8 Mask)
{
  UINTN Shift;

  for (Shift = 0; (Mask & 1) == 0; Shift++) {
    Mask >>= 1;
  }

  return Shift;
}

STATIC EFI_STATUS
GetVoltageField (CONST MT6363_REGULATOR *Regulator, UINT8 *Mask, UINTN *Shift)
{
  EFI_STATUS Status;
  UINT8      Trap;

  *Mask  = Regulator->VoltageMask;
  *Shift = GetVoltageShift (*Mask);
  if (Regulator->Kind == MT6363_VOLTAGE_VEMC)
  {
    Status = mSpmiProtocol->Read8 (mSpmiProtocol, MT6363_SPMI_SLAVE_ID, MT6363_TOP_TRAP, &Trap);
    if (EFI_ERROR (Status))
    {
      return Status;
    }

    if (Trap > 1)
    {
      return EFI_DEVICE_ERROR;
    }

    *Shift += Trap * MT6363_VEMC_SELECTOR_SHIFT;
    *Mask <<= Trap * MT6363_VEMC_SELECTOR_SHIFT;
  }

  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI
RegulatorSetVoltage (CONST CHAR8 *Name, UINT32 Voltage)
{
  CONST MT6363_REGULATOR *Regulator;
  EFI_STATUS             Status;
  EFI_STATUS             LockStatus;
  UINTN                  Selector;
  UINTN                  Shift;
  UINT8                  Mask;
  UINT16                 KeyRegister;
  UINT16                 Key;

  if (Name == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Regulator = GetRegulatorByName (Name);
  if (Regulator == NULL) {
    return EFI_NOT_FOUND;
  }

  if (Regulator->Kind == MT6363_CURRENT_SINK) {
    return EFI_UNSUPPORTED;
  }

  if (Regulator->Voltages != NULL)
  {
    for (Selector = 0; Selector < Regulator->VoltageCount; Selector++)
    {
      if (Voltage == Regulator->Voltages[Selector])
      {
        break;
      }
    }

    if (Selector == Regulator->VoltageCount)
    {
      return EFI_INVALID_PARAMETER;
    }
  }
  else {
    if (Voltage < Regulator->MinVoltage || Voltage > Regulator->MaxVoltage || (Voltage - Regulator->MinVoltage) % Regulator->StepVoltage != 0)
    {
      return EFI_INVALID_PARAMETER;
    }

    Selector = (Voltage - Regulator->MinVoltage) / Regulator->StepVoltage;
  }

  Status = GetVoltageField (Regulator, &Mask, &Shift);
  if (EFI_ERROR (Status))
  {
    goto Exit;
  }

  KeyRegister = 0;
  Key         = 0;

  if (Regulator->Kind == MT6363_VOLTAGE_VEMC)
  {
    KeyRegister = MT6363_TOP_TMA_KEY_L;
    Key         = MT6363_TMA_KEY;
  } else if (Regulator->Kind == MT6363_VOLTAGE_VA15)
  {
    KeyRegister = MT6363_BUCK_KEY_L;
    Key         = MT6363_BUCK_KEY;
  }

  if (KeyRegister != 0) {
    Status = PmicWriteKey (KeyRegister, Key);
    if (EFI_ERROR (Status))
    {
      goto Lock;
    }
  }

  if (Regulator->Kind == MT6368_VOLTAGE_STANDARD) {
    Status = CompanionUpdateBits (Regulator->VoltageRegister, Mask, (UINT8)(Selector << Shift));
  } else {
    Status = PmicUpdateBits (Regulator->VoltageRegister, Mask, (UINT8)(Selector << Shift));
  }
  if (!EFI_ERROR (Status) && Regulator->Kind == MT6363_VOLTAGE_VA15)
  {
    Status = PmicUpdateBits (MT6363_BUCK_EFUSE_RSV1, MT6363_BUCK_EFUSE_MASK, (UINT8)Selector);
  }

Lock:
  if (KeyRegister != 0) {
    LockStatus = PmicWriteKey (KeyRegister, 0);
    if (!EFI_ERROR (Status))
    {
      Status = LockStatus;
    }
  }

Exit:
  return Status;
}

STATIC EFI_STATUS EFIAPI
RegulatorGetVoltage (CONST CHAR8 *Name, UINT32 *Voltage)
{
  CONST MT6363_REGULATOR *Regulator;
  EFI_STATUS             Status;
  UINTN                  Selector;
  UINTN                  Shift;
  UINT8                  Mask;
  UINT8                  Value;

  if (Name == NULL || Voltage == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Voltage = 0;
  Regulator = GetRegulatorByName (Name);
  if (Regulator == NULL) {
    return EFI_NOT_FOUND;
  }

  if (Regulator->Kind == MT6363_CURRENT_SINK) {
    return EFI_UNSUPPORTED;
  }

  Status = GetVoltageField (Regulator, &Mask, &Shift);
  if (!EFI_ERROR (Status))
  {
    Status = mSpmiProtocol->Read8 (mSpmiProtocol, Regulator->Kind == MT6368_VOLTAGE_STANDARD ? MT6368_SPMI_SLAVE_ID : MT6363_SPMI_SLAVE_ID, Regulator->VoltageRegister, &Value);
  }

  if (EFI_ERROR (Status))
  {
    return Status;
  }

  Selector = (Value & Mask) >> Shift;
  if (Regulator->Voltages != NULL)
  {
    if (Selector >= Regulator->VoltageCount)
    {
      return EFI_DEVICE_ERROR;
    }

    *Voltage = Regulator->Voltages[Selector];
  }
  else
  {
    *Voltage = Regulator->MinVoltage + Selector * Regulator->StepVoltage;
    if (*Voltage > Regulator->MaxVoltage)
    {
      *Voltage = 0;
      return EFI_DEVICE_ERROR;
    }
  }

  return EFI_SUCCESS;
}

STATIC MTK_PMIC_PROTOCOL mPmicProtocol = {
  PowerButtonPressed,
  HomeButtonPressed,
  RegulatorSetEnable,
  RegulatorIsEnabled,
  RegulatorSetVoltage,
  RegulatorGetVoltage
};

EFI_STATUS
EFIAPI
InitPmic (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS Status;

  Status = gBS->LocateProtocol (&gMediaTekSpmiProtocolGuid, NULL, (VOID **)&mSpmiProtocol);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  return gBS->InstallMultipleProtocolInterfaces (
               &ImageHandle,
               &gMediaTekPmicProtocolGuid,
               &mPmicProtocol,
               NULL
               );
}
