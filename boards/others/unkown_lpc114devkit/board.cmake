# SPDX-FileCopyrightText: Copyright The Zephyr Project Contributors
# SPDX-License-Identifier: Apache-2.0

# Segger device name for the LPC1114/302. The NanoM0 probe is an
# onboard J-Link, and the target connection is SWD.
board_runner_args(jlink "--device=LPC1114/302")

include(${ZEPHYR_BASE}/boards/common/jlink.board.cmake)
