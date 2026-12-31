// SPDX-License-Identifier: GPL-3.0-only
// Added 2026-12-31: the lamp as one mode (components/halo_bridge/halo_mode.h), in the sequences
// seen with Loxone, which keeps its own copy of the lamp and hears the states late.
#include <cassert>
#include <cstdio>
#include <vector>

#include "halo_mode.h"

using esphome::halo_bridge::HaloMode;

static halo_known_t lamp(int mode, bool auto_known = true) {
  halo_known_t k{};
  k.lights_known = true;
  k.lamp.power = (mode & 3) != 0;
  k.lamp.front = mode & 1;
  k.lamp.back = mode & 2;
  k.auto_known = auto_known;
  k.lamp.auto_mode = auto_known && (mode & HaloMode::AUTO);
  return k;
}

/* HaloBridge around a HaloMode: what it sends, and each value the state takes. */
struct Bridge {
  HaloMode m;
  uint32_t t{1000};
  std::vector<int> sent, shown;
  void tick() {
    const int due = m.tick(t);
    if (due >= 0 && due != m.current())
      send(due);
    if (shown.empty() || shown.back() != m.shown())
      shown.push_back(m.shown());
  }
  void run(uint32_t ms) {
    for (uint32_t e = 0; e < ms; e += 100) {
      t += 100;
      tick();
    }
  }
  HaloMode::Outcome command(int mode) {
    const int resolved = HaloMode::resolve(mode, m.current());
    const HaloMode::Outcome o = m.command(t, resolved);
    if (o == HaloMode::APPLY)
      send(resolved);
    tick();
    return o;
  }
  void send(int mode) {
    sent.push_back(mode);
    m.commanded(t, mode);
  }
  void report(int mode, bool auto_known = true, bool remote = false) {
    m.reported(lamp(mode, auto_known), remote, false);
    tick();
  }
  // Settled on mode long ago, as the bridge shows it.
  void settle(int mode) {
    report(mode);
    run(10000);
    sent.clear();
    shown = {m.shown()};
  }
};

int main() {
  // The encoding.
  halo_lamp_t l{};
  assert(HaloMode::of(l) == 0);
  l = {true, true, false, 0, 0, true};
  assert(HaloMode::of(l) == 5);
  l.power = false;  // off, whatever Auto says
  assert(HaloMode::of(l) == 0);
  l = {true, true, true, 0, 0, false};
  assert(HaloMode::of(l) == 3);
  assert(HaloMode::resolve(4, 0) == 7 && HaloMode::resolve(4, -1) == 7 && HaloMode::resolve(4, 1) == 5 &&
         HaloMode::resolve(4, 6) == 6 && HaloMode::resolve(4, 3) == 7);
  for (int m : {0, 1, 2, 3, 5, 6, 7})
    assert(HaloMode::resolve(m, 1) == m);

  {  // Nothing known until the lamp says what it shows, Auto included.
    Bridge b;
    b.tick();
    assert(b.m.shown() == -1);
    b.report(3, false);
    assert(b.m.shown() == -1);
    b.report(3);
    assert(b.m.shown() == 3);
    b.m.forget();
    b.tick();
    assert(b.m.shown() == -1);
  }
  {  // Off, then Auto from the controller: one change, with no step on the way, and one SET.
    Bridge b;
    b.settle(0);
    assert(b.command(7) == HaloMode::APPLY);
    b.run(500);
    b.report(3, false);  // the lights are through; Auto only the lamp can say
    b.run(1000);
    b.report(7);  // what it said, 6 s later on the bench
    b.run(20000);
    assert((b.sent == std::vector<int>{7}) && (b.shown == std::vector<int>{0, 7}));
  }
  {  // The controller echoes what it hears: the state of its own command changes nothing.
    Bridge b;
    b.settle(3);
    b.command(7);
    b.run(2500);
    assert(b.m.shown() == 7);
    assert(b.command(7) == HaloMode::SAME);
    b.run(20000);
    assert(b.sent == std::vector<int>{7});
  }
  {  // Auto, then off within a second (the glitch of 2026-12-31): Auto is never shown.
    Bridge b;
    b.settle(0);
    b.command(7);
    b.run(500);
    b.report(3, false);
    b.run(500);
    b.command(0);
    b.run(300);
    b.report(0);
    b.run(20000);
    assert((b.sent == std::vector<int>{7, 0}) && (b.shown == std::vector<int>{0}));
  }
  {  // The remote's dial ends Auto: shown at once, and the controller's echo changes nothing.
    Bridge b;
    b.settle(7);
    b.report(3, true, true);
    assert(b.m.shown() == 3);
    b.run(1500);
    assert(b.command(3) == HaloMode::SAME);
    b.run(20000);
    assert(b.sent.empty() && (b.shown == std::vector<int>{7, 3}));
  }
  {  // The remote's button while in Auto: the zones at once, Auto as it was until the lamp says.
    Bridge b;
    b.settle(7);
    b.report(1, false, true);
    assert(b.m.shown() == 5);
    b.report(1);
    assert(b.m.shown() == 1);
  }
  {  // The controller hears Auto after the next command: its echo of Auto is held, and its
     // echo of the state after drops it. The lamp never goes back to Auto.
    Bridge b;
    b.settle(3);
    b.command(7);
    b.run(2000);
    b.report(7);
    assert(b.m.shown() == 7);
    b.run(500);
    b.command(0);
    b.run(300);
    b.report(0);
    b.run(200);
    assert(b.command(7) == HaloMode::WAIT);
    b.run(2000);
    assert(b.m.shown() == 0);
    b.run(500);
    assert(b.command(0) == HaloMode::SAME);
    assert(b.m.take_dropped() == 7 && b.m.take_dropped() == -1);
    b.run(20000);
    assert((b.sent == std::vector<int>{7, 0}) && b.m.shown() == 0);
  }
  {  // The same, but no echo comes after: a person asked for it again, and it goes out.
    Bridge b;
    b.settle(3);
    b.command(7);
    b.run(2500);
    b.command(0);
    b.run(500);
    assert(b.command(7) == HaloMode::WAIT);
    b.run(1500);
    assert(b.m.shown() == 0 && b.sent.size() == 2);
    b.run(3000);  // DEFER_MS after the state last changed
    assert((b.sent == std::vector<int>{7, 0, 7}));
    b.report(7);
    b.run(20000);
    assert(b.m.shown() == 7 && b.m.take_dropped() == -1);
  }
  {  // Two remote presses in a row: the controller's late echo of the first is dropped.
    Bridge b;
    b.settle(3);
    b.report(2, true, true);
    b.run(300);
    b.report(3, true, true);
    b.run(1200);
    assert(b.command(2) == HaloMode::WAIT);
    b.run(500);
    assert(b.command(3) == HaloMode::SAME);
    b.run(20000);
    assert(b.sent.empty() && b.m.take_dropped() == 2 && (b.shown == std::vector<int>{3, 2, 3}));
  }
  {  // The remote is newer than a held command.
    Bridge b;
    b.settle(3);
    b.report(2, true, true);
    b.run(300);
    b.report(3, true, true);
    b.run(500);
    assert(b.command(2) == HaloMode::WAIT);
    b.report(1, true, true);
    assert(b.m.take_dropped() == 2);
    b.run(20000);
    assert(b.sent.empty() && b.m.shown() == 1);
  }
  {  // The lamp doesn't take Auto: the state comes back to what it shows after PENDING_MS.
    Bridge b;
    b.settle(3);
    b.command(7);
    b.run(500);
    b.report(3, false);
    b.run(5000);
    b.report(3);
    assert(b.m.shown() == 7);
    b.run(10000);
    assert(b.m.shown() == 3 && b.sent == std::vector<int>{7});
  }
  {  // The lamp didn't answer: the next full report is what it shows.
    Bridge b;
    b.settle(0);
    b.command(3);
    b.run(500);
    halo_known_t lost{};
    b.m.reported(lost, false, true);
    b.run(500);
    b.report(0);
    b.run(20000);
    assert((b.shown == std::vector<int>{0}) && b.sent == std::vector<int>{3});
  }
  {  // A report from before the command doesn't end it.
    Bridge b;
    b.settle(3);
    b.command(1);
    b.report(3);
    b.run(2500);
    assert(b.m.shown() == 1);
    b.report(1);
    b.run(20000);
    assert((b.shown == std::vector<int>{3, 1}));
  }
  {  // The radio comes back: the controller showed the unknown state as off, and its late echo
     // of that is held, then dropped by its echo of the state after.
    Bridge b;
    b.settle(7);
    b.m.forget();
    b.run(2000);
    assert(b.m.shown() == -1);
    b.report(7);
    b.run(500);
    assert(b.command(0) == HaloMode::WAIT);
    b.run(1000);
    assert(b.command(HaloMode::resolve(4, b.m.current())) == HaloMode::SAME);
    b.run(20000);
    assert(b.sent.empty() && b.m.take_dropped() == 0 && b.m.shown() == 7);
  }
  {  // Long after, off is a command like any other.
    Bridge b;
    b.settle(7);
    b.m.forget();
    b.run(2000);
    b.report(7);
    b.run(5000);
    assert(b.command(0) == HaloMode::APPLY && b.sent == std::vector<int>{0});
  }
  {  // Commands in a row: shown once they stop.
    Bridge b;
    b.settle(0);
    for (int m : {1, 3, 2, 3}) {
      b.command(m);
      b.run(1000);
    }
    b.report(3);
    assert(b.m.shown() == 0);
    b.run(1000);
    assert(b.m.shown() == 3);
    assert((b.sent == std::vector<int>{1, 3, 2, 3}) && (b.shown == std::vector<int>{0, 3}));
  }
  puts("OK mode");
}
