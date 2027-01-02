#include "launcher_mixer.h"

#include <stdlib.h>

static int32_t clamp_i32(int32_t value, int32_t minimum, int32_t maximum)
{
    if (value < minimum) {
        return minimum;
    }
    if (value > maximum) {
        return maximum;
    }
    return value;
}

launcher_mixer_output_t launcher_mixer_calculate(uint8_t speed_percent,
                                                  int8_t spin_percent,
                                                  uint8_t gain_percent)
{
    int32_t speed = clamp_i32(speed_percent, 0, 100);
    int32_t spin = clamp_i32(spin_percent, -100, 100);
    int32_t gain =
        clamp_i32(gain_percent, 0, LAUNCHER_MAX_SPIN_GAIN_PERCENT);

    if (speed == 0) {
        return (launcher_mixer_output_t) {0};
    }

    int32_t mean =
        speed < LAUNCHER_MIN_RUNNING_DUTY_PERCENT
            ? LAUNCHER_MIN_RUNNING_DUTY_PERCENT
            : speed;

    // The requested half-differential is speed * gain * spin, with gain
    // and spin both represented as percentages. Round to the nearest whole
    // duty percentage because the BLE/motor APIs use uint8 percentages.
    int32_t numerator = speed * gain * spin;
    int32_t half_delta =
        (numerator >= 0 ? numerator + 5000 : numerator - 5000) / 10000;

    // Keeping both duties inside [minimum, 100] while preserving their mean
    // limits the available differential near either boundary. This is the
    // high-speed spin-authority cap: at 100% mean speed only flat is
    // possible, while lower speeds have progressively more headroom.
    int32_t headroom_above = 100 - mean;
    int32_t headroom_below = mean - LAUNCHER_MIN_RUNNING_DUTY_PERCENT;
    int32_t max_half_delta =
        headroom_above < headroom_below ? headroom_above : headroom_below;
    half_delta = clamp_i32(half_delta, -max_half_delta, max_half_delta);

    return (launcher_mixer_output_t) {
        .upper_duty_percent = (uint8_t)(mean - half_delta),
        .lower_duty_percent = (uint8_t)(mean + half_delta),
    };
}
