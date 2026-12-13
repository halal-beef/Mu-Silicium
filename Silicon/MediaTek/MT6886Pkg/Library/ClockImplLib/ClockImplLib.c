#include <Library/ClockImplLib.h>

STATIC CONST UINT32 m26M[]    = { 0 };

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
};
UINTN gClockCount = ARRAY_SIZE (gClocks);
