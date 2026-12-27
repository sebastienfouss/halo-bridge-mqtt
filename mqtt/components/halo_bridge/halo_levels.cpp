/* SPDX-License-Identifier: GPL-3.0-only */
/* Added 2026-12-27: see halo_levels.h. */
#include "halo_levels.h"

#include <array>
#include <cmath>
#include <cstdlib>

#include "halo_payload.h"

namespace halo_levels {

static constexpr int KELVIN_MIN = 2700;
static constexpr int KELVIN_MAX = 6500;

uint8_t step_for_kelvin(int kelvin) {
  if (kelvin < KELVIN_MIN)
    kelvin = KELVIN_MIN;
  if (kelvin > KELVIN_MAX)
    kelvin = KELVIN_MAX;
  return halo_temperature_from_mired(static_cast<uint16_t>((1000000 + kelvin / 2) / kelvin));
}

uint8_t raw_for_percent(int percent) {
  if (percent < 1)
    percent = 1;
  if (percent > 100)
    percent = 100;
  return halo_brightness_from_level(static_cast<uint8_t>((percent * 255 + 50) / 100));
}

static int roundness(int kelvin) {
  return kelvin % 100 == 0 ? 3 : kelvin % 50 == 0 ? 2 : kelvin % 10 == 0 ? 1 : 0;
}

int kelvin_for_step(uint8_t temperature) {
  // One pass over 3801 values, once: the same table for every call after.
  static std::array<int, HALO_TEMPERATURE_WARM + 1> table{};
  if (!table[0]) {
    for (int k = KELVIN_MIN; k <= KELVIN_MAX; k++) {
      int t = step_for_kelvin(k);
      int exact = static_cast<int>(std::lround(1000000.0 / halo_temperature_to_mired(static_cast<uint8_t>(t))));
      int &best = table[t];
      if (!best || roundness(k) > roundness(best) ||
          (roundness(k) == roundness(best) && std::abs(k - exact) < std::abs(best - exact)))
        best = k;
    }
  }
  return table[temperature <= HALO_TEMPERATURE_WARM ? temperature : HALO_TEMPERATURE_WARM];
}

int percent_for_raw(uint8_t raw) {
  for (int p = 1; p <= 100; p++) {
    if (raw_for_percent(p) == raw)
      return p;
  }
  int p = static_cast<int>(std::lround(halo_brightness_to_level(raw) * 100.0 / 255));
  return p < 1 ? 1 : p;
}

}  // namespace halo_levels
