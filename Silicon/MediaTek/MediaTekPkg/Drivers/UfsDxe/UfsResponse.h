// SPDX-License-Identifier: BSD-2-Clause-Patent
#ifndef _UFS_RESPONSE_H_
#define _UFS_RESPONSE_H_

#define UFS_RESPONSE_HEADER_SIZE       0x0C
#define UFS_RESPONSE_EHS_LENGTH        0x08
#define UFS_RESPONSE_DATA_LENGTH       0x0A
#define UFS_RESPONSE_SENSE_LENGTH      0x20
#define UFS_RESPONSE_SENSE_DATA        0x22
#define UFS_RESPONSE_SENSE_MAX         18

#define SCSI_SENSE_FORMAT_MASK         0x7F
#define SCSI_SENSE_FIXED_CURRENT       0x70
#define SCSI_SENSE_FIXED_DEFERRED      0x71
#define SCSI_SENSE_DESCRIPTOR_CURRENT  0x72
#define SCSI_SENSE_DESCRIPTOR_DEFERRED 0x73
#define SCSI_SENSE_KEY_MASK            0x0F
#define SCSI_SENSE_FIXED_KEY           0x02
#define SCSI_SENSE_FIXED_ASC           0x0C
#define SCSI_SENSE_FIXED_ASCQ          0x0D
#define SCSI_SENSE_DESCRIPTOR_KEY      0x01
#define SCSI_SENSE_DESCRIPTOR_ASC      0x02
#define SCSI_SENSE_DESCRIPTOR_ASCQ     0x03
#define SCSI_SENSE_ADDITIONAL_LENGTH   0x07
#define SCSI_SENSE_HEADER_SIZE         0x08

typedef struct {
  UINT16 DataLength;
  UINT16 SenseLength;
  UINT8  Format;
  UINT8  Key;
  UINT8  Asc;
  UINT8  Ascq;
} UFS_SENSE_DATA;

EFI_STATUS
UfsDecodeSense (CONST UINT8 *Response, UINTN ResponseSize, UFS_SENSE_DATA *Sense);

#endif
