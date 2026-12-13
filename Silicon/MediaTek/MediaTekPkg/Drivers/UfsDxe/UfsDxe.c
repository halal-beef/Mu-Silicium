
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/CacheMaintenanceLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UfsImplLib.h>

#include <Protocol/BlockIo.h>
#include <Protocol/DiskInfo.h>
#include <Protocol/DevicePath.h>

#include "UfsDxe.h"
#include "UfsResponse.h"

STATIC UINTN     mBase;
STATIC UINT32   *mTr;
STATIC UINT8    *mCmd, *mData;
STATIC BOOLEAN   mFailed, mBusy;

extern EFI_GUID  gEfiUfsLU0Guid, gEfiUfsLU1Guid, gEfiUfsLU2Guid, gEfiUfsLU3Guid;
extern EFI_GUID  gEfiUfsLU4Guid, gEfiUfsLU5Guid, gEfiUfsLU6Guid, gEfiUfsLU7Guid;

STATIC EFI_STATUS
UfsWaitForRegister (UINTN Offset, UINT32 Mask, UINT32 Value)
{
  UINTN Count;

  for (Count = 0; Count < UFS_POLL_COUNT; Count++) {
    if ((MmioRead32 (mBase + Offset) & Mask) == Value)
      return EFI_SUCCESS;

    gBS->Stall (UFS_POLL_DELAY_US);
  }

  DEBUG ((EFI_D_ERROR, "UFS: timeout reg=%x value=%x IS=%x HCS=%x\n", Offset, MmioRead32 (mBase + Offset), MmioRead32 (mBase + UFS_REG_IS), MmioRead32 (mBase + UFS_REG_HCS)));

  return EFI_TIMEOUT;
}

STATIC EFI_STATUS
UfsSendUicCmd (UINT32 Command, UINT32 Argument, UINT32 *Value)
{
  EFI_STATUS Status = UfsWaitForRegister (UFS_REG_HCS, UFS_HCS_UIC_READY, UFS_HCS_UIC_READY);

  if (EFI_ERROR (Status))
    return Status;

  MmioWrite32 (mBase + UFS_REG_IS, UFS_IS_UIC_COMPLETE);
  MmioWrite32 (mBase + UFS_REG_UIC_ARG1, Argument);
  MmioWrite32 (mBase + UFS_REG_UIC_ARG2, 0);
  MmioWrite32 (mBase + UFS_REG_UIC_ARG3, *Value);
  MmioWrite32 (mBase + UFS_REG_UIC_COMMAND, Command);

  Status = UfsWaitForRegister (UFS_REG_IS, UFS_IS_UIC_COMPLETE, UFS_IS_UIC_COMPLETE);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if ((MmioRead32 (mBase + UFS_REG_UIC_ARG2) & UFS_UIC_RESULT_MASK) != 0) {
    return EFI_DEVICE_ERROR;
  }

  *Value = MmioRead32 (mBase + UFS_REG_UIC_ARG3);

  return EFI_SUCCESS;
}

STATIC VOID
UfsLogSense (VOID)
{
  EFI_STATUS     Status;
  UFS_SENSE_DATA Sense;
  UINTN          Index;

  Status = UfsDecodeSense (mCmd + UFS_RSP_TYPE,
                          UFS_RESPONSE_LENGTH_DWORDS * sizeof (UINT32), &Sense);
  if (!EFI_ERROR (Status)) {
    DEBUG ((EFI_D_ERROR, "UFS: sense=%02x/%02x/%02x format=%02x length=%u\n",
            Sense.Key, Sense.Asc, Sense.Ascq, Sense.Format, Sense.SenseLength));
    return;
  }

  DEBUG ((EFI_D_ERROR, "UFS: sense unavailable (%r), data length=%u sense length=%u\n",
          Status, Sense.DataLength, Sense.SenseLength));

  // Include the header, sense length and all 18 sense bytes for diagnosis.
  for (Index = 0; Index < UFS_RESPONSE_SENSE_DATA + UFS_RESPONSE_SENSE_MAX; Index++) {
    if (Index % 16 == 0) {
      DEBUG ((EFI_D_ERROR, "UFS: response +%02x:", Index));
    }

    DEBUG ((EFI_D_ERROR, " %02x", mCmd[UFS_RSP_TYPE + Index]));
    if (Index % 16 == 15 || Index + 1 == UFS_RESPONSE_SENSE_DATA + UFS_RESPONSE_SENSE_MAX) {
      DEBUG ((EFI_D_ERROR, "\n"));
    }
  }
}

STATIC EFI_STATUS
UfsUtpSend (UINT8 Type, UINT8 Lun, UINT8 *Cdb, UINTN Length, BOOLEAN Write, UINT8 Op)
{
  EFI_STATUS Status;
  UINT32    *Prd;

  if (mFailed) {
    return EFI_DEVICE_ERROR;
  }

  ZeroMem (mCmd, EFI_PAGE_SIZE);
  ZeroMem (mTr, UFS_UTRD_SIZE);

  mCmd[UFS_REQ_TYPE] = Type;
  mCmd[UFS_REQ_LUN]  = Lun;
  mCmd[UFS_REQ_TAG]  = 1;

  if (Type == UFS_UPIU_COMMAND)
  {
    mCmd[UFS_REQ_FLAGS] = Length == 0 ? 0 : (Write ? UFS_UPIU_FLAG_WRITE : UFS_UPIU_FLAG_READ);
    WriteUnaligned32 (mCmd + UFS_OFFSET_EXPECTED_LENGTH, SwapBytes32 ((UINT32)Length));
    CopyMem (mCmd + UFS_OFFSET_CDB, Cdb, UFS_CDB_SIZE);
  }
  else if (Type == UFS_UPIU_QUERY_REQUEST)
  {
    mCmd[UFS_REQ_QUERY_FUNCTION] = Op == UFS_QUERY_SET_FLAG ? UFS_QUERY_WRITE_FUNCTION : UFS_QUERY_READ_FUNCTION;
    mCmd[UFS_REQ_QUERY_OPCODE]   = Op;
    mCmd[UFS_REQ_QUERY_IDN]      = 1;
  }

  mTr[0] = (UFS_UTRD_COMMAND_TYPE | UFS_UTRD_INTERRUPT) | (Length == 0 ? 0 : (Write ? UFS_UTRD_HOST_TO_DEVICE : UFS_UTRD_DEVICE_TO_HOST));
  mTr[2] = UFS_OCS_INVALID;
  mTr[4] = (UINT32)(UINTN)mCmd;
  mTr[5] = (UINT32)((UINT64)(UINTN)mCmd >> 32);
  mTr[6] = (UFS_RESPONSE_OFFSET_DWORDS << 16) | UFS_RESPONSE_LENGTH_DWORDS;
  mTr[7] = (UFS_PRDT_OFFSET_DWORDS << 16) | (Length != 0 ? 1U : 0U);

  if (Length != 0) {
    Prd    = (UINT32 *)(mCmd + UFS_OFFSET_PRDT);
    Prd[0] = (UINT32)(UINTN)mData;
    Prd[1] = (UINT32)((UINT64)(UINTN)mData >> 32);
    Prd[3] = (UINT32)Length - 1;

    WriteBackInvalidateDataCacheRange (mData, XFER_SIZE);
  }

  WriteBackInvalidateDataCacheRange (mCmd, EFI_PAGE_SIZE);
  WriteBackInvalidateDataCacheRange (mTr, EFI_PAGE_SIZE);
  MemoryFence ();
  MmioWrite32 (mBase + UFS_REG_UTRLDBR, 1);

  Status = UfsWaitForRegister (UFS_REG_UTRLDBR, 1, 0);
  if (EFI_ERROR (Status)) {
    mFailed = TRUE;
    MmioWrite32 (mBase + UFS_REG_UTRLRSR, 0);

    return Status;
  }

  InvalidateDataCacheRange (mTr, EFI_PAGE_SIZE);
  InvalidateDataCacheRange (mCmd, EFI_PAGE_SIZE);
  if (Length != 0)
    InvalidateDataCacheRange (mData, XFER_SIZE);

  if ((mTr[2] & UFS_OCS_MASK) != 0 || mCmd[UFS_RSP_TYPE] != (Type == UFS_UPIU_COMMAND ? UFS_UPIU_RESPONSE : (Type == UFS_UPIU_NOP_OUT ? UFS_UPIU_NOP_IN : UFS_UPIU_QUERY_RESPONSE)))
  {
    DEBUG ((EFI_D_ERROR, "UFS: completion type=%x OCS=%x rsp=%x tag=%x IS=%x HCS=%x\n", Type, mTr[2], mCmd[UFS_RSP_TYPE], mCmd[UFS_RSP_TAG], MmioRead32 (mBase + UFS_REG_IS), MmioRead32 (mBase + UFS_REG_HCS)));
    return EFI_DEVICE_ERROR;
  }

  if (mCmd[UFS_RSP_TAG] != mCmd[UFS_REQ_TAG] ||
      (Type == UFS_UPIU_COMMAND && mCmd[UFS_RSP_LUN] != Lun)) {
    DEBUG ((EFI_D_ERROR, "UFS: response mismatch lun=%u tag=%u (expected lun=%u tag=%u)\n",
            mCmd[UFS_RSP_LUN], mCmd[UFS_RSP_TAG], Lun, mCmd[UFS_REQ_TAG]));
    return EFI_DEVICE_ERROR;
  }

  if (mCmd[UFS_RSP_RESPONSE] != 0 || mCmd[UFS_RSP_STATUS] != 0) {
    DEBUG ((EFI_D_ERROR,
            "UFS: response type=%x lun=%u opcode=%02x response=%x status=%x\n",
            Type, Lun, Type == UFS_UPIU_COMMAND ? Cdb[0] : Op,
            mCmd[UFS_RSP_RESPONSE], mCmd[UFS_RSP_STATUS]));

    if (Type == UFS_UPIU_COMMAND) {
      UfsLogSense ();
    }

    return EFI_DEVICE_ERROR;
  }

  if (Type == UFS_UPIU_COMMAND && Length != 0 &&
      SwapBytes32 (ReadUnaligned32 (mCmd + UFS_OFFSET_RESIDUAL)) != 0) {
    return EFI_DEVICE_ERROR;
  }

  return EFI_SUCCESS;
}

STATIC EFI_STATUS
UfsUtpCmdProcess (UINT8 Lun, UINT8 *Cdb, UINTN Length, BOOLEAN Write)
{
  return UfsUtpSend (UFS_UPIU_COMMAND, Lun, Cdb, Length, Write, 0);
}

STATIC EFI_STATUS EFIAPI
UfsBlockReset (EFI_BLOCK_IO_PROTOCOL *This, BOOLEAN Extended)
{
  return mFailed ? EFI_DEVICE_ERROR : EFI_SUCCESS;
}

STATIC EFI_STATUS
UfsTransferBlocks (EFI_BLOCK_IO_PROTOCOL *This, UINT32 Id, EFI_LBA Lba, UINTN Size, VOID *Buffer, BOOLEAN Write)
{
  UFS_DISK  *Disk   = BASE_CR (This, UFS_DISK, Io);
  EFI_STATUS Status = EFI_SUCCESS;
  UINT8      Cdb[UFS_CDB_SIZE];
  UINTN      Chunk;

  if (Id != Disk->Media.MediaId) {
    return EFI_MEDIA_CHANGED;
  }

  if (Size == 0) {
    return EFI_SUCCESS;
  }

  if (Buffer == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (Size % Disk->Media.BlockSize != 0) {
    return EFI_BAD_BUFFER_SIZE;
  }

  if (Lba > Disk->Media.LastBlock ||
      Size / Disk->Media.BlockSize - 1 > Disk->Media.LastBlock - Lba) {
    return EFI_INVALID_PARAMETER;
  }

  if (mBusy)
    return EFI_NOT_READY;

  mBusy = TRUE;

  while (Size != 0) {
    Chunk = MIN (Size, XFER_SIZE);

    ZeroMem (Cdb, sizeof Cdb);
    Cdb[0] = Write ? SCSI_WRITE16 : SCSI_READ16;

    WriteUnaligned64 (Cdb + 2, SwapBytes64 (Lba));
    WriteUnaligned32 (Cdb + 10, SwapBytes32 ((UINT32)(Chunk / Disk->Media.BlockSize)));

    if (Write) {
      CopyMem (mData, Buffer, Chunk);
    }

    Status = UfsUtpCmdProcess (Disk->Lun, Cdb, Chunk, Write);
    if (EFI_ERROR (Status)) {
      break;
    }

    if (!Write) {
      CopyMem (Buffer, mData, Chunk);
    }

    Buffer = (UINT8 *)Buffer + Chunk;
    Size -= Chunk;
    Lba += Chunk / Disk->Media.BlockSize;
  }

  mBusy = FALSE;

  return Status;
}

STATIC EFI_STATUS EFIAPI
UfsReadBlocks (EFI_BLOCK_IO_PROTOCOL *This, UINT32 Id, EFI_LBA Lba, UINTN Size, VOID *Buffer)
{
  return UfsTransferBlocks (This, Id, Lba, Size, Buffer, FALSE);
}

STATIC EFI_STATUS EFIAPI
UfsWriteBlocks (EFI_BLOCK_IO_PROTOCOL *This, UINT32 Id, EFI_LBA Lba, UINTN Size, VOID *Buffer)
{
  return UfsTransferBlocks (This, Id, Lba, Size, Buffer, TRUE);
}

STATIC EFI_STATUS EFIAPI
UfsFlushBlocks (EFI_BLOCK_IO_PROTOCOL *This)
{
  UFS_DISK  *Disk              = BASE_CR (This, UFS_DISK, Io);
  UINT8      Cdb[UFS_CDB_SIZE] = { SCSI_SYNCHRONIZE_CACHE10 };
  EFI_STATUS Status;

  if (mBusy)
    return EFI_NOT_READY;

  mBusy  = TRUE;
  Status = UfsUtpCmdProcess (Disk->Lun, Cdb, 0, FALSE);
  mBusy  = FALSE;

  return Status;
}

STATIC EFI_STATUS EFIAPI
UfsDiskInfoInquiry (EFI_DISK_INFO_PROTOCOL *This, VOID *Buffer, UINT32 *Size)
{
  UFS_DISK *Disk = BASE_CR (This, UFS_DISK, Info);

  if (Size == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (*Size < sizeof Disk->Inquiry) {
    *Size = sizeof Disk->Inquiry;

    return EFI_BUFFER_TOO_SMALL;
  }

  if (Buffer == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Size = sizeof Disk->Inquiry;
  CopyMem (Buffer, Disk->Inquiry, *Size);

  return EFI_SUCCESS;
}

STATIC EFI_STATUS EFIAPI
UfsDiskInfoIdentify (EFI_DISK_INFO_PROTOCOL *This, VOID *Buffer, UINT32 *Size)
{
  return EFI_NOT_FOUND;
}

STATIC EFI_STATUS EFIAPI
UfsDiskInfoSenseData (EFI_DISK_INFO_PROTOCOL *This, VOID *Buffer, UINT32 *Size, UINT8 *Number)
{
  return EFI_NOT_FOUND;
}

STATIC EFI_STATUS EFIAPI
UfsDiskInfoWhichIde (EFI_DISK_INFO_PROTOCOL *This, UINT32 *Channel, UINT32 *Device)
{
  return EFI_UNSUPPORTED;
}

STATIC EFI_STATUS
InitUfsDriver (EFI_HANDLE ImageHandle, EFI_SYSTEM_TABLE *SystemTable)
{
  EFI_STATUS                Status;
  UINT32                    Value;
  UINTN                     Index, Retry, Published = 0;
  UINT8                     Cdb[UFS_CDB_SIZE];
  UFS_DISK                 *Disk;
  EFI_HANDLE                Handle;
  EFI_DEVICE_PATH_PROTOCOL *Path;
  EFI_GUID *Guids[] = { &gEfiUfsLU0Guid, &gEfiUfsLU1Guid, &gEfiUfsLU2Guid, &gEfiUfsLU3Guid,
                        &gEfiUfsLU4Guid, &gEfiUfsLU5Guid, &gEfiUfsLU6Guid, &gEfiUfsLU7Guid };

  Status = MtkUfsInitialize (&mBase);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (MmioRead32 (mBase + UFS_REG_UTRLDBR) != 0 || MmioRead32 (mBase + UFS_REG_UTMRLDBR) != 0) {
    return EFI_NOT_READY;
  }

  MmioWrite32 (mBase + UFS_REG_IE, 0);
  MmioWrite32 (mBase + UFS_REG_UTRLRSR, 0);
  MmioWrite32 (mBase + UFS_REG_UTMRLRSR, 0);
  MmioWrite32 (mBase + UFS_REG_AHIT, 0);

  MmioWrite32 (mBase + UFS_REG_HCE, 1);
  MtkUfsPostHceEnable ();
  Status = UfsWaitForRegister (UFS_REG_HCE, 1, 1);
  if (EFI_ERROR (Status))
    return Status;

  Status = MtkUfsPreLink (UfsSendUicCmd);
  if (EFI_ERROR (Status))
    return Status;

  Value  = 0;
  Status = UfsSendUicCmd (UFS_UIC_LINK_STARTUP, 0, &Value);
  if (EFI_ERROR (Status))
    return Status;

  Status = UfsWaitForRegister (UFS_REG_HCS, 1, 1);
  if (EFI_ERROR (Status))
    return Status;

  mTr   = AllocateAlignedPages (1, EFI_PAGE_SIZE);
  mCmd  = AllocateAlignedPages (1, EFI_PAGE_SIZE);
  mData = AllocateAlignedPages (EFI_SIZE_TO_PAGES (XFER_SIZE), EFI_PAGE_SIZE);

  if (mTr == NULL || mCmd == NULL || mData == NULL)
    return EFI_OUT_OF_RESOURCES;

  MmioWrite32 (mBase + UFS_REG_UTRLBA, (UINT32)(UINTN)mTr);
  MmioWrite32 (mBase + UFS_REG_UTRLBAU, (UINT32)((UINT64)(UINTN)mTr >> 32));
  MmioWrite32 (mBase + UFS_REG_IS, MAX_UINT32);
  MmioWrite32 (mBase + UFS_REG_UTRLRSR, 1);

  Status = UfsUtpSend (UFS_UPIU_NOP_OUT, 0, NULL, 0, FALSE, 0);

  DEBUG ((EFI_D_ERROR, "UFS: NOP %r\n", Status));
  if (EFI_ERROR (Status))
    return Status;

  Status = UfsUtpSend (UFS_UPIU_QUERY_REQUEST, 0, NULL, 0, FALSE, UFS_QUERY_SET_FLAG);
  if (EFI_ERROR (Status))
    return Status;

  for (Retry = 0; Retry < UFS_INIT_RETRIES; Retry++) {
    Status = UfsUtpSend (UFS_UPIU_QUERY_REQUEST, 0, NULL, 0, FALSE, UFS_QUERY_READ_FLAG);
    if (EFI_ERROR (Status))
      return Status;

    if (mCmd[UFS_RSP_FLAG_VALUE] == 0)
      break;

    gBS->Stall (UFS_INIT_DELAY_US);
  }

  if (Retry == UFS_INIT_RETRIES)
    return EFI_TIMEOUT;

  for (Index = 0; Index < UFS_MAX_LUNS; Index++) {
    Disk = AllocateZeroPool (sizeof *Disk);
    if (Disk == NULL)
      break;

    Disk->Lun = (UINT8)Index;

    ZeroMem (Cdb, sizeof Cdb);
    Cdb[0] = SCSI_INQUIRY;
    Cdb[4] = UFS_INQUIRY_SIZE;
    Status = UfsUtpCmdProcess (Disk->Lun, Cdb, UFS_INQUIRY_SIZE, FALSE);

    if (EFI_ERROR (Status) || (mData[0] & SCSI_PERIPHERAL_TYPE_MASK) != 0) {
      FreePool (Disk);
      continue;
    }

    CopyMem (Disk->Inquiry, mData, UFS_INQUIRY_SIZE);

    for (Retry = 0; Retry < UFS_READY_RETRIES; Retry++) {
      ZeroMem (Cdb, sizeof Cdb);
      Status = UfsUtpCmdProcess (Disk->Lun, Cdb, 0, FALSE);
      if (!EFI_ERROR (Status)) {
        break;
      }

      gBS->Stall (UFS_READY_DELAY_US);
    }

    if (EFI_ERROR (Status)) {
      DEBUG ((EFI_D_ERROR, "UFS: LUN %u TEST UNIT READY failed after %u attempts; trying READ CAPACITY\n",
              Index, UFS_READY_RETRIES));
    }

    ZeroMem (Cdb, sizeof Cdb);
    Cdb[0]  = SCSI_SERVICE_ACTION_IN16;
    Cdb[1]  = SCSI_READ_CAPACITY16_ACTION;
    Cdb[13] = UFS_CAPACITY_SIZE;
    Status  = UfsUtpCmdProcess (Disk->Lun, Cdb, UFS_CAPACITY_SIZE, FALSE);
    if (EFI_ERROR (Status)) {
      FreePool (Disk);
      continue;
    }

    Disk->Media.LastBlock = SwapBytes64 (ReadUnaligned64 (mData));
    Disk->Media.BlockSize = SwapBytes32 (ReadUnaligned32 (mData + 8));
    if (Disk->Media.BlockSize < UFS_MIN_BLOCK_SIZE || Disk->Media.BlockSize > XFER_SIZE || (Disk->Media.BlockSize & (Disk->Media.BlockSize - 1)) != 0) {
      FreePool (Disk);
      continue;
    }

    Disk->Media.MediaId      = 1;
    Disk->Media.MediaPresent = TRUE;
    Disk->Media.IoAlign      = 1;
    Disk->Media.WriteCaching = TRUE;

    Disk->Io.Revision        = EFI_BLOCK_IO_PROTOCOL_REVISION;
    Disk->Io.Media           = &Disk->Media;
    Disk->Io.Reset           = UfsBlockReset;
    Disk->Io.ReadBlocks      = UfsReadBlocks;
    Disk->Io.WriteBlocks     = UfsWriteBlocks;
    Disk->Io.FlushBlocks     = UfsFlushBlocks;

    CopyGuid (&Disk->Info.Interface, &gEfiDiskInfoUfsInterfaceGuid);

    Disk->Info.Inquiry   = UfsDiskInfoInquiry;
    Disk->Info.Identify  = UfsDiskInfoIdentify;
    Disk->Info.SenseData = UfsDiskInfoSenseData;
    Disk->Info.WhichIde  = UfsDiskInfoWhichIde;

    Path = (EFI_DEVICE_PATH_PROTOCOL *)CreateDeviceNode (HARDWARE_DEVICE_PATH, HW_VENDOR_DP, sizeof (VENDOR_DEVICE_PATH));
    if (Path == NULL) {
      FreePool (Disk);
      continue;
    }

    CopyGuid (&((VENDOR_DEVICE_PATH *)Path)->Guid, Guids[Index]);
    {
      EFI_DEVICE_PATH_PROTOCOL *FullPath = AppendDevicePathNode (NULL, Path);

      FreePool (Path);
      Path = FullPath;
    }

    if (Path == NULL) {
      FreePool (Disk);
      continue;
    }

    Handle = NULL;
    Status = gBS->InstallMultipleProtocolInterfaces (&Handle, &gEfiBlockIoProtocolGuid, &Disk->Io, &gEfiDiskInfoProtocolGuid, &Disk->Info, &gEfiDevicePathProtocolGuid, Path, NULL);

    if (EFI_ERROR (Status)) {
      FreePool (Path);
      FreePool (Disk);
    } else {
      Published++;
      DEBUG ((EFI_D_INFO, "UFS: LUN %u BlockIo installed, blocks=%lx blocksize=%u\n",
              Index, Disk->Media.LastBlock + 1, Disk->Media.BlockSize));
    }
  }

  return Published != 0 ? EFI_SUCCESS : EFI_NOT_FOUND;
}
