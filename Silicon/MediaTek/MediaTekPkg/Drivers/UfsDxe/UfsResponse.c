#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>

#include "UfsResponse.h"

EFI_STATUS
UfsDecodeSense (CONST UINT8 *Response, UINTN ResponseSize, UFS_SENSE_DATA *Sense)
{
  CONST UINT8 *Data;
  UINTN        Length;

  if (Response == NULL || Sense == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  ZeroMem (Sense, sizeof *Sense);
  if (ResponseSize < UFS_RESPONSE_HEADER_SIZE) {
    return EFI_PROTOCOL_ERROR;
  }

  Sense->DataLength = SwapBytes16 (ReadUnaligned16 (Response + UFS_RESPONSE_DATA_LENGTH));
  if (Sense->DataLength == 0) {
    return EFI_NOT_FOUND;
  }

  if (ResponseSize < UFS_RESPONSE_SENSE_DATA) {
    return EFI_PROTOCOL_ERROR;
  }

  Sense->SenseLength = SwapBytes16 (ReadUnaligned16 (Response + UFS_RESPONSE_SENSE_LENGTH));
  if (Response[UFS_RESPONSE_EHS_LENGTH] != 0 || Sense->DataLength < sizeof (UINT16) || Sense->SenseLength > UFS_RESPONSE_SENSE_MAX || Sense->DataLength > ResponseSize - UFS_RESPONSE_SENSE_LENGTH || Sense->SenseLength > Sense->DataLength - sizeof (UINT16)) {
    return EFI_PROTOCOL_ERROR;
  }

  if (Sense->SenseLength == 0) {
    return EFI_NOT_FOUND;
  }

  Data          = Response + UFS_RESPONSE_SENSE_DATA;
  Sense->Format = Data[0] & SCSI_SENSE_FORMAT_MASK;
  Length        = Sense->SenseLength;

  switch (Sense->Format) {
    case SCSI_SENSE_FIXED_CURRENT:
    case SCSI_SENSE_FIXED_DEFERRED:
      if (Length <= SCSI_SENSE_FIXED_ASCQ || Data[SCSI_SENSE_ADDITIONAL_LENGTH] < SCSI_SENSE_FIXED_ASCQ + 1 - SCSI_SENSE_HEADER_SIZE) {
        return EFI_PROTOCOL_ERROR;
      }

      Sense->Key  = Data[SCSI_SENSE_FIXED_KEY] & SCSI_SENSE_KEY_MASK;
      Sense->Asc  = Data[SCSI_SENSE_FIXED_ASC];
      Sense->Ascq = Data[SCSI_SENSE_FIXED_ASCQ];
      break;

    case SCSI_SENSE_DESCRIPTOR_CURRENT:
    case SCSI_SENSE_DESCRIPTOR_DEFERRED:
      if (Length < SCSI_SENSE_HEADER_SIZE) {
        return EFI_PROTOCOL_ERROR;
      }

      Sense->Key  = Data[SCSI_SENSE_DESCRIPTOR_KEY] & SCSI_SENSE_KEY_MASK;
      Sense->Asc  = Data[SCSI_SENSE_DESCRIPTOR_ASC];
      Sense->Ascq = Data[SCSI_SENSE_DESCRIPTOR_ASCQ];
      break;

    default:
      return EFI_UNSUPPORTED;
  }

  return EFI_SUCCESS;
}
