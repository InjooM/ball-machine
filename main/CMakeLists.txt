idf_component_register(SRCS "ball_machine.c"
                             "pwm_channel.c"
                             "motor_control.c"
                             "vertical_motor.c"
                             "presets.c"
                             "ble_service.c"
                    INCLUDE_DIRS "."
                    PRIV_REQUIRES "driver" "bt" "nvs_flash")
