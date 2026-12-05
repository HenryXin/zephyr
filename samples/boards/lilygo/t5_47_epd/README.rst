.. zephyr:code-sample:: lilygo-t5-47-epd
   :name: LilyGO T5-4.7 e-paper clear/fill
   :relevant-api: display_interface

   Clear and fill the ED047TC1 panel on the LilyGO T5-4.7 board.

Overview
********

Minimal exercise of the :dtcompatible:`eink,ed047tc1` display driver on
``t5_47/esp32/procpu``. The first driver revision bit-bangs the parallel bus
and only supports full-frame monochrome clear/fill (not grayscale LUTs or
partial updates).

Building and Running
********************

.. zephyr-app-commands::
   :zephyr-app: samples/boards/lilygo/t5_47_epd
   :board: t5_47/esp32/procpu
   :goals: build flash

The panel clears to white, then draws a border, corner boxes, crosshair, and
bars. Console reports progress at 115200 baud on the USB-UART bridge.
