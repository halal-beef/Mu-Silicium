#ifndef _MTU3_REGISTERS_H_
#define _MTU3_REGISTERS_H_

#define MTU3_BIT(Index)              (1U << (Index))

// Device MAC: endpoint status (W1C), endpoint CSRs and EP0 FIFO.
#define MTU3_LV1IECR                 0x000C
#define MTU3_EPISR                   0x0080
#define MTU3_EPIESR                  0x0088
#define MTU3_EPIECR                  0x008C
#define MTU3_EP0CSR                  0x0100
#define MTU3_RXCOUNT0                0x0108
#define MTU3_TXCSR(Ep)               (0x0100 + (Ep) * 0x10)
#define MTU3_RXCSR(Ep)               (0x0200 + (Ep) * 0x10)
#define MTU3_FIFO0                   0x0300
#define MTU3_EP0_SENDSTALL            BIT25
#define MTU3_EP0_SENTSTALL            BIT22
#define MTU3_EP0_DPHTX                BIT20
#define MTU3_EP0_DATAEND              BIT19
#define MTU3_EP0_TXPKTRDY             BIT18
#define MTU3_EP0_SETUPPKTRDY          BIT17
#define MTU3_EP0_RXPKTRDY             BIT16
#define MTU3_EP0_W1C                 (BIT22 | BIT17 | BIT16)
#define MTU3_EP0_INTR                 BIT0
#define MTU3_SETUPEND_INTR            BIT16
#define MTU3_EP_DMAREQEN              BIT29
#define MTU3_EP_SENTSTALL             BIT22
#define MTU3_EP_SENDSTALL             BIT21
#define MTU3_EP_PKTRDY                BIT16
#define MTU3_EP_MAX_PACKET_MASK       0x07FF
#define MTU3_EP_FIFO_SEG_SHIFT        16
#define MTU3_EP_FIFO_ADDR_SHIFT       4

// Queue Management Unit: one active GPD followed by a software owned sentinel.
#define MTU3_QCR0                    0x0400
#define MTU3_QCR1                    0x0404
#define MTU3_QCR3                    0x040C
#define MTU3_QFCR                    0x0428
#define MTU3_TXQHIAR(Ep)             (0x0480 + (Ep) * 4)
#define MTU3_RXQHIAR(Ep)             (0x04C0 + (Ep) * 4)
#define MTU3_TXQCSR(Ep)              (0x0500 + (Ep) * 0x10)
#define MTU3_RXQCSR(Ep)              (0x0600 + (Ep) * 0x10)
#define MTU3_TXQCPR(Ep)              (0x0508 + (Ep) * 0x10)
#define MTU3_RXQCPR(Ep)              (0x0608 + (Ep) * 0x10)
#define MTU3_QISAR0                  0x0700
#define MTU3_QISAR1                  0x0710
#define MTU3_TQERRIR0                 0x0780
#define MTU3_RQERRIR0                 0x07C0
#define MTU3_RQERRIR1                 0x07D0
#define MTU3_Q_ACTIVE                BIT15
#define MTU3_Q_STOP                  BIT2
#define MTU3_Q_START                 BIT0
#define MTU3_GPD_HWO                 BIT0
#define MTU3_GPD_ZLP                 BIT6
#define MTU3_GPD_IOC                 BIT7
#define MTU3_GPD_OLD_ZLP             BIT29
#define MTU3_GPD_RX_LEN_SHIFT        16
#define MTU3_GPD_RX_LEN_GEN2_SHIFT   12
#define MTU3_GPD_OLD_LEN_MASK        0xFFFF
#define MTU3_GPD_GEN2_LEN_MASK       0xFFFFF

// Hardware capability and control registers.
#define MTU3_CAP_TXFIFO              0x0C08
#define MTU3_CAP_RXFIFO              0x0C0C
#define MTU3_CAP_EPINFO              0x0C10
#define MTU3_MISC_CTRL               0x0C84
#define MTU3_VBUS_ON                 BIT1
#define MTU3_VBUS_FORCE              BIT0
#define MTU3_DEVICE_CONF             0x0800
#define MTU3_EP_RST                  0x0804
#define MTU3_EPCTL_LPM               0x0828
#define MTU3_LINK_INTR_ENABLE        0x0850
#define MTU3_LINK_INTR               0x0854
#define MTU3_DEV_ADDR_MASK           (0x7FU << 24)
#define MTU3_DEV_ADDR_SHIFT          24
#define MTU3_SPEED_MASK              0x07
#define MTU3_SPEED_FULL              1
#define MTU3_SPEED_HIGH              3
#define MTU3_USB3_CONFIG             0x141C
#define MTU3_POWER_MANAGEMENT        0x2404
#define MTU3_COMMON_INTR_ENABLE      0x2418
#define MTU3_COMMON_INTR             0x241C
#define MTU3_LINK_RESET_INFO         0x2424
#define MTU3_USB2_TEST_MODE          0x2414
#define MTU3_FORCE_FS                BIT5
#define MTU3_FORCE_HS                BIT4
#define MTU3_SOFT_CONN               BIT6
#define MTU3_HS_ENABLE               BIT5
#define MTU3_SUSPENDM_ENABLE         BIT0
#define MTU3_INTR_DISCONNECT         BIT5
#define MTU3_INTR_CONNECT            BIT4
#define MTU3_INTR_RESET              BIT2
#define MTU3_INTR_RESUME             BIT1
#define MTU3_INTR_SUSPEND            BIT0
#define MTU3_INTR_LPM_RESUME         BIT9

// IPPC: device/host power, port role and clock readiness.
#define MTU3_IP_HOST_POWER           0x0004
#define MTU3_IP_DEV_POWER            0x0008
#define MTU3_IP_STATUS1              0x0010
#define MTU3_IP_STATUS2              0x0014
#define MTU3_IP_DEV_CAP              0x0028
#define MTU3_IP_U3_PORT              0x0030
#define MTU3_IP_U2_PORT              0x0050
#define MTU3_IP_DEV_RESET            0x0098
#define MTU3_IP_VERSION              0x00A4
#define MTU3_IP_POWER_DOWN           BIT0
#define MTU3_PORT_DISABLE            BIT0
#define MTU3_PORT_POWER_DOWN         BIT1
#define MTU3_PORT_HOST               BIT2
#define MTU3_PORT_VBUS_VALID         BIT9
#define MTU3_PORT_IDDIG              BIT12
#define MTU3_PORT_FORCE_IDDIG        BIT11
#define MTU3_IP_CLOCK_READY          (BIT10 | BIT8 | BIT0)
#define MTU3_IP_U2_READY             BIT0
#define MTU3_GEN2_VERSION            0x1003

#endif
