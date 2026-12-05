.. zephyr:code-sample:: lilygo-t5-47-ui
   :name: LilyGO T5-4.7 Zephyr logo
   :relevant-api: display_interface

   Flutter the Zephyr kite on the ED047TC1 panel.

Overview
********

Rocks the Zephyr kite about its tail on the 960 x 540 monochrome panel of
``t5_47/esp32/procpu``, while the wordmark stays still. The kite keeps
fluttering. The first frame is a full clear. Later frames use
:kconfig:option:`CONFIG_ED047TC1_QUICK_REDRAW` so the panel is not flashed
white between steps.

Building and Running
********************

.. zephyr-app-commands::
   :zephyr-app: samples/boards/lilygo/t5_47_ui
   :board: t5_47/esp32/procpu
   :goals: build flash

The panel shows a black Zephyr kite and wordmark inside a two-pixel border.
Console reports each flutter step at 115200 baud on the USB-UART bridge.
