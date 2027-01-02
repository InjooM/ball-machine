#include <assert.h>
#include <stdio.h>

#include "launcher_mixer.h"

static void expect_mix(uint8_t speed,
                       int8_t spin,
                       uint8_t gain,
                       uint8_t expected_upper,
                       uint8_t expected_lower)
{
    launcher_mixer_output_t output =
        launcher_mixer_calculate(speed, spin, gain);
    assert(output.upper_duty_percent == expected_upper);
    assert(output.lower_duty_percent == expected_lower);
}

int main(void)
{
    expect_mix(0, 100, 30, 0, 0);
    expect_mix(50, 0, 30, 50, 50);
    expect_mix(50, 100, 30, 35, 65);
    expect_mix(50, -100, 30, 65, 35);
    expect_mix(75, 100, 30, 52, 98);

    // Spin authority is reduced near each duty boundary to preserve mean
    // speed without clipping either wheel.
    expect_mix(90, 100, 30, 80, 100);
    expect_mix(100, 100, 30, 100, 100);
    expect_mix(10, 100, 30, 10, 10);
    expect_mix(5, 100, 30, 10, 10);

    // Invalid wire values are bounded defensively.
    expect_mix(150, 127, 80, 100, 100);
    expect_mix(50, 127, 80, 25, 75);

    puts("launcher mixer tests passed");
    return 0;
}
