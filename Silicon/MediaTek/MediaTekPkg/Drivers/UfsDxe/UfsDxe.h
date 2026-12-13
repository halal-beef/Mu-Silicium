#ifndef _UFS_DXE_H_
#define _UFS_DXE_H_

//
// UFSHCI register offsets
//
#define UFS_REG_CAP                          0x00
#define UFS_REG_VERSION                      0x08
#define UFS_REG_AHIT                         0x18
#define UFS_REG_IS                           0x20
#define UFS_REG_IE                           0x24
#define UFS_REG_HCS                          0x30
#define UFS_REG_HCE                          0x34
#define UFS_REG_UTRLBA                       0x50
#define UFS_REG_UTRLBAU                      0x54
#define UFS_REG_UTRLDBR                      0x58
#define UFS_REG_UTRLRSR                      0x60
#define UFS_REG_UTMRLDBR                     0x78
#define UFS_REG_UTMRLRSR                     0x80
#define UFS_REG_UIC_COMMAND                  0x90
#define UFS_REG_UIC_ARG1                     0x94
#define UFS_REG_UIC_ARG2                     0x98
#define UFS_REG_UIC_ARG3                     0x9C

//
// UFSHCI register bits
//
#define UFS_IS_UIC_COMPLETE                  BIT10
#define UFS_HCS_UIC_READY                    BIT3

//
// UIC commands and result mask
//
#define UFS_UIC_LINK_STARTUP                 0x16
#define UFS_UIC_RESULT_MASK                  0xFF

//
// UTP transfer request descriptor fields and completion status
//
#define UFS_UTRD_SIZE                        32
#define UFS_UTRD_INTERRUPT                   BIT24
#define UFS_UTRD_HOST_TO_DEVICE              BIT25
#define UFS_UTRD_DEVICE_TO_HOST              BIT26
#define UFS_UTRD_COMMAND_TYPE                BIT28
#define UFS_OCS_INVALID                      0x0F
#define UFS_OCS_MASK                         0xFF

//
// Command descriptor layout: offsets and response length
//
#define UFS_RESPONSE_OFFSET_DWORDS           0x80
#define UFS_RESPONSE_LENGTH_DWORDS           128
#define UFS_PRDT_OFFSET_DWORDS               0x100

//
// Request UPIU fields offsets
//
#define UFS_REQ_TYPE                         0x00
#define UFS_REQ_FLAGS                        0x01
#define UFS_REQ_LUN                          0x02
#define UFS_REQ_TAG                          0x03
#define UFS_REQ_QUERY_FUNCTION               0x05
#define UFS_REQ_QUERY_OPCODE                 0x0C
#define UFS_REQ_QUERY_IDN                    0x0D
#define UFS_OFFSET_EXPECTED_LENGTH           0x0C
#define UFS_OFFSET_CDB                       0x10

//
// Response UPIU fields offsets
//
#define UFS_RSP_TYPE                         0x200
#define UFS_RSP_LUN                          0x202
#define UFS_RSP_TAG                          0x203
#define UFS_RSP_RESPONSE                     0x206
#define UFS_RSP_STATUS                       0x207
#define UFS_OFFSET_RESIDUAL                  0x20C
#define UFS_RSP_FLAG_VALUE                   0x217

//
// PRDT Offset
//
#define UFS_OFFSET_PRDT                      0x400

//
// UPIU transaction types and command flags
//
#define UFS_UPIU_NOP_OUT                     0x00
#define UFS_UPIU_COMMAND                     0x01
#define UFS_UPIU_QUERY_REQUEST               0x16
#define UFS_UPIU_NOP_IN                      0x20
#define UFS_UPIU_RESPONSE                    0x21
#define UFS_UPIU_QUERY_RESPONSE              0x36
#define UFS_UPIU_FLAG_WRITE                  0x20
#define UFS_UPIU_FLAG_READ                   0x40

//
// Query request functions and opcodes
//
#define UFS_QUERY_READ_FUNCTION              0x01
#define UFS_QUERY_WRITE_FUNCTION             0x81
#define UFS_QUERY_READ_FLAG                  0x05
#define UFS_QUERY_SET_FLAG                   0x06

//
// SCSI opcodes
//
#define SCSI_INQUIRY                         0x12
#define SCSI_SYNCHRONIZE_CACHE10             0x35
#define SCSI_READ16                          0x88
#define SCSI_WRITE16                         0x8A
#define SCSI_SERVICE_ACTION_IN16             0x9E

//
// SCSI service actions
//
#define SCSI_READ_CAPACITY16_ACTION          0x10

//
// SCSI peripheral type
//
#define SCSI_PERIPHERAL_TYPE_MASK            0x1F

//
// Transfer and SCSI buffer sizes
//
#define XFER_SIZE                            65536
#define UFS_CDB_SIZE                         16
#define UFS_INQUIRY_SIZE                     36
#define UFS_CAPACITY_SIZE                    32
#define UFS_MIN_BLOCK_SIZE                   512

//
// Maximum amount of LUN
//
#define UFS_MAX_LUNS                         8

//
// Polling limits
//
#define UFS_POLL_COUNT                       100000
#define UFS_POLL_DELAY_US                    10
#define UFS_INIT_RETRIES                     1000
#define UFS_INIT_DELAY_US                    1000
#define UFS_READY_RETRIES                    5
#define UFS_READY_DELAY_US                   10000

typedef struct {
  EFI_BLOCK_IO_PROTOCOL  Io;
  EFI_BLOCK_IO_MEDIA     Media;
  EFI_DISK_INFO_PROTOCOL Info;
  UINT8                  Lun, Inquiry[UFS_INQUIRY_SIZE];
} UFS_DISK;

#endif // _UFS_DXE_H_