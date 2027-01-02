#pragma once

#include <stdint.h>

#define LAUNCHER_MIN_RUNNING_DUTY_PERCENT 10
#define LAUNCHER_MAX_SPIN_GAIN_PERCENT 50

typedef struct {
    uint8_t upper_duty_percent;
    uint8_t lower_duty_percent;
} launcher_mixer_output_t;

// Converts user-facing speed/spin into bounded wheel duties. Positive spin
// means topspin (lower wheel faster); negative spin means backspin (upper
// wheel faster). The differential is reduced near the duty boundaries so
// the requested mean speed is preserved without independently clipping a
// wheel. A zero speed always stops both wheels.
launcher_mixer_output_t launcher_mixer_calculate(uint8_t speed_percent,
                                                  int8_t spin_percent,
                                                  uint8_t gain_percent);
