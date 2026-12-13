#ifndef _MT6886_USBFN_IMPL_H_
#define _MT6886_USBFN_IMPL_H_

// MT6886 XS PHY register map, offsets from the USB2 PHY resource.
// See phy-mtk-xsphy.c and mt6886.dts u2port0 tuning properties.
#define USB_IPPC_OFFSET              0x2E00
#define USB_SPM_CONTROL              0x40
#define USB_SPM_ACK                  0x44
#define USB_SPM_REQUESTS             (BIT4 | BIT3 | BIT2 | BIT1 | BIT0)
#define USB_IP_RESET                 0x00
#define USB_IP_RESET_ASSERT          BIT0
#define PHY_MISC0                    0x000
#define PHY_MISC1                    0x004
#define PHY_PLL_STABLE_SELECT        BIT16
#define PHY_LPM_TIMERS               0x1E1E1900
#define PHY_FREQ_CONTROL             0x100
#define PHY_FREQ_OUTPUT              0x10C
#define PHY_FREQ_STATUS              0x110
#define PHY_FREQ_ENABLE              BIT24
#define PHY_FREQ_FREE_RUN            BIT8
#define PHY_FREQ_VALID               BIT0
#define PHY_FREQ_CYCLES_MASK         0x00FFFFFF
#define PHY_FREQ_CYCLES              1024
#define PHY_SLEW_COEFFICIENT          17
#define PHY_REF_MHZ                  26
#define PHY_SLEW_DIVISOR             1000
#define PHY_ACR0                     0x300
#define PHY_INTR_ENABLE              BIT5
#define PHY_PHASE_MASK               (7U << 24)
#define PHY_ACR1                     0x304
#define PHY_VRT_MASK                 (7U << 12)
#define PHY_TERM_MASK                (7U << 8)
#define PHY_VRT_VALUE                (7U << 12)
#define PHY_TERM_VALUE               (7U << 8)
#define PHY_ACR5                     0x314
#define PHY_SLEW_CALIBRATE           BIT15
#define PHY_SLEW_MASK                (7U << 12)
#define PHY_ACR6                     0x318
#define PHY_REV6_MASK                (3U << 30)
#define PHY_REV6_DEVICE              (3U << 30)
#define PHY_REV1                     BIT25
#define PHY_BC11_ENABLE              BIT23
#define PHY_VBUS_COMPARE             BIT20
#define PHY_DISCONNECT_MASK          (0xFU << 4)
#define PHY_SQUELCH_MASK             0x0F
#define PHY_DISCONNECT_VALUE         (7U << 4)
#define PHY_SQUELCH_VALUE            5
#define PHY_ACR4                     0x320
#define PHY_GPIO_MODE                (BIT9 | BIT8)
#define PHY_CALIBRATION              0x330
#define PHY_INTR_CAL_MASK            (0x3FU << 24)
#define PHY_INTR_CAL_VALUE           (0x23U << 24)
#define PHY_PLL0                     0x340
#define PHY_PLL_FBKSEL               BIT31
#define PHY_PLL1                     0x344
#define PHY_PLL_POSDIV               0x07
#define PHY_DCR1                     0x364
#define PHY_PLL_MODE_MASK            (3U << 18)
#define PHY_PLL_MODE_SW              BIT18
#define PHY_DTM0                     0x368
#define PHY_FORCE_UART               BIT26
#define PHY_FORCE_DATAIN             BIT23
#define PHY_FORCE_DM_PULLDOWN        BIT21
#define PHY_FORCE_DP_PULLDOWN        BIT20
#define PHY_FORCE_XCVR               BIT19
#define PHY_FORCE_SUSPEND            BIT18
#define PHY_FORCE_TERM               BIT17
#define PHY_DATAIN_MASK              (0xFU << 10)
#define PHY_DM_PULLDOWN              BIT7
#define PHY_DP_PULLDOWN              BIT6
#define PHY_XCVR_MASK                (3U << 4)
#define PHY_SUSPEND                  BIT3
#define PHY_TERM                     BIT2
#define PHY_DTM0_CLEAR               (PHY_FORCE_UART | PHY_FORCE_DATAIN | PHY_FORCE_DM_PULLDOWN | \
                                      PHY_FORCE_DP_PULLDOWN | PHY_FORCE_XCVR | PHY_FORCE_SUSPEND | \
                                      PHY_FORCE_TERM | PHY_DATAIN_MASK | PHY_DM_PULLDOWN | \
                                      PHY_DP_PULLDOWN | PHY_XCVR_MASK | PHY_TERM | PHY_SUSPEND)
#define PHY_DTM1                     0x36C
#define PHY_UART                     BIT16
#define PHY_FORCE_IDDIG              BIT9
#define PHY_VBUS_VALID               BIT5
#define PHY_SESSION_END              BIT4
#define PHY_A_VALID                  BIT2
#define PHY_IDDIG                    BIT1
#define USB_POWER_TIMEOUT_US         20000

#endif
