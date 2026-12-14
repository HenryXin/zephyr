.. zephyr:board:: ch32x035_core

Overview
********

The WeAct Studio CH32X035CoreBoard uses the WCH CH32X035F8U6 in a QFN20
package. The core is a QingKe V4C RV32IMAC processor. The vendor linker
script places 62 KiB of code flash at ``0x00000000`` and 20 KiB of SRAM at
``0x20000000``. There is no external crystal; the system clock is the
internal 48 MHz HSI.

Hardware
********

* QingKe V4C at 48 MHz from the internal HSI
* 62 KiB code flash and 20 KiB SRAM
* USART2 on PA2 (TX) and PA3 (RX)
* Blue LED on PB12
* USB device pins and a user key are present on the schematic and are not
  enabled in this board package

Supported Features
==================

.. zephyr:board-supported-hw::

Connections and IOs
===================

* Blue LED on PB12, active high
* USART2 TX on PA2 and RX on PA3, 115200 8N1

Programming and Debugging
*************************

The in-tree runners do not yet name a CH32X035 chip id. Build with
``west build`` and program the image with the WCH tool that matches the
board. ``west flash`` is not set up.
