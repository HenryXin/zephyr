.. zephyr:board:: weact_at32f4_core

Overview
********

The WeAct Studio AT32F403A Core Board (BlackPill V1.0) is a compact development
board built around the Artery Technology AT32F403ACGU7 ARM Cortex-M4F MCU.

Hardware
********

- Artery Technology AT32F403ACGU7 (ARM Cortex-M4F up to 240 MHz, QFN48)
- 1024 KB internal Flash, 96 KB default SRAM (configurable up to 224 KB)
- 8 MHz HSE crystal (PD0/PD1) and 32.768 kHz LSE crystal (PC14/PC15)
- Blue user LED on PC13 (active-low)
- User button (KEY) on PA0 (active-low, internal pull-up)
- BOOT0 and NRST push-buttons
- USB Type-C connector on PA11/PA12
- 5-pin SWD header (3.3V, SWDIO/PA13, SWCLK/PA14, GND, NRST)

Supported Features
==================

- Clock control (CRM: 8 MHz HEXT -> 240 MHz PLL SCLK, 120 MHz APB1/APB2)
- Pin control (IOMUX/GPIO)
- GPIO (GPIOA, GPIOB, GPIOC, GPIOD; polling)
- USART1 console on PA9 (TX) / PA10 (RX) at 115200 8N1

Building
********

.. zephyr-app-commands::
   :zephyr-app: samples/hello_world
   :board: weact_at32f4_core
   :goals: build
