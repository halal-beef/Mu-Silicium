#include <Library/ClockImplLib.h>

STATIC CONST UINT32 m26M[]    = { 0 };

STATIC CONST UINT32 mUsbParents[] = { 0, 11, 12, 13 };

MTK_CLOCK_DESC      gClocks[] = {
  {
    .Id = 0,
    .Name = "clk26m",
    .Type = ClockTypeFixed,
    .Fixed = 26000000
  },
  {
    .Id         = 1,
    .Name       = "ufs_sel",
    .Controller = ClkTopCkGen,
    .Type       = ClockTypeMuxGate,
    .MuxGate    =
    { .MuxOffset    = 0xC0,
      .SetOffset    = 0xC4,
      .ClearOffset  = 0xC8,
      .UpdateOffset = 8,
      .MuxShift     = 0,
      .MuxWidth     = 3,
      .GateShift    = 7,
      .UpdateShift  = 13,
      .Parents      = m26M,
      .ParentCount  = 1
    }
  },
  {
    .Id         = 2,
    .Name       = "aes_ufsfde_sel",
    .Controller = ClkTopCkGen,
    .Type       = ClockTypeMuxGate,
    .MuxGate    =
    { .MuxOffset    = 0xB0,
      .SetOffset    = 0xB4,
      .ClearOffset  = 0xB8,
      .UpdateOffset = 8,
      .MuxShift     = 24,
      .MuxWidth     = 3,
      .GateShift    = 31,
      .UpdateShift  = 12,
      .Parents      = m26M,
      .ParentCount  = 1
    }
  },
  {
    .Id         = 3,
    .Name       = "ufsao_unipro_tx_sym",
    .Controller = ClkUfsAo,
    .Type       = ClockTypeGate,
    .Gate =
    {
      .SetOffset = 8,
      .ClearOffset = 12,
      .StatusOffset = 4,
      .GateShift = 0,
      .Parent = 0
    }
  },
  { .Id         = 4,
    .Name       = "ufsao_unipro_rx_sym0",
    .Controller = ClkUfsAo,
    .Type       = ClockTypeGate,
    .Gate =
    {
      .SetOffset = 8,
      .ClearOffset = 12,
      .StatusOffset = 4,
      .GateShift = 1,
      .Parent = 0
    }
  },
  { .Id         = 5,
    .Name       = "ufsao_unipro_rx_sym1",
    .Controller = ClkUfsAo,
    .Type       = ClockTypeGate,
    .Gate =
    {
      .SetOffset = 8,
      .ClearOffset = 12,
      .StatusOffset = 4,
      .GateShift = 2,
      .Parent = 0
    }
  },
  { .Id         = 6,
    .Name       = "ufsao_unipro_sys",
    .Controller = ClkUfsAo,
    .Type       = ClockTypeGate,
    .Gate =
    {
      .SetOffset = 8,
      .ClearOffset = 12,
      .StatusOffset = 4,
      .GateShift = 3,
      .Parent = 1
    }
  },
  { .Id         = 7,
    .Name       = "ufsao_unipro_phy_sap",
    .Controller = ClkUfsAo,
    .Type       = ClockTypeGate,
    .Gate =
    {
      .SetOffset = 8,
      .ClearOffset = 12,
      .StatusOffset = 4,
      .GateShift = 8,
      .Parent = 0
    }
  },
  { .Id         = 8,
    .Name       = "ufspdn_ufshci_ufs",
    .Controller = ClkUfsPdn,
    .Type       = ClockTypeGate,
    .Gate =
    {
      .SetOffset = 8,
      .ClearOffset = 12,
      .StatusOffset = 4,
      .GateShift = 0,
      .Parent = 1
    }
  },
  { .Id         = 9,
    .Name       = "ufspdn_ufshci_aes",
    .Controller = ClkUfsPdn,
    .Type       = ClockTypeGate,
    .Gate =
    {
      .SetOffset = 8,
      .ClearOffset = 12,
      .StatusOffset = 4,
      .GateShift = 1,
      .Parent = 2
    }
  },
  // clk-mt6886.c: UNIVPLL and its USB parent dividers. Preserve the PCW;
  // enabling a USB gate does not reprogram a shared PLL's frequency.
  {
    .Id = 10, .Name = "univpll", .Controller = ClkApMixed,
    .Type = ClockTypePll,
    .Pll = { .BaseOffset = 0x308, .PowerOffset = 0x314,
             .EnMask = 0xFF000001, .ResetBarMask = BIT23,
             .PostDivOffset = 0x30C, .PostDivShift = 24,
             .PcwOffset = 0x30C, .PcwBits = 22, .PcwiBits = 8,
             .FMax = 3800000000ULL, .FMin = 1500000000ULL, .Parent = 0 }
  },
  { .Id = 11, .Name = "univpll_d5_d4", .Type = ClockTypeFactors,
    .Factor = { .Parent = 10, .Mult = 1, .Div = 20 } },
  { .Id = 12, .Name = "univpll_d6_d4", .Type = ClockTypeFactors,
    .Factor = { .Parent = 10, .Mult = 1, .Div = 24 } },
  { .Id = 13, .Name = "univpll_d5_d2", .Type = ClockTypeFactors,
    .Factor = { .Parent = 10, .Mult = 1, .Div = 10 } },
  {
    .Id = 14, .Name = "usb_sel", .Controller = ClkTopCkGen,
    .Type = ClockTypeMuxGate,
    .MuxGate = { .MuxOffset = 0x80, .SetOffset = 0x84, .ClearOffset = 0x88,
                 .UpdateOffset = 0x08, .MuxShift = 24, .MuxWidth = 2,
                 .GateShift = 31, .UpdateShift = 0,
                 .Parents = mUsbParents, .ParentCount = ARRAY_SIZE (mUsbParents) }
  },
  {
    .Id = 15, .Name = "ssusb_xhci_sel", .Controller = ClkTopCkGen,
    .Type = ClockTypeMuxGate,
    .MuxGate = { .MuxOffset = 0x90, .SetOffset = 0x94, .ClearOffset = 0x98,
                 .UpdateOffset = 0x08, .MuxShift = 0, .MuxWidth = 2,
                 .GateShift = 7, .UpdateShift = 1,
                 .Parents = mUsbParents, .ParentCount = ARRAY_SIZE (mUsbParents) }
  },
  // clk-mt6886-peri.c: PERAO1 USB gates (write-one set/clear).
  {
    .Id = 16, .Name = "perao_usb_sys", .Controller = ClkPeriCfgAo,
    .Type = ClockTypeGate,
    .Gate = { .SetOffset = 0x30, .ClearOffset = 0x34, .StatusOffset = 0x14,
              .GateShift = 2, .Parent = 14 }
  },
  {
    .Id = 17, .Name = "perao_usb_xhci", .Controller = ClkPeriCfgAo,
    .Type = ClockTypeGate,
    .Gate = { .SetOffset = 0x30, .ClearOffset = 0x34, .StatusOffset = 0x14,
              .GateShift = 3, .Parent = 15 }
  },
  {
    .Id = 18, .Name = "perao_usb_bus", .Controller = ClkPeriCfgAo,
    .Type = ClockTypeGate,
    // PERI AXI parent is shared with storage. Keep its existing selection.
    .Gate = { .SetOffset = 0x30, .ClearOffset = 0x34, .StatusOffset = 0x14,
              .GateShift = 5, .Parent = 0 }
  },

};
UINTN gClockCount = ARRAY_SIZE (gClocks);
