# SPDX-FileCopyrightText: 2022-2023 Espressif Systems (Shanghai) CO LTD
# SPDX-License-Identifier: CC0-1.0

from typing import Callable

import pytest
from pytest_embedded_idf.dut import IdfDut


@pytest.mark.esp32
@pytest.mark.generic
def test_ball_machine(
    dut: IdfDut, log_minimum_free_heap_size: Callable[..., None]
) -> None:
    # All motors must stay off until explicitly commanded, and the BLE
    # control service must come up, before the controller is considered
    # ready.
    dut.expect('Ball machine controller starting')
    dut.expect('Upper, Lower, Feeder, and Sweep motors configured')
    dut.expect(r'Vertical angle motor configured \(not yet homed\)')
    dut.expect('BLE service started, advertising as "BallMachine"')
    dut.expect('Ball machine controller ready')
    log_minimum_free_heap_size()
