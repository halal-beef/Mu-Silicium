/** @file
  Framebuffer serial renderer for a SerialPortLib that mirrors another port.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef FRAME_BUFFER_SERIAL_MIRROR_LIB_H
#define FRAME_BUFFER_SERIAL_MIRROR_LIB_H
#include <Uefi.h>
EFI_STATUS EFIAPI FrameBufferSerialPortInitialize (VOID);
UINTN EFIAPI FrameBufferSerialPortWrite (IN UINT8 *Buffer, IN UINTN NumberOfBytes);
#endif
