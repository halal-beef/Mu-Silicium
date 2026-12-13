MTU3 USB Function I/O driver
==========================

Publishes EFI_USBFN_IO_PROTOCOL for the existing UsbMsdDxe function client.
Control traffic uses the EP0 FIFO; bulk traffic uses QMU with one active GPD
and a software-owned sentinel. Transfers up to 128 KiB are split into hardware
chunks so both original and Gen2 descriptor formats are supported. Each bulk
endpoint has its own DMA bounce buffer, including for short OUT requests.

The first implementation supports USB 2.0 full and high speed, control and
bulk endpoints, one configuration and one interface. It does not implement
SuperSpeed, host mode, Type-C role swaps or charger classification. Port detection
reports a data port only after attachment. CPU interrupts remain masked and the
function client polls EventHandler. StopController and ExitBootServices stop DMA
and disconnect the port.

MT6886 addresses, XS PHY tuning, SPM requests and clock selection live in
MT6886Pkg/Library/UsbfnImplLib. ClockDxe owns the clock writes. The companion
MT6368 VUSB regulator is accessed through MtkPmic, which owns the SPMI writes.
The null UsbfnImplLib returns EFI_UNSUPPORTED for other platforms.

References inspected in android_kernel_nothing_mt6886:

* drivers/usb/mtu3/mtu3_hw_regs.h: MAC and IPPC register fields.
* drivers/usb/mtu3/mtu3_core.c: endpoint/FIFO configuration and device startup.
* drivers/usb/mtu3/mtu3_qmu.c: original/Gen2 GPD layout and queue ownership.
* drivers/usb/mtu3/mtu3_gadget_ep0.c: FIFO access, W1C and control phases.
* drivers/usb/mtu3/mtu3_plat.c: SPM hardware resource requests.
* drivers/phy/mediatek/phy-mtk-xsphy.c: USB2 power and slew calibration.
* drivers/clk/mediatek/clk-mt6886.c and clk-mt6886-peri.c: clock definitions.
* arch/arm64/boot/dts/mediatek/mt6886.dts and mt6368.dtsi: resources and tuning.
* include/linux/regulator/mt6368-regulator.h: companion VUSB registers.

SamsungPkg/Drivers/UsbfnDwc3Dxe supplies the project's Function I/O conventions
and the common protocol wrappers; MTU3 controller operations are independent.

Validation
----------

Run the real core and EP0 code against mocked MMIO with ASan/UBSan:

    python3 Silicon/MediaTek/MediaTekPkg/Drivers/UsbfnMtu3Dxe/Tests/test_mtu3.py

Build the firmware:

    python3 build_uefi.py -d pacman -r DEBUG -c

On hardware, enter the existing Mass Storage menu/application and connect a USB
host. Capture the MTU3 initialization, bus reset/speed and setup log lines.
Verify descriptor enumeration first, then read an exposed disk. Hardware PHY
readiness, enumeration and sustained transfers have not yet been verified.
