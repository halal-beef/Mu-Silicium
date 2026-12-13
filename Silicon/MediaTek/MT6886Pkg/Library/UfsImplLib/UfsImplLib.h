#pragma once

#define UFS_RESET_ASSERT            0x48
#define UFS_RESET_DEASSERT          0x4C

#define UFS_AO_RESET_UNIPRO         BIT8

#define UFS_PDN_RESET_CRYPTO        BIT0
#define UFS_PDN_RESET_HCI           BIT1

#define UFS_XOUFS_CTRL              0x140

#define UFS_REFCLK_CTRL             0x144
#define UFS_REFCLK_REQUEST          BIT0
#define UFS_REFCLK_ACK              BIT1

#define UFS_REFCLK_POLL_COUNT       3000
#define UFS_REFCLK_POLL_DELAY_US    1

#define UFS_SIP_REFCLK_NOTIFY       BIT3
#define UFS_REFCLK_ON               1
#define UFS_REFCLK_PRE_CHANGE       0
#define UFS_REFCLK_POST_CHANGE      1
