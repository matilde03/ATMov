#include "sensors_emulated.h"

static enum sensor_temp_mode mode = TEMP_CONSTANT;
static int16_t fixed_temp = 20;
static int16_t sine_mean = 25;
static uint16_t sine_amplitude = 5;
static uint16_t sine_period = 60;
static unsigned long sine_start;
static uint8_t presence;

void sensors_set_manual(int16_t value)
{
  fixed_temp = value;
  mode = TEMP_MANUAL;
}

void sensors_set_constant(int16_t value)
{
  fixed_temp = value;
  mode = TEMP_CONSTANT;
}

void sensors_set_sine(int16_t mean, uint16_t amplitude, uint16_t period,
                      unsigned long now)
{
  sine_mean = mean;
  sine_amplitude = amplitude;
  sine_period = period ? period : 1;
  sine_start = now;
  mode = TEMP_SINE;
}

/* Sine scaled by 1000, using quarter-wave symmetry and linear
 * interpolation between samples every 15 degrees. No libm required. */
static int32_t sine_scaled(uint32_t degrees)
{
  static const int16_t quarter[] = {0, 259, 500, 707, 866, 966, 1000};
  uint32_t i, remainder;
  int32_t value;
  int sign = 1;

  degrees %= 360;
  if(degrees >= 180) {
    degrees -= 180;
    sign = -1;
  }
  if(degrees > 90) {
    degrees = 180 - degrees;
  }
  i = degrees / 15;
  remainder = degrees % 15;
  value = quarter[i];
  if(i < 6) {
    value += ((int32_t)(quarter[i + 1] - quarter[i]) * (int32_t)remainder + 7) / 15;
  }
  return sign * value;
}

int16_t sensors_get_temperature(unsigned long now)
{
  uint32_t phase;
  int32_t delta;

  if(mode != TEMP_SINE) {
    return fixed_temp;
  }
  phase = (uint32_t)((now - sine_start) % sine_period) * 360UL / sine_period;
  delta = (int32_t)sine_amplitude * sine_scaled(phase);
  /* Round to the nearest integer, including negative values. */
  delta = (delta >= 0 ? delta + 500 : delta - 500) / 1000;
  return (int16_t)(sine_mean + delta);
}

enum sensor_temp_mode sensors_get_mode(void)
{
  return mode;
}

void sensors_set_presence(uint8_t value)
{
  presence = value ? 1 : 0;
}

uint8_t sensors_get_presence(void)
{
  return presence;
}
