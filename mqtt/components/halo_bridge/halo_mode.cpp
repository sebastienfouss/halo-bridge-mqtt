/* SPDX-License-Identifier: GPL-3.0-only */
/* Added 2026-12-31: halo_mode.h. */
#include "halo_mode.h"

namespace esphome {
namespace halo_bridge {

static int zones_of(bool power, bool front, bool back) {
  return power ? (front ? 1 : 0) | (back ? 2 : 0) : 0;
}

/* Auto only the lamp can say (halo_lamp.h): while it hasn't, it stays as it was. */
static int report_mode(const halo_known_t &k, int before) {
  if (!k.lights_known)
    return before;
  const int zones = zones_of(k.lamp.power, k.lamp.front, k.lamp.back);
  if (zones == 0)
    return 0;
  if (k.auto_known)
    return zones | (k.lamp.auto_mode ? HaloMode::AUTO : 0);
  return before < 0 ? -1 : zones | (before & HaloMode::AUTO);
}

static bool all_known(const halo_known_t &k) {
  return k.lights_known && (k.auto_known || zones_of(k.lamp.power, k.lamp.front, k.lamp.back) == 0);
}

int HaloMode::of(const halo_lamp_t &lamp) {
  const int zones = zones_of(lamp.power, lamp.front, lamp.back);
  return zones == 0 ? 0 : zones | (lamp.auto_mode ? AUTO : 0);
}

int HaloMode::resolve(int mode, int current) {
  if (mode != AUTO)
    return mode;
  const int zones = current > 0 ? current & 3 : 0;
  return AUTO | (zones ? zones : 3);
}

HaloMode::Outcome HaloMode::command(uint32_t now, int mode) {
  this->drop_held_();  // newer than it
  if (mode == this->current())
    return SAME;
  if (this->recent_(now, mode)) {
    this->held_ = mode;
    this->held_at_ = now;
    return WAIT;
  }
  return APPLY;
}

void HaloMode::commanded(uint32_t now, int target) {
  this->drop_held_();
  this->target_ = target;
  this->target_at_ = now;
  this->target_failed_ = false;
  this->command_at_ = now;
  this->quiet_ = false;
}

void HaloMode::reported(const halo_known_t &k, bool remote, bool failed) {
  this->lamp_ = report_mode(k, this->lamp_);
  if (remote) {
    // A person just used the remote: newer than any command, held or not.
    this->target_ = -1;
    this->quiet_ = true;
    this->drop_held_();
    return;
  }
  if (this->target_ < 0)
    return;
  if (failed) {
    // The S3 gave up on it: the next full report is what the lamp shows.
    this->target_failed_ = true;
    return;
  }
  if (all_known(k) && (this->lamp_ == this->target_ || this->target_failed_))
    this->target_ = -1;
}

void HaloMode::forget() {
  this->lamp_ = -1;
  this->target_ = -1;
  this->quiet_ = true;
  this->drop_held_();
}

int HaloMode::tick(uint32_t now) {
  if (this->target_ >= 0 && now - this->target_at_ >= PENDING_MS)
    this->target_ = -1;  // never seen: what the lamp shows
  if (!this->quiet_ && now - this->command_at_ >= QUIET_MS)
    this->quiet_ = true;
  const int show = this->quiet_ ? this->current() : this->shown_;
  if (show != this->shown_) {
    for (int i = PAST - 1; i > 0; i--)
      this->past_[i] = this->past_[i - 1];
    this->past_[0] = {show, now};
    this->shown_ = show;
    if (this->held_ >= 0)
      this->held_at_ = now;  // time for the controller to echo this one too
  }
  if (this->held_ < 0 || now - this->held_at_ < DEFER_MS)
    return -1;
  const int due = this->held_;
  this->held_ = -1;
  return due;
}

int HaloMode::take_dropped() {
  const int dropped = this->dropped_;
  this->dropped_ = -1;
  return dropped;
}

void HaloMode::drop_held_() {
  if (this->held_ >= 0)
    this->dropped_ = this->held_;
  this->held_ = -1;
}

bool HaloMode::recent_(uint32_t now, int mode) const {
  for (const Past &p : this->past_)
    if ((p.mode == mode || (p.mode < 0 && mode == 0)) && now - p.at < ECHO_MS)
      return true;
  return false;
}

}  // namespace halo_bridge
}  // namespace esphome
