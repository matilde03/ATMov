#ifndef SENSORS_EMULATED_H_
#define SENSORS_EMULATED_H_

#include <stdint.h>

enum sensor_temp_mode { TEMP_MANUAL, TEMP_CONSTANT, TEMP_SINE };

void sensors_set_manual(int16_t value);
void sensors_set_constant(int16_t value);
void sensors_set_sine(int16_t mean, uint16_t amplitude, uint16_t period,
                      unsigned long now);
int16_t sensors_get_temperature(unsigned long now);
enum sensor_temp_mode sensors_get_mode(void);
void sensors_set_presence(uint8_t value);
uint8_t sensors_get_presence(void);

#endif