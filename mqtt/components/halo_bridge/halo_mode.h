/* SPDX-License-Identifier: GPL-3.0-only */
/* Added 2026-12-31: the lamp as one number, for home automation that shows it as one choice
 * (a Loxone mood, a select). Without ESPHome, so tests/check.sh can run it.
 *
 * Bit 0 front, bit 1 back, bit 2 Auto: 0 off, 1 front, 2 back, 3 both, 5 to 7 the same in Auto.
 * 4 is a command only: Auto with the zones lit, both if none. -1: unknown.
 *
 * A controller that keeps its own copy of the lamp and hears the states late (Loxone) sees each
 * step on the way with the separate states: Auto takes 5 to 10 s to confirm, the zones and Auto
 * come one by one, and each step it shows can go back out as a command. Here:
 * - the state is one value. After a command it shows what was asked, once commands have stopped
 *   for QUIET_MS, until the lamp shows it, the remote changes the lamp, or PENDING_MS go by;
 * - a command asking for a state shown in the last ECHO_MS, and not the current one, may be the
 *   controller's late echo of it. It's held until the state has stayed the same for DEFER_MS: a
 *   controller that echoes an old state echoes the current one right after, and that drops it.
 *   An unknown state (-1) counts as off there: a controller shows it as off.
 */
#pragma once

#include <cstdint>

#include "halo_lamp.h"

namespace esphome {
namespace halo_bridge {

class HaloMode {
 public:
  static constexpr int MAX = 7;
  static constexpr int AUTO = 4;
  static constexpr uint32_t QUIET_MS = 2000;
  static constexpr uint32_t PENDING_MS = 15000;  // Auto took 5 to 10 s to confirm on the bench
  static constexpr uint32_t ECHO_MS = 4000;
  static constexpr uint32_t DEFER_MS = 3000;

  /* APPLY: send it, then commanded(). SAME: the lamp shows it, or it's on its way.
   * WAIT: held as a possible echo; tick() gives it back unless something drops it. */
  enum Outcome : uint8_t { APPLY, SAME, WAIT };

  /* A target's mode. Off whatever Auto says. */
  static int of(const halo_lamp_t &lamp);
  /* What a mode command asks for. 4: Auto with the zones of current, both if none lit. */
  static int resolve(int mode, int current);

  /* A mode command, already resolved. */
  Outcome command(uint32_t now, int mode);
  /* A target sent to the lamp, by a mode command or another one. */
  void commanded(uint32_t now, int target);
  /* A report from the S3. remote: the remote changed the lamp. failed: the lamp didn't answer. */
  void reported(const halo_known_t &k, bool remote, bool failed);
  /* The radio went offline: nothing is known. */
  void forget();
  /* Each loop. Returns a held command now due, or -1. */
  int tick(uint32_t now);
  /* A held command dropped since the last call, or -1. */
  int take_dropped();

  int shown() const { return this->shown_; }  // what the state says
  int current() const { return this->target_ >= 0 ? this->target_ : this->lamp_; }

 protected:
  void drop_held_();
  bool recent_(uint32_t now, int mode) const;

  int lamp_{-1};    // what the reports say
  int target_{-1};  // asked for, not seen yet
  bool target_failed_{false};
  uint32_t target_at_{0};
  uint32_t command_at_{0};
  bool quiet_{true};  // no command for QUIET_MS, or the remote since
  int shown_{-1};
  struct Past {
    int mode;
    uint32_t at;  // when it started to be shown
  };
  static constexpr int PAST = 4;
  Past past_[PAST]{{-1, 0}, {-1, 0}, {-1, 0}, {-1, 0}};
  int held_{-1};
  uint32_t held_at_{0};  // since when the state has stayed the same for it
  int dropped_{-1};
};

}  // namespace halo_bridge
}  // namespace esphome
