.. zephyr:board:: t5_47

Overview
********

The LILYGO T5-4.7 e-Paper is a 4.7-inch E-Ink development board based on the
Espressif ESP32-WROVER-E module (16 MB flash, 8 MB PSRAM).

It features the following integrated components:

- ESP32 (dual-core Xtensa LX6, Wi-Fi, Bluetooth Classic / BLE)
- ED047TC1 4.7-inch parallel e-paper panel (960 x 540)
- Optional capacitive touch overlay
- microSD card slot
- USB-UART (CP210x) for programming and console
- Li-Po battery connector and battery ADC
- Three user buttons

This Zephyr board definition targets the original ESP32-WROVER-E revision
(LilyGo-EPD47 ``master`` / ``T5-ePaper``), not the later ESP32-S3 variants.

Hardware
********

.. include:: ../../../espressif/common/soc-esp32-features.rst
   :start-after: espressif-soc-esp32-features

Supported Features
==================

.. zephyr:board-supported-hw::

System Requirements
*******************

.. include:: ../../../espressif/common/system-requirements.rst
   :start-after: espressif-system-requirements

Programming and Debugging
*************************

.. zephyr:board-supported-runners::

.. include:: ../../../espressif/common/building-flashing.rst
   :start-after: espressif-building-flashing

.. include:: ../../../espressif/common/board-variants.rst
   :start-after: espressif-board-variants

Debugging
=========

.. include:: ../../../espressif/common/openocd-debugging.rst
   :start-after: espressif-openocd-debugging

Sample Applications
*******************

:zephyr:code-sample:`lilygo-t5-47-ui` flutters the Zephyr kite on the e-paper
panel. :zephyr:code-sample:`lilygo-t5-47-epd` draws geometric patterns.

To build the hello_world sample:

.. zephyr-app-commands::
   :tool: west
   :app: samples/hello_world
   :board: t5_47/esp32/procpu
   :goals: build

References
**********

.. target-notes::

.. _`LilyGo-EPD47 (master)`: https://github.com/Xinyuan-LilyGO/LilyGo-EPD47/tree/master
.. _`T5-4.7 schematic`: https://github.com/Xinyuan-LilyGO/LilyGo-EPD47/blob/master/schematic/T5-4.7.pdf
.. _`Espressif ESP32-WROVER-E datasheet`: https://www.espressif.com/sites/default/files/documentation/esp32-wrover-e_esp32-wrover-ie_datasheet_en.pdf
