/** @file
  Opt-in Carbon USB debug handoff. No SMC is issued by a serial library until
  HypLoader has successfully activated Carbon and published the information.
  SPDX-License-Identifier: BSD-2-Clause-Patent
**/
#ifndef CARBON_USB_DEBUG_H
#define CARBON_USB_DEBUG_H

#include <Uefi.h>

#define CARBON_DEBUG_QUERY        0xC200CA00U
#define CARBON_DEBUG_START        0xC200CA01U
#define CARBON_DEBUG_POLL         0xC200CA03U
#define CARBON_DEBUG_LOG          0xC200CA04U
#define CARBON_DEBUG_UART_WRITE   0xC200CA05U
#define CARBON_DEBUG_UART_READ    0xC200CA06U
#define CARBON_DEBUG_UART_STATUS  0xC200CA07U
#define CARBON_DEBUG_USB_STATS    0xC200CA08U
#define CARBON_DEBUG_CAP_USB_STATS 4U
#define CARBON_DEBUG_VERSION      0x00010000U
#define CARBON_DEBUG_UART_BASE    0x1FFF0000ULL
#define CARBON_DEBUG_UART_SIZE    0x1000U
#define CARBON_DEBUG_INFO_SIGNATURE SIGNATURE_64 ('C','A','R','B','U','S','B','1')

extern EFI_GUID gCarbonUsbDebugInfoGuid;

typedef struct {
  UINT64 Signature;
  UINT32 Version;
  UINT32 Flags;
  UINT64 UartBase;
} CARBON_USB_DEBUG_INFO;

EFI_STATUS CarbonUsbDebugPrepare (VOID);
#endif
