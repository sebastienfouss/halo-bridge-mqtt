/* SPDX-License-Identifier: GPL-3.0-only */
/* Added 2026-12-27: the levels MQTT clients and the page send and see.
 *
 * The lamp has 101 colour temperature steps and 179 brightness steps, so a
 * value sent comes back as its step's own value: 3400 K as 3401 K, 10 % as 11 %.
 * What's shown is a value that sends the lamp to the same step, so feeding a
 * state back as a command never moves the lamp.
 */
#pragma once
#include <cstdint>

namespace halo_levels {

/* What a command sends: the same conversions apply_level() always used. */
uint8_t step_for_kelvin(int kelvin);   /* 2700..6500 K */
uint8_t raw_for_percent(int percent);  /* 1..100 % */

/* The roundest kelvin in the step: a multiple of 100 if there is one, else of
 * 50, then 10 (every step has one), the closest to the step's own value.
 */
int kelvin_for_step(uint8_t temperature);

/* The percent whose step this is. A step no percent lands on (the remote's dial
 * goes finer): the nearest percent.
 */
int percent_for_raw(uint8_t raw);

}  // namespace halo_levels
