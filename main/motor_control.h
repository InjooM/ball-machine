// Independent duty-cycle control for the four single-direction motors:
// Upper and Lower (BTS7960) and Feeder and Sweep (XY-MOS). The Vertical Angle
// motor is handled separately by vertical_motor.h because of its direction
// interlock and position estimation.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "launcher_mixer.h"

#define DUTY_CYCLE_MAX_PERCENT_PROPULSION_MOTORS 100

typedef enum {
    MOTOR_UPPER = 0,
    MOTOR_LOWER,
    MOTOR_FEEDER,
    MOTOR_SWEEP,
    MOTOR_COUNT,
} motor_id_t;

// Configures GPIOs/LEDC timers for all four motors and starts the shared
// ramp task. Must be called once before any other motor_control_* function
// (and before vertical_motor_init(), which shares the same ramp task).
void motor_control_init(void);

// Sets the ramped duty-cycle target (0-100%) for a single motor.
void motor_control_set_duty_percent(motor_id_t motor, uint8_t duty_percent);

uint8_t motor_control_get_duty_percent(motor_id_t motor);

// Atomically updates both throwing-wheel targets from user-facing
// speed/spin controls. Spin is -100 (backspin) to +100 (topspin); gain is
// 0-50 percent and controls the maximum requested wheel differential.
void motor_control_set_launcher_mix(uint8_t speed_percent,
                                    int8_t spin_percent,
                                    uint8_t gain_percent);

uint8_t motor_control_get_launcher_speed_percent(void);
int8_t motor_control_get_launcher_spin_percent(void);
uint8_t motor_control_get_launcher_gain_percent(void);

// Ramps all four motors down to 0% (a normal, non-emergency stop).
void motor_control_stop_all(void);

// Immediately drives every motor (including the vertical motor) to 0% duty
// and latches the global emergency stop.
void motor_control_emergency_stop(void);

bool motor_control_is_emergency_stopped(void);

// Clears the emergency-stop latch. Motors stay at 0% until new duty targets
// are explicitly commanded.
void motor_control_clear_emergency_stop(void);
