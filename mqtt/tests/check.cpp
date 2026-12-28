// SPDX-License-Identifier: GPL-3.0-only
#include <cassert>
#include <cmath>
#include <array>
#include <algorithm>
#include <cstdio>
#include "halo_payload.h"
#include "halo_levels.h"
struct HaloBridge {
bool online_=true,address_=true,synced_=true,pairing_=false,levels_=false,dirty_=false;
std::array<bool,2> zone_on_{};
halo_known_t reported_{};
halo_lamp_t want_{};
int sent_kelvin_=0;
int observed(int field) const;
bool apply_level(int field,int value);
bool lamp_auto() const;  // Added 2026-12-28
void ack(){reported_={want_,true,true,true};dirty_=false;}
};
int main(){
 HaloBridge b;
 for(int i=0;i<4;i++)assert(b.observed(i)==-1);
 assert(!b.apply_level(3,4000));
 b.apply_level(1,1);b.ack();assert(b.observed(1)==1&&b.observed(0)==0);
 // Modified 2026-12-27: what was sent comes back exactly (it used to be off by up to 1 % and 75 K).
 for(int i=1;i<=100;i++){b.apply_level(2,i);b.ack();assert(b.observed(1)==1&&b.observed(0)==0);assert(b.observed(2)==i);}
 for(int i=2700;i<=6500;i++){b.apply_level(3,i);b.ack();assert(b.observed(3)==i);}
 // Set with the remote (or after a restart): the roundest value of the step, and that value
 // sent back as a command lands on the same step, so a state fed back never moves the lamp.
 b.sent_kelvin_=0;
 for(int t=0;t<=HALO_TEMPERATURE_WARM;t++){
  b.reported_.lamp.temperature=(uint8_t)t;int k=b.observed(3);
  assert(k>=2700&&k<=6500&&k%10==0&&halo_levels::step_for_kelvin(k)==t);
 }
 for(int k=2700;k<=6500;k+=100)assert(halo_levels::kelvin_for_step(halo_levels::step_for_kelvin(k))==k);
 for(int r=HALO_BRIGHTNESS_MIN;r<=HALO_BRIGHTNESS_MAX;r++){
  b.reported_.lamp.brightness=(uint8_t)r;int p=b.observed(2);
  assert(p>=1&&p<=100);
  uint8_t again=halo_levels::raw_for_percent(p);
  assert(abs(again-r)<=1&&halo_levels::percent_for_raw(again)==p);
 }
 b.apply_level(3,3400);b.ack();assert(b.observed(3)==3400);
 b.reported_.lamp.temperature=halo_levels::step_for_kelvin(5000);assert(b.observed(3)==5000);  // the remote moved it
 b.apply_level(2,0);b.ack();assert(!b.observed(0)&&!b.observed(1)&&!b.observed(2));
 b.apply_level(2,65);b.ack();assert(b.observed(0)==1&&b.observed(1)==0);
 // Added 2026-12-28: Auto only when the lamp said so, and only while the bridge is up.
 assert(!b.lamp_auto());
 b.reported_.lamp.auto_mode=true;assert(!b.lamp_auto());
 b.reported_.auto_known=true;assert(b.lamp_auto());
 b.synced_=false;assert(!b.lamp_auto());b.synced_=true;
 b.pairing_=true;assert(!b.apply_level(1,1));
 // Added 2026-12-28: auto/state and auto/set.
 b.pairing_=false;
 b.reported_.auto_known=false;assert(b.observed(4)==-1);
 b.reported_.auto_known=true;b.reported_.lamp.auto_mode=false;assert(b.observed(4)==0);
 b.reported_.lamp.auto_mode=true;assert(b.observed(4)==1);
 b.reported_.lamp.power=false;assert(b.observed(4)==0);b.reported_.lamp.power=true;
 b.apply_level(4,1);assert(b.want_.auto_mode&&b.dirty_);b.ack();
 b.apply_level(2,50);assert(!b.want_.auto_mode);b.ack();
 b.apply_level(4,1);b.ack();b.apply_level(4,0);assert(!b.want_.auto_mode&&b.dirty_);b.ack();
 b.apply_level(2,0);b.ack();assert(!b.apply_level(4,1));
 b.apply_level(1,1);b.ack();assert(b.apply_level(4,1)&&b.want_.back&&b.want_.power);b.ack();
 // front=1&auto=1 from off, in one pass as /api/set applies it: the front, then Auto with it.
 b.apply_level(2,0);b.ack();b.apply_level(0,1);assert(b.apply_level(4,1)&&b.want_.front&&b.want_.auto_mode);b.ack();
 b.online_=false;assert(b.observed(0)==-1&&!b.lamp_auto()&&b.observed(4)==-1);
 puts("OK");
}
