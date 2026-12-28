/* SPDX-License-Identifier: GPL-3.0-only */
/* Modified 2026-12-27, 2026-12-28 (halo-bridge-mqtt): copies, wake-ups, lamp query, a lamp that applies a state on the next frame, lights set while off, Auto and favourites, polling and a lamp that stops answering. */
#include <stdio.h>

#include "check.h"
#include "halo_link.h"
#include "halo_payload.h"
#include "prng.h"

#define LAMP 0x1a2b3c4du

static const halo_link_config_t cfg = {
    .address = LAMP, .gain = 8, .retry_gain = 9, .max_attempts = 5, .retry_min_ms = 5, .retry_max_ms = 15};

/* What the S3 runs: like the remote (docs/protocol.md). */
static const halo_link_config_t remote_cfg = {.address = LAMP,
                                              .gain = 8,
                                              .retry_gain = 9,
                                              .max_attempts = 5,
                                              .retry_min_ms = 5,
                                              .retry_max_ms = 15,
                                              .copies = 3,
                                              .wake_frames = 2,
                                              .copy_gap_ms = 100,
                                              .wake_lead_ms = 4,
                                              .wake_idle_ms = 3000};

/* The same, asking the lamp what it shows. */
static halo_link_config_t with_query(void)
{
    halo_link_config_t c = remote_cfg;
    c.query_retry_ms = 30000;
    return c;
}

/* One clock for every test: a frame goes on the air after its delay and takes TX_MS. */
#define TX_MS 2u
static uint32_t now_ms = 0xfffff000u;   /* wraps early on */
static uint32_t sent_at;                /* when the frame next_tx() handed out went on the air */

static bool next_tx(halo_link_t *l, halo_link_tx_t *tx)
{
    if (!halo_link_next(l, now_ms, tx)) {
        return false;
    }
    sent_at = now_ms + tx->delay_ms;
    now_ms = sent_at + TX_MS;
    return true;
}

/* A lamp that hears, misses and ACKs like an ESB receiver: a repeat of the
 * last PID and payload is dropped but still ACKed.
 */
typedef struct {
    halo_lamp_t lamp;
    bool have_last;
    uint8_t last_pid, last_payload[2];
    unsigned applied;
    double miss, ack_loss;
    /* Like the real lamp on the bench: a state shows only when another frame
     * gets through after it, bar its power bit, which acts at once.
     */
    bool deferred;
    unsigned flashes;   /* turned on showing a light the frame doesn't want */
    bool have_pending;
    uint8_t pending[2];
    /* What the lamp puts in its ACKs (halo_link.h), prepared one frame ahead:
     * FC after FE 00, FB after FD 00, FA otherwise. Off: empty ACKs.
     */
    bool answers;
    bool have_next, have_last_data;
    uint8_t next_data[2], last_data[2];   /* for the next ACK; the last one's, which a repeat gets again */
    /* As on the bench: Auto starts on the remote's Auto frame and sets both
     * levels, to auto_levels' when given. A brightness or temperature frame
     * ends it, and the other level goes back to before Auto (measured for the
     * brightness). A favourite ends it too, and shows fav's levels.
     */
    bool in_auto, favourite;
    halo_lamp_t fav, auto_levels, before_auto;
} sim_t;

static double urand(void)
{
    return test_rand() / (TEST_RAND_MAX + 1.0);
}

static void sim_apply(sim_t *s, const uint8_t payload[2])
{
    halo_payload_t p = halo_payload_decode(payload);
    if (p.kind == HALO_PAYLOAD_AUTO) {
        if (!s->in_auto) {
            s->before_auto = s->lamp;
        }
        if (s->auto_levels.brightness) {
            s->lamp.brightness = s->auto_levels.brightness;
            s->lamp.temperature = s->auto_levels.temperature;
        }
        s->in_auto = true;
        s->favourite = false;
        return;
    }
    if (p.kind == HALO_PAYLOAD_FAVOURITE) {
        s->lamp = (halo_lamp_t){.power = p.power, .front = p.front, .back = p.back,
                                .brightness = s->fav.brightness, .temperature = s->fav.temperature};
        s->in_auto = false;
        s->favourite = true;
        return;
    }
    if (p.kind != HALO_PAYLOAD_BRIGHTNESS && p.kind != HALO_PAYLOAD_TEMPERATURE) {
        return;   /* wake-ups carry no state */
    }
    s->favourite = false;
    if (p.power && s->in_auto) {
        s->in_auto = false;
        s->lamp.brightness = s->before_auto.brightness;
        s->lamp.temperature = s->before_auto.temperature;
    }
    s->lamp.power = p.power;
    s->lamp.front = p.front;
    s->lamp.back = p.back;
    if (p.power && p.kind == HALO_PAYLOAD_BRIGHTNESS) {
        s->lamp.brightness = p.value;
    }
    if (p.power && p.kind == HALO_PAYLOAD_TEMPERATURE) {
        s->lamp.temperature = p.value;
    }
}

/* What the lamp does with a frame its ESB layer passed on. */
static void sim_take(sim_t *s, const uint8_t payload[2])
{
    if (!s->deferred) {
        sim_apply(s, payload);
        return;
    }
    if (s->have_pending) {
        s->have_pending = false;
        sim_apply(s, s->pending);
    }
    halo_payload_t p = halo_payload_decode(payload);
    bool level = p.kind == HALO_PAYLOAD_BRIGHTNESS || p.kind == HALO_PAYLOAD_TEMPERATURE;
    if (level || p.kind == HALO_PAYLOAD_AUTO || p.kind == HALO_PAYLOAD_FAVOURITE) {
        if (level) {
            if (!s->lamp.power && p.power && ((s->lamp.front && !p.front) || (s->lamp.back && !p.back))) {
                s->flashes++;
            }
            s->lamp.power = p.power;
        }
        s->pending[0] = payload[0];
        s->pending[1] = payload[1];
        s->have_pending = true;
    }
}

static uint8_t sim_lights(const sim_t *s)
{
    uint8_t mode = s->in_auto ? 0x20 : s->favourite ? 0x40 : 0x60;
    return (uint8_t)(mode | (s->lamp.power ? 0x80 : 0) | (s->lamp.front ? 0x08 : 0) | (s->lamp.back ? 0x10 : 0));
}

/* The data for the next ACK, once the lamp has taken `payload`. */
static void sim_prepare(sim_t *s, const uint8_t payload[2])
{
    s->have_next = true;
    if (payload[0] == 0xfe && payload[1] == 0) {
        s->next_data[0] = 0xfc;
        s->next_data[1] = s->lamp.temperature;
    } else if (payload[0] == 0xfd && payload[1] == 0) {
        s->next_data[0] = 0xfb;
        s->next_data[1] = s->lamp.brightness;
    } else {
        s->next_data[0] = 0xfa;
        s->next_data[1] = sim_lights(s);
    }
}

/* Someone uses the remote: it sends every state 3 times, so the lamp shows it. */
static void sim_remote(sim_t *s, const uint8_t payload[2])
{
    s->have_pending = false;
    sim_apply(s, payload);
    s->have_last = false;
    sim_prepare(s, payload);
}

/* One frame: whether the lamp ACKed it, and the ACK. */
static bool sim_exchange(sim_t *s, const halo_esb_frame_t *f, halo_esb_frame_t *ack)
{
    if (urand() < s->miss) {
        return false;
    }
    bool repeat = s->have_last && f->pid == s->last_pid && f->payload[0] == s->last_payload[0] &&
                  f->payload[1] == s->last_payload[1];
    if (!repeat) {
        s->have_last_data = s->have_next;
        s->last_data[0] = s->next_data[0];
        s->last_data[1] = s->next_data[1];
        sim_take(s, f->payload);
        s->applied++;
        sim_prepare(s, f->payload);
    }
    s->have_last = true;
    s->last_pid = f->pid;
    s->last_payload[0] = f->payload[0];
    s->last_payload[1] = f->payload[1];
    bool data = s->answers && s->have_last_data;
    *ack = (halo_esb_frame_t){.address = f->address, .pid = f->pid, .no_ack = true, .length = data ? 2 : 0,
                              .payload = {data ? s->last_data[0] : 0, data ? s->last_data[1] : 0}};
    return urand() >= s->ack_loss;
}

static bool sim_receive(sim_t *s, const halo_esb_frame_t *f)
{
    halo_esb_frame_t ack;
    return sim_exchange(s, f, &ack);
}

/* What the link would have heard: the ACK, or NULL. */
static halo_link_event_t sim_answer(halo_link_t *l, sim_t *s, const halo_esb_frame_t *f)
{
    halo_esb_frame_t ack;
    return halo_link_acked(l, sim_exchange(s, f, &ack) ? &ack : NULL);
}

/* Every field the link thinks it knows is what the lamp shows. */
static bool known_true(const halo_known_t *k, const halo_lamp_t *lamp)
{
    return (!k->lights_known ||
            (k->lamp.power == lamp->power && k->lamp.front == lamp->front && k->lamp.back == lamp->back)) &&
           (!k->brightness_known || k->lamp.brightness == lamp->brightness) &&
           (!k->temperature_known || k->lamp.temperature == lamp->temperature);
}

static bool knows_all(const halo_known_t *k)
{
    return k->lights_known && k->brightness_known && k->temperature_known;
}

static bool matches(const halo_lamp_t *lamp, const halo_lamp_t *t)
{
    if (!t->power && !t->front && !t->back) {
        return !lamp->power;   /* off with neither light keeps whatever lights the lamp had */
    }
    if (lamp->power != t->power || lamp->front != t->front || lamp->back != t->back) {
        return false;
    }
    return !t->power || (lamp->brightness == t->brightness && lamp->temperature == t->temperature);
}

/* Drive the link until it has nothing left to send; returns the last event. */
static halo_link_event_t run(halo_link_t *l, sim_t *s, unsigned *frames)
{
    halo_link_event_t last = HALO_LINK_NONE;
    halo_link_tx_t tx;
    while (next_tx(l, &tx)) {
        (*frames)++;
        halo_link_event_t e = sim_answer(l, s, &tx.frame);
        if (e != HALO_LINK_NONE) {
            last = e;
        }
    }
    return last;
}

static void test_basic(void)
{
    halo_link_t l;
    halo_link_init(&l, &cfg, 1);
    sim_t s = {0};
    halo_lamp_t t = {.power = true, .front = true, .back = true, .brightness = 0xa5, .temperature = 50};
    CHECK(halo_link_set_target(&l, &t) == HALO_LINK_NONE, "unknown lamp can't already match");
    unsigned frames = 0;
    CHECK(run(&l, &s, &frames) == HALO_LINK_DONE, "not done");
    CHECK(frames == 2 && matches(&s.lamp, &t), "want brightness + temperature frames, got %u", frames);
    CHECK(halo_link_set_target(&l, &t) == HALO_LINK_DONE, "same target again should be done at once");

    t.brightness = 0xc0;
    frames = 0;
    halo_link_set_target(&l, &t);
    CHECK(run(&l, &s, &frames) == HALO_LINK_DONE && frames == 1, "brightness-only change took %u frames", frames);

    t.power = false;   /* off: one frame, lights kept */
    frames = 0;
    halo_link_set_target(&l, &t);
    CHECK(run(&l, &s, &frames) == HALO_LINK_DONE && frames == 1, "off took %u frames", frames);
    CHECK(!s.lamp.power && s.lamp.front && s.lamp.back, "off should keep the light bits");
}

static void test_neither_light_means_off(void)
{
    halo_link_t l;
    halo_link_init(&l, &cfg, 2);
    sim_t s = {0};
    halo_lamp_t t = {.power = true, .front = false, .back = true, .brightness = 0xa5, .temperature = 10};
    unsigned frames = 0;
    halo_link_set_target(&l, &t);
    run(&l, &s, &frames);
    t.back = false;
    halo_link_set_target(&l, &t);
    run(&l, &s, &frames);
    CHECK(!s.lamp.power && s.lamp.back && !s.lamp.front, "should be off with the back light remembered");
}

static void test_pid_rules(void)
{
    halo_link_t l;
    halo_link_init(&l, &cfg, 3);
    sim_t s = {.ack_loss = 1.0};   /* the lamp hears everything but no ACK ever arrives */
    halo_lamp_t t = {.power = true, .front = true, .back = false, .brightness = 0x80, .temperature = 0};
    halo_link_set_target(&l, &t);
    halo_link_tx_t tx;
    uint8_t first_pid = 0;
    unsigned total_ms = 0;
    halo_link_event_t e = HALO_LINK_NONE;
    for (unsigned a = 1; next_tx(&l, &tx); a++) {
        if (a == 1) {
            first_pid = tx.frame.pid;
            CHECK(tx.delay_ms == 0 && tx.gain == cfg.gain, "first try should go now at the base gain");
        } else {
            CHECK(tx.frame.pid == first_pid, "retry %u changed PID", a);
            unsigned lo, hi;
            halo_link_retry_window(&cfg, a, &lo, &hi);
            CHECK(tx.delay_ms >= lo && tx.delay_ms <= hi, "try %u gap %u ms, not in %u-%u", a, tx.delay_ms, lo, hi);
            total_ms += tx.delay_ms;
            CHECK(tx.gain == (a >= 3 ? cfg.retry_gain : cfg.gain), "try %u gain %u", a, tx.gain);
        }
        CHECK(tx.attempt == a, "attempt %u reported as %u", a, tx.attempt);
        e = halo_link_result(&l, sim_receive(&s, &tx.frame));
    }
    CHECK(e == HALO_LINK_FAILED, "should give up after %u tries", cfg.max_attempts);
    CHECK(total_ms >= 200, "all tries within %u ms: one burst of interference can take them all", total_ms);
    unsigned lo, hi;
    halo_link_retry_window(&cfg, 2, &lo, &hi);
    CHECK(lo == cfg.retry_min_ms && hi == cfg.retry_max_ms, "first gap %u-%u", lo, hi);
    halo_link_retry_window(&cfg, 5, &lo, &hi);
    CHECK(lo == 27u * cfg.retry_min_ms && hi == 27u * cfg.retry_max_ms, "fourth gap %u-%u", lo, hi);
    halo_link_retry_window(&cfg, 200, &lo, &hi);
    CHECK(hi == HALO_LINK_RETRY_CAP_MS && lo <= hi, "gaps must stop growing: %u-%u", lo, hi);
    CHECK(s.applied == 1, "retries were applied %u times; the lamp should drop repeats", s.applied);
    CHECK(!l.known.lights_known && !l.known.brightness_known, "after a failure the lamp state is unknown");

    /* The next command must not reuse that PID, or the lamp would drop it. */
    s.ack_loss = 0;
    t.brightness = 0x90;
    halo_link_set_target(&l, &t);
    CHECK(next_tx(&l, &tx) && tx.frame.pid != first_pid, "new frame reused PID %u", first_pid);
    halo_link_result(&l, sim_receive(&s, &tx.frame));
}

/* A lost ACK leaves the lamp unknown, so a later target that "matches" the old
 * known state still gets sent.
 */
static void test_lost_ack_is_not_trusted(void)
{
    halo_link_t l;
    halo_link_init(&l, &cfg, 4);
    sim_t s = {0};
    halo_lamp_t a = {.power = true, .front = true, .back = true, .brightness = 0x80, .temperature = 20};
    unsigned frames = 0;
    halo_link_set_target(&l, &a);
    run(&l, &s, &frames);

    halo_lamp_t b = a;
    b.brightness = 0xf0;
    halo_link_set_target(&l, &b);
    halo_link_tx_t tx;
    next_tx(&l, &tx);
    s.ack_loss = 1.0;
    halo_link_result(&l, sim_receive(&s, &tx.frame));   /* lamp took 0xf0, we never heard */
    s.ack_loss = 0;
    CHECK(halo_link_set_target(&l, &a) == HALO_LINK_NONE, "back to A must be sent, the lamp may be at B");
    run(&l, &s, &frames);
    CHECK(matches(&s.lamp, &a), "lamp should be back at A");
}

/* A new target arriving between next() and result(): the frame on the air still counts. */
static void test_target_changes_mid_air(void)
{
    halo_link_t l;
    halo_link_init(&l, &cfg, 5);
    sim_t s = {0};
    halo_lamp_t a = {.power = true, .front = true, .back = true, .brightness = 0x80, .temperature = 20};
    unsigned frames = 0;
    halo_link_set_target(&l, &a);
    run(&l, &s, &frames);

    halo_lamp_t b = a;
    b.brightness = 0xf0;
    halo_link_set_target(&l, &b);
    halo_link_tx_t tx;
    next_tx(&l, &tx);
    halo_link_set_target(&l, &a);   /* user dragged the slider back before the frame finished */
    halo_link_result(&l, sim_receive(&s, &tx.frame));
    run(&l, &s, &frames);
    CHECK(matches(&s.lamp, &a), "lamp left at %02X, want A", s.lamp.brightness);
}

/* A target that can't be encoded is dropped, not sent. set_target never makes one, so build it by hand. */
static void test_unencodable_target(void)
{
    halo_link_t l;
    halo_link_init(&l, &cfg, 4);
    l.target = (halo_lamp_t){.power = true, .brightness = 0xa5};   /* no light to turn on */
    l.has_target = true;
    halo_link_tx_t tx;
    CHECK(!next_tx(&l, &tx) && !l.has_target && !halo_link_pending(&l), "unencodable target sent");
}

static void test_heard(void)
{
    halo_link_t l;
    halo_link_init(&l, &cfg, 6);
    sim_t s = {0};
    halo_lamp_t t = {.power = true, .front = true, .back = true, .brightness = 0x80, .temperature = 20};
    unsigned frames = 0;
    halo_link_set_target(&l, &t);
    run(&l, &s, &frames);

    halo_esb_frame_t dial = {.address = LAMP, .pid = 1, .length = 2, .payload = {0xc5, 0x9f}};
    CHECK(halo_link_heard(&l, &dial, now_ms) == HALO_LINK_REMOTE, "remote dial not reported");
    CHECK(l.known.brightness_known && l.known.lamp.brightness == 0x9f, "brightness not learned");
    CHECK(halo_link_heard(&l, &dial, now_ms) == HALO_LINK_NONE, "the remote's repeats shouldn't count again");

    halo_esb_frame_t other = dial;
    other.address = LAMP ^ 1;
    other.payload[1] = 0x50;
    CHECK(halo_link_heard(&l, &other, now_ms) == HALO_LINK_NONE, "another lamp's remote was believed");
    halo_esb_frame_t ack = {.address = LAMP, .pid = 1, .no_ack = true};
    CHECK(halo_link_heard(&l, &ack, now_ms) == HALO_LINK_NONE, "an ACK was taken as state");
    halo_esb_frame_t wake = {.address = LAMP, .length = 2, .payload = {0xff, 0x00}};
    CHECK(halo_link_heard(&l, &wake, now_ms) == HALO_LINK_NONE, "wake-up frame changed state");

    halo_esb_frame_t heart = {.address = LAMP, .length = 2, .payload = {0xc9, 0x00}};
    CHECK(halo_link_heard(&l, &heart, now_ms) == HALO_LINK_REMOTE, "favourite not reported");
    CHECK(!l.known.brightness_known && !l.known.temperature_known, "favourite should make values unknown");

    halo_esb_frame_t temp = {.address = LAMP, .length = 2, .payload = {0xc3, 0x30}};
    halo_link_heard(&l, &temp, now_ms);
    halo_esb_frame_t stream = {.address = LAMP, .length = 2, .payload = {0xfc, 0x36}};
    halo_link_heard(&l, &stream, now_ms);
    CHECK(!l.known.temperature_known && l.known.lamp.front && l.known.lamp.back,
          "auto stream should blank the values but leave the lights");

    /* The remote while HA's target is still going out: the person wins. */
    t.brightness = 0xe0;
    halo_link_set_target(&l, &t);
    CHECK(halo_link_heard(&l, &dial, now_ms) == HALO_LINK_CANCELLED, "target not cancelled by the remote");
    halo_link_tx_t tx;
    CHECK(!next_tx(&l, &tx), "still sending a cancelled target");
}

/* The remote used while a retry waits out its gap: the retry must not go out,
 * or the lamp would undo the person's change.
 */
static void test_remote_during_retry_gap(void)
{
    halo_link_t l;
    halo_link_init(&l, &cfg, 8);
    halo_lamp_t t = {.power = true, .front = true, .back = true, .brightness = 0xa5, .temperature = 50};
    halo_link_set_target(&l, &t);
    halo_link_tx_t tx;
    while (next_tx(&l, &tx)) {
        halo_link_result(&l, true);   /* settle both values first */
    }
    t.brightness = 0xc0;
    halo_link_set_target(&l, &t);
    CHECK(next_tx(&l, &tx), "nothing to send");
    halo_link_result(&l, false);
    CHECK(next_tx(&l, &tx) && tx.attempt == 2 && tx.delay_ms > 0, "no retry waiting");
    CHECK(halo_link_pending(&l), "the retry should be pending before the remote");

    halo_esb_frame_t dial = {.address = LAMP, .pid = 1, .length = 2, .payload = {0xc5, 0x60}};
    CHECK(halo_link_heard(&l, &dial, now_ms) == HALO_LINK_CANCELLED, "the remote didn't cancel");
    CHECK(!halo_link_pending(&l), "the retry is still pending after the remote");
    CHECK(halo_link_result(&l, true) == HALO_LINK_NONE && l.known.lamp.brightness == 0x60,
          "a withdrawn frame changed the known state");
    CHECK(!next_tx(&l, &tx), "still sending after the remote took over");
}

/* Random everything. The rule: once DONE is reported, the lamp matches that
 * target from then on, until a new target or a remote press replaces it.
 * Checked after every step, not just when DONE arrives.
 */
static bool same_lamp(const halo_lamp_t *a, const halo_lamp_t *b)
{
    return a->power == b->power && a->front == b->front && a->back == b->back && a->brightness == b->brightness &&
           a->temperature == b->temperature;
}

/* After boot, nothing known: the link asks like the remote, frame by frame
 * (two wake-ups, FE 00, FF 00, FD 00, FF 00, 100 ms apart, new PID each),
 * learns everything, the lamp off included, and changes nothing.
 */
static void test_query_after_boot(void)
{
    halo_link_config_t c = with_query();
    static const halo_lamp_t lamps[] = {
        {.power = true, .front = true, .back = false, .brightness = 0xe3, .temperature = 21},
        {.power = false, .front = true, .back = true, .brightness = 0x4d, .temperature = 94},
        {.power = true, .front = false, .back = true, .brightness = 0xfe, .temperature = 0},
    };
    static const uint8_t want[6][2] = {{0xff, 0x00}, {0xff, 0x00}, {0xfe, 0x00},
                                       {0xff, 0x00}, {0xfd, 0x00}, {0xff, 0x00}};
    for (unsigned k = 0; k < sizeof lamps / sizeof lamps[0]; k++) {
        halo_link_t l;
        halo_link_init(&l, &c, 20 + k);
        sim_t s = {.deferred = true, .answers = true, .lamp = lamps[k]};
        CHECK(halo_link_query_due(&l, now_ms), "lamp %u: nothing known after boot, but no question due", k);
        halo_link_tx_t tx;
        unsigned frames = 0, learned = 0;
        uint32_t prev = 0;
        uint8_t pid = 0;
        while (next_tx(&l, &tx)) {
            if (frames < 6) {
                CHECK(tx.frame.payload[0] == want[frames][0] && tx.frame.payload[1] == want[frames][1] &&
                          tx.attempt == 1,
                      "lamp %u frame %u: %02X%02X try %u", k, frames, tx.frame.payload[0], tx.frame.payload[1],
                      tx.attempt);
                if (frames) {
                    CHECK(sent_at - prev == 100, "lamp %u frame %u went %u ms after the last", k, frames,
                          sent_at - prev);
                    CHECK(tx.frame.pid == ((pid + 1u) & 3u), "lamp %u frame %u: PID %u after %u", k, frames,
                          tx.frame.pid, pid);
                }
            }
            prev = sent_at;
            pid = tx.frame.pid;
            frames++;
            halo_link_event_t e = sim_answer(&l, &s, &tx.frame);
            CHECK(e == HALO_LINK_NONE || e == HALO_LINK_LEARNED, "lamp %u: event %d while asking", k, e);
            learned += e == HALO_LINK_LEARNED;
        }
        CHECK(frames == 6, "lamp %u: %u frames to ask, want 6", k, frames);
        CHECK(learned == 3, "lamp %u: learned %u times, want 3 (lights, temperature, brightness)", k, learned);
        CHECK(knows_all(&l.known) && same_lamp(&l.known.lamp, &lamps[k]),
              "lamp %u: learned power %d front %d back %d brightness %02X temperature %u", k, l.known.lamp.power,
              l.known.lamp.front, l.known.lamp.back, l.known.lamp.brightness, l.known.lamp.temperature);
        CHECK(same_lamp(&s.lamp, &lamps[k]), "lamp %u: asking changed the lamp", k);
        CHECK(!halo_link_query_due(&l, now_ms + 3600000u), "lamp %u: asks again with everything known", k);
        halo_link_query(&l);
        CHECK(!halo_link_query_due(&l, now_ms), "lamp %u: halo_link_query() asks with everything known", k);
    }
}

/* The lamp off at the wall: no answer. A round stops after every try of its
 * first frame. Ask again 30 s later, then 60 s, ... up to 10 minutes, and
 * back to 30 s once it answers. SILENT after the second round, once; ANSWERED
 * when it answers again.
 */
static void test_query_backoff(void)
{
    halo_link_config_t c = with_query();
    halo_link_t l;
    halo_link_init(&l, &c, 31);
    sim_t s = {.miss = 1.0, .deferred = true, .answers = true,
               .lamp = {.power = true, .front = true, .back = true, .brightness = 0x90, .temperature = 50}};
    static const uint32_t waits[] = {30000, 60000, 120000, 240000, 480000, 600000, 600000};
    for (unsigned r = 0; r < sizeof waits / sizeof waits[0]; r++) {
        unsigned frames = 0;
        halo_link_event_t e = run(&l, &s, &frames);
        CHECK(frames == c.max_attempts, "round %u: %u frames, want every try of one wake-up", r, frames);
        CHECK(e == (r + 1 == HALO_LINK_SILENT_ROUNDS ? HALO_LINK_SILENT : HALO_LINK_NONE), "round %u: event %d", r,
              e);
        uint32_t end = sent_at;
        halo_link_query(&l);   /* the C3 saying hello again doesn't cut the wait short */
        CHECK(!halo_link_query_due(&l, end + waits[r] - 1), "round %u: asked again before %u ms", r, waits[r]);
        CHECK(halo_link_query_due(&l, end + waits[r]), "round %u: not asking again after %u ms", r, waits[r]);
        halo_link_tx_t tx;
        now_ms = end + waits[r] - 1;
        CHECK(!next_tx(&l, &tx), "round %u: next() sent before the wait was over", r);
        now_ms = end + waits[r];
    }
    s.miss = 0;
    unsigned frames = 0;
    CHECK(run(&l, &s, &frames) == HALO_LINK_ANSWERED, "the lamp is back: want ANSWERED");
    CHECK(knows_all(&l.known) && same_lamp(&l.known.lamp, &s.lamp), "the lamp is back but wasn't learned");

    /* A command it doesn't answer: ask at once once it's given up on, then 30 s
     * again. The round after FAILED goes unanswered too: no SILENT on top.
     */
    s.miss = 1.0;
    halo_lamp_t t = s.lamp;
    t.brightness = 0xa0;
    halo_link_set_target(&l, &t);
    CHECK(run(&l, &s, &frames) == HALO_LINK_FAILED, "an unanswered command should fail");
    CHECK(!knows_all(&l.known), "the failed command's brightness should be unknown");
    frames = 0;
    run(&l, &s, &frames);
    CHECK(frames == 0, "the failed command's questions should already be through");
    CHECK(halo_link_query_due(&l, sent_at + 30000) && !halo_link_query_due(&l, sent_at + 29999),
          "after a failed command and an unanswered round: ask again 30 s later");
}

/* Like the S3 (radio.c): asking once the remote is quiet, polling once a minute. */
static halo_link_config_t with_poll(void)
{
    halo_link_config_t c = with_query();
    c.quiet_ms = 5000;
    c.poll_ms = 60000;
    return c;
}

/* Two rounds the lamp doesn't answer, from a link that knows everything. */
static void go_silent(halo_link_t *l, sim_t *s, const halo_link_config_t *c)
{
    unsigned frames = 0;
    s->miss = 1.0;
    now_ms = sent_at + c->poll_ms;
    CHECK(run(l, s, &frames) == HALO_LINK_NONE && frames == c->max_attempts,
          "first unanswered poll: %u frames, want every try of one wake-up", frames);
    CHECK(!halo_link_query_due(l, sent_at + c->query_retry_ms - 1) && halo_link_query_due(l, sent_at + c->query_retry_ms),
          "an unanswered poll: ask again %u ms later", c->query_retry_ms);
    now_ms = sent_at + c->query_retry_ms;
    CHECK(run(l, s, &frames) == HALO_LINK_SILENT, "the second unanswered round should say SILENT");
}

/* Everything known: the lamp gets asked once nothing went on the air for
 * poll_ms, ours or the remote's. A round like the remote's read that changes
 * nothing, and puts right a remote frame we missed. Unanswered: SILENT after
 * two rounds, keeping what it last showed; ANSWERED when it's back, and once a
 * minute again.
 */
static void test_poll(void)
{
    halo_link_config_t c = with_poll();
    halo_link_t l;
    halo_link_init(&l, &c, 36);
    sim_t s = {.deferred = true, .answers = true,
               .lamp = {.power = true, .front = true, .back = false, .brightness = 0xc8, .temperature = 72}};
    unsigned frames = 0;
    run(&l, &s, &frames);
    CHECK(knows_all(&l.known) && l.known.auto_known, "setup: all known after boot");
    CHECK(!halo_link_query_due(&l, sent_at + 59999) && halo_link_query_due(&l, sent_at + 60000),
          "no poll 60 s after our last frame");

    halo_lamp_t before = s.lamp;
    now_ms = sent_at + 60000;
    frames = 0;
    CHECK(run(&l, &s, &frames) == HALO_LINK_NONE && frames == 6 && same_lamp(&s.lamp, &before),
          "a poll with nothing new: want 6 frames and no event, got %u frames", frames);

    /* The remote 30 s later: the next poll waits 60 s after it. */
    now_ms = sent_at + 30000;
    halo_esb_frame_t f = {.address = LAMP, .pid = 1, .length = 2, .payload = {0xc4, 0xa0}};
    sim_remote(&s, f.payload);
    CHECK(halo_link_heard(&l, &f, now_ms) == HALO_LINK_REMOTE, "the remote's brightness frame not taken");
    uint32_t heard = now_ms;
    CHECK(!halo_link_query_due(&l, heard + 59999) && halo_link_query_due(&l, heard + 60000),
          "no poll 60 s after the remote's frame");

    /* A remote frame we missed: the lamp shows the back only. */
    static const uint8_t missed[2] = {0x83, 0x5e};
    sim_remote(&s, missed);
    now_ms = heard + 60000;
    CHECK(run(&l, &s, &frames) == HALO_LINK_LEARNED && known_true(&l.known, &s.lamp) && knows_all(&l.known) &&
              l.known.lamp.back && !l.known.lamp.front,
          "the poll didn't put the missed frame right");

    go_silent(&l, &s, &c);
    CHECK(knows_all(&l.known) && known_true(&l.known, &s.lamp), "SILENT should keep what the lamp last showed");
    CHECK(!halo_link_query_due(&l, sent_at + 59999) && halo_link_query_due(&l, sent_at + 60000),
          "after SILENT: ask again 60 s later");
    s.miss = 0;
    now_ms = sent_at + 60000;
    CHECK(run(&l, &s, &frames) == HALO_LINK_ANSWERED, "the lamp is back: want ANSWERED");
    CHECK(!halo_link_query_due(&l, sent_at + 59999) && halo_link_query_due(&l, sent_at + 60000),
          "after ANSWERED: a poll once a minute again");
}

/* A command the lamp doesn't ACK, then it answers the questions that follow:
 * ANSWERED, so the C3 says "ready" again. Before, only a command's DONE did,
 * so the message stayed until the next command (seen on 2026-12-28). Silent
 * again, then the remote: asked once the remote is quiet, not after the backoff.
 */
static void test_answered_after_failed(void)
{
    halo_link_config_t c = with_poll();
    halo_link_t l;
    halo_link_init(&l, &c, 37);
    sim_t s = {.deferred = true, .answers = true,
               .lamp = {.power = true, .front = true, .back = true, .brightness = 0x90, .temperature = 50}};
    unsigned frames = 0;
    run(&l, &s, &frames);
    halo_lamp_t t = s.lamp;
    t.brightness = 0xa0;
    halo_link_set_target(&l, &t);
    s.miss = 1.0;
    halo_link_tx_t tx;
    halo_link_event_t e = HALO_LINK_NONE;
    while (e != HALO_LINK_FAILED && next_tx(&l, &tx)) {
        e = sim_answer(&l, &s, &tx.frame);
    }
    CHECK(e == HALO_LINK_FAILED, "setup: the command should fail");
    s.miss = 0;
    CHECK(run(&l, &s, &frames) == HALO_LINK_ANSWERED && knows_all(&l.known) && known_true(&l.known, &s.lamp),
          "the questions after FAILED were answered: want ANSWERED");

    go_silent(&l, &s, &c);
    s.miss = 0;
    now_ms = sent_at + 1000;
    halo_esb_frame_t f = {.address = LAMP, .pid = 1, .length = 2, .payload = {0xc4, 0xb0}};
    sim_remote(&s, f.payload);
    halo_link_heard(&l, &f, now_ms);
    CHECK(!halo_link_query_due(&l, now_ms + 4999) && halo_link_query_due(&l, now_ms + 5000),
          "silent, then the remote: ask once the remote is quiet");
    now_ms += 5000;
    CHECK(run(&l, &s, &frames) == HALO_LINK_ANSWERED, "...and it answers: want ANSWERED");
}

/* Silent, then a command the lamp already matches: DONE at once, from what it
 * last showed, and a round of questions right away. Unanswered: SILENT again.
 * Answered: nothing to add, DONE already said it's fine.
 */
static void test_done_while_silent(void)
{
    halo_link_config_t c = with_poll();
    for (unsigned back = 0; back < 2; back++) {
        halo_link_t l;
        halo_link_init(&l, &c, 38 + back);
        sim_t s = {.deferred = true, .answers = true,
                   .lamp = {.power = true, .front = true, .back = true, .brightness = 0x90, .temperature = 50}};
        unsigned frames = 0;
        run(&l, &s, &frames);
        go_silent(&l, &s, &c);
        s.miss = back ? 0 : 1.0;
        halo_lamp_t same = s.lamp;
        CHECK(halo_link_set_target(&l, &same) == HALO_LINK_DONE, "back %u: a command it already matches: want DONE",
              back);
        CHECK(halo_link_query_due(&l, now_ms), "back %u: after that DONE, ask at once", back);
        frames = 0;
        halo_link_event_t e = run(&l, &s, &frames);
        if (back) {
            /* One wake-up: the last round's frame went out just now. */
            CHECK(e == HALO_LINK_NONE && frames == 5, "lamp back: want 5 frames and no event, got %u, event %d",
                  frames, e);
        } else {
            CHECK(e == HALO_LINK_SILENT && frames == c.max_attempts,
                  "still not there: want SILENT after one wake-up's tries, got %u frames, event %d", frames, e);
        }
    }
}

/* The lamp's ACK data lags a state frame: in the state frame's own ACK and the
 * next one it still shows the old state. Only from the second frame without
 * state is it believed.
 */
static void test_query_stale_answers(void)
{
    halo_link_config_t c = with_query();
    halo_link_t l;
    halo_link_init(&l, &c, 32);
    halo_link_tx_t tx;
    halo_esb_frame_t ack = {.address = LAMP, .no_ack = true, .length = 2, .payload = {0xfa, 0xf0}};

    CHECK(next_tx(&l, &tx) && tx.frame.payload[0] == 0xff, "first wake-up missing");
    ack.pid = tx.frame.pid;
    CHECK(halo_link_acked(&l, &ack) == HALO_LINK_NONE && !l.known.lights_known,
          "the first frame's answer was believed");
    CHECK(next_tx(&l, &tx) && tx.frame.payload[0] == 0xff, "second wake-up missing");
    ack.pid = tx.frame.pid;
    ack.payload[1] = 0xe8;
    CHECK(halo_link_acked(&l, &ack) == HALO_LINK_LEARNED && l.known.lights_known && l.known.lamp.power &&
              l.known.lamp.front && !l.known.lamp.back,
          "the second frame's answer should say front only");

    /* The remote changes the lights while we ask: the next answer is old. */
    halo_esb_frame_t back = {.address = LAMP, .pid = 0, .length = 2, .payload = {0x83, 0x5e}};
    CHECK(halo_link_heard(&l, &back, now_ms) == HALO_LINK_REMOTE && !l.known.lamp.front && l.known.lamp.back,
          "the remote's back-only frame not taken");
    CHECK(next_tx(&l, &tx) && tx.frame.payload[0] == 0xfe, "question FE 00 missing");
    ack.pid = tx.frame.pid;
    CHECK(halo_link_acked(&l, &ack) == HALO_LINK_NONE && !l.known.lamp.front && l.known.lamp.back,
          "an answer from before the remote's frame was believed");

    /* Answers we don't understand change nothing. */
    halo_known_t before = l.known;
    static const uint8_t odd[][2] = {{0xfa, 0xf9}, {0xfa, 0xe0}, {0xfa, 0x08}, {0xfa, 0x98},
                                     {0xfb, 0x4b}, {0xfc, 101},  {0xf9, 0x10}};
    for (unsigned k = 0; k < sizeof odd / sizeof odd[0]; k++) {
        if (!next_tx(&l, &tx)) {
            now_ms = sent_at + HALO_LINK_QUERY_CAP_MS;   /* that round is over: wait for the next */
            CHECK(next_tx(&l, &tx), "question %u missing", k);
        }
        ack.pid = tx.frame.pid;
        ack.payload[0] = odd[k][0];
        ack.payload[1] = odd[k][1];
        CHECK(halo_link_acked(&l, &ack) == HALO_LINK_NONE, "answer %02X%02X was believed", odd[k][0], odd[k][1]);
    }
    CHECK(l.known.lamp.back && !l.known.lamp.front && l.known.lamp.power == before.lamp.power &&
              !l.known.brightness_known && l.known.temperature_known == before.temperature_known,
          "odd answers changed the known state");
}

/* Listening only: the remote's own questions after a zone press teach the
 * brightness its frames don't carry. The frames as heard on the bench, the
 * state frame's ACK with the old lights included.
 */
static void test_heard_remote_questions(void)
{
    halo_link_t l;
    halo_link_init(&l, &remote_cfg, 33);
    static const struct {
        uint8_t pid;
        bool ack;
        uint8_t length, p0, p1;
    } seq[] = {
        {0, false, 2, 0xff, 0x00}, {0, true, 0, 0, 0},
        {2, false, 2, 0x83, 0x5e}, {2, true, 2, 0xfa, 0xf8},
        {3, false, 2, 0x83, 0x5e}, {3, true, 0, 0, 0},
        {0, false, 2, 0x83, 0x5e}, {0, true, 0, 0, 0},
        {1, false, 2, 0xff, 0x00}, {1, true, 0, 0, 0},
        {1, false, 2, 0xff, 0x00}, {1, true, 0, 0, 0},   /* a repeat: the lamp drops it */
        {2, false, 2, 0xfe, 0x00}, {2, true, 2, 0xfa, 0xf0},
        {3, false, 2, 0xff, 0x00}, {3, true, 2, 0xfc, 0x5e},
        {0, false, 2, 0xfd, 0x00}, {0, true, 2, 0xfa, 0xf0},
        {1, false, 2, 0xff, 0x00}, {2, true, 2, 0xfb, 0x40},   /* another PID: not this frame's ACK */
        {1, true, 2, 0xfb, 0xd7},
    };
    unsigned learned = 0;
    for (unsigned k = 0; k < sizeof seq / sizeof seq[0]; k++) {
        halo_esb_frame_t f = {.address = LAMP, .pid = seq[k].pid, .no_ack = seq[k].ack, .length = seq[k].length,
                              .payload = {seq[k].p0, seq[k].p1}};
        halo_link_event_t e = halo_link_heard(&l, &f, now_ms);
        learned += e == HALO_LINK_LEARNED;
        if (k == 3) {
            CHECK(l.known.lights_known && !l.known.lamp.front && l.known.lamp.back,
                  "the state frame's own ACK (old lights) was believed");
        }
    }
    CHECK(learned == 1, "learned %u times, want once (the brightness; the frame says not in Auto)", learned);
    CHECK(l.known.auto_known && !l.known.lamp.auto_mode, "FA F0 says set by hand");
    CHECK(knows_all(&l.known) && l.known.lamp.power && !l.known.lamp.front && l.known.lamp.back &&
              l.known.lamp.brightness == 0xd7 && l.known.lamp.temperature == 0x5e,
          "after the remote's questions: power %d front %d back %d brightness %02X temperature %u",
          l.known.lamp.power, l.known.lamp.front, l.known.lamp.back, l.known.lamp.brightness,
          l.known.lamp.temperature);
}

/* A command while asking: the questions stop and the command goes out. A
 * command that leaves something unknown (off) has the lamp asked afterwards.
 */
static void test_query_yields_to_target(void)
{
    halo_link_config_t c = with_query();
    halo_link_t l;
    halo_link_init(&l, &c, 34);
    sim_t s = {.deferred = true, .answers = true,
               .lamp = {.power = true, .front = true, .back = false, .brightness = 0xc8, .temperature = 72}};
    halo_link_tx_t tx;
    CHECK(next_tx(&l, &tx), "no question after boot");
    sim_answer(&l, &s, &tx.frame);
    halo_lamp_t t = {.power = true, .front = true, .back = true, .brightness = 0x80, .temperature = 30};
    halo_link_set_target(&l, &t);
    unsigned frames = 0, questions = 0;
    halo_link_event_t last = HALO_LINK_NONE;
    while (next_tx(&l, &tx)) {
        frames++;
        questions += tx.frame.payload[0] == 0xfe || tx.frame.payload[0] == 0xfd;
        halo_link_event_t e = sim_answer(&l, &s, &tx.frame);
        last = e != HALO_LINK_NONE ? e : last;
    }
    CHECK(last == HALO_LINK_DONE && matches(&s.lamp, &t), "the command after the questions wasn't done");
    CHECK(questions == 0 && knows_all(&l.known), "%u questions in %u frames after the command, everything known: %d",
          questions, frames, knows_all(&l.known));

    halo_link_init(&l, &c, 35);
    halo_lamp_t off = {.power = false, .front = true, .back = false};
    halo_link_set_target(&l, &off);
    frames = questions = 0;
    while (next_tx(&l, &tx)) {
        frames++;
        questions += tx.frame.payload[0] == 0xfe || tx.frame.payload[0] == 0xfd;
        sim_answer(&l, &s, &tx.frame);
    }
    CHECK(!s.lamp.power && questions == 2 && knows_all(&l.known) && known_true(&l.known, &s.lamp),
          "off at boot: lamp power %d, %u questions in %u frames, everything known %d", s.lamp.power, questions,
          frames, knows_all(&l.known));
}

/* The remote sends a frame: the lamp takes it, the link hears it and the
 * lamp's ACK, then the remote's next frame comes 100 ms later.
 */
static halo_link_event_t remote_sends(halo_link_t *l, sim_t *s, uint8_t pid, uint8_t p0, uint8_t p1)
{
    halo_esb_frame_t f = {.address = LAMP, .pid = pid, .length = 2, .payload = {p0, p1}}, ack;
    bool acked = sim_exchange(s, &f, &ack);
    halo_link_event_t e = halo_link_heard(l, &f, now_ms);
    if (acked) {
        halo_link_event_t a = halo_link_heard(l, &ack, now_ms);
        e = e == HALO_LINK_NONE ? a : e;
    }
    now_ms += 100;
    return e;
}

/* The remote's own read of the lamp, as before each press: 2 wake-ups, then its questions. */
static void remote_reads(halo_link_t *l, sim_t *s, uint8_t *pid)
{
    static const uint8_t q[][2] = {{0xff, 0x00}, {0xff, 0x00}, {0xfe, 0x00}, {0xff, 0x00}, {0xfd, 0x00}, {0xff, 0x00}};
    for (unsigned k = 0; k < sizeof q / sizeof q[0]; k++) {
        remote_sends(l, s, *pid, q[k][0], q[k][1]);
        *pid = (uint8_t)((*pid + 1) & 3);
    }
}

static bool shows_auto(const halo_known_t *k)
{
    return k->auto_known && k->lamp.auto_mode;
}

/* Questions the link asks from now on, until it has nothing to send. */
static unsigned questions_now(halo_link_t *l, sim_t *s)
{
    unsigned questions = 0;
    halo_link_tx_t tx;
    while (next_tx(l, &tx)) {
        questions += tx.frame.payload[0] == 0xfe || tx.frame.payload[0] == 0xfd;
        sim_answer(l, s, &tx.frame);
    }
    return questions;
}

/* Frames the link sends of a kind, from now until it has nothing to send. */
static unsigned frames_now(halo_link_t *l, sim_t *s, uint8_t kind, unsigned *questions)
{
    unsigned n = 0;
    *questions = 0;
    halo_link_tx_t tx;
    while (next_tx(l, &tx)) {
        *questions += tx.frame.payload[0] == 0xfe || tx.frame.payload[0] == 0xfd;
        n += halo_payload_decode(tx.frame.payload).kind == kind;
        sim_answer(l, s, &tx.frame);
    }
    return n;
}

/* Auto shows in FA's mode (bench, docs/protocol.md): B8 in Auto, F8 set by
 * hand, D8 after a favourite. Our brightness or temperature frame ends Auto,
 * and the lamp puts the other level back to before Auto: the link then sends
 * the target's, so the lamp ends as the command said.
 */
static void test_auto_from_answers(void)
{
    halo_link_config_t c = with_query();
    halo_link_t l;
    halo_link_init(&l, &c, 40);
    sim_t s = {.answers = true, .in_auto = true,
               .lamp = {.power = true, .front = true, .back = true, .brightness = 0xfe, .temperature = 0x36},
               .before_auto = {.brightness = 0xf2, .temperature = 0x64}};
    unsigned questions = questions_now(&l, &s);
    CHECK(questions == 2 && knows_all(&l.known) && shows_auto(&l.known) && known_true(&l.known, &s.lamp),
          "after boot: %u questions, Auto known %d on %d", questions, l.known.auto_known, l.known.lamp.auto_mode);

    /* A temperature command in Auto, as R4 on the bench: the brightness went back to F2. */
    halo_lamp_t t = s.lamp;
    t.temperature = 0x53;
    halo_link_set_target(&l, &t);
    unsigned brightness = frames_now(&l, &s, HALO_PAYLOAD_BRIGHTNESS, &questions);
    CHECK(!s.in_auto && matches(&s.lamp, &t) && brightness > 0 && questions == 0,
          "a temperature command in Auto: lamp %02X/%u, %u brightness frames, %u questions", s.lamp.brightness,
          s.lamp.temperature, brightness, questions);
    CHECK(knows_all(&l.known) && known_true(&l.known, &s.lamp) && l.known.auto_known && !l.known.lamp.auto_mode,
          "after it: everything known, not in Auto");

    /* Set by hand now: a brightness command sends nothing else and asks nothing. */
    t.brightness = 0x90;
    halo_link_set_target(&l, &t);
    unsigned temperature = frames_now(&l, &s, HALO_PAYLOAD_TEMPERATURE, &questions);
    CHECK(matches(&s.lamp, &t) && temperature == 0 && questions == 0 && knows_all(&l.known),
          "set by hand: %u temperature frames, %u questions", temperature, questions);

    /* In Auto again, read at boot; a brightness command: the temperature went back to 53. */
    halo_link_init(&l, &c, 43);
    s.in_auto = true;
    s.before_auto = s.lamp;
    s.lamp.brightness = 0xfe;
    s.lamp.temperature = 0x36;
    questions_now(&l, &s);
    CHECK(shows_auto(&l.known) && known_true(&l.known, &s.lamp), "setup: Auto read at boot");
    t = s.lamp;
    t.brightness = 0xa0;
    halo_link_set_target(&l, &t);
    temperature = frames_now(&l, &s, HALO_PAYLOAD_TEMPERATURE, &questions);
    CHECK(!s.in_auto && matches(&s.lamp, &t) && temperature > 0 && questions == 0 && knows_all(&l.known) &&
              known_true(&l.known, &s.lamp),
          "a brightness command in Auto: lamp %02X/%u, %u temperature frames, %u questions", s.lamp.brightness,
          s.lamp.temperature, temperature, questions);
}

/* Listening to the remote, frames as on the bench. Auto (E1 01): unknown
 * until the lamp says, and the remote reads it ~3 s later. Its temperature
 * frame or the dial (C5) ends Auto, and the other level goes back to before
 * Auto: the lamp is asked once the remote has been quiet for quiet_ms, not
 * before.
 */
static void test_auto_from_the_remote(void)
{
    halo_link_config_t c = with_query();
    c.quiet_ms = 5000;
    halo_link_t l;
    halo_link_init(&l, &c, 41);
    sim_t s = {.answers = true,
               .lamp = {.power = true, .front = true, .back = true, .brightness = 0xe4, .temperature = 0x64},
               .auto_levels = {.brightness = 0xfe, .temperature = 0x36}};
    questions_now(&l, &s);
    CHECK(knows_all(&l.known) && l.known.auto_known && !l.known.lamp.auto_mode, "setup: set by hand, all known");

    uint8_t pid = 0;
    remote_reads(&l, &s, &pid);
    for (int k = 0; k < 3; k++) {
        remote_sends(&l, &s, pid, 0xe1, 0x01);
        pid = (uint8_t)((pid + 1) & 3);
    }
    CHECK(s.in_auto && !l.known.auto_known && !l.known.brightness_known && !l.known.temperature_known,
          "Auto pressed: Auto and both levels unknown");
    now_ms += 3000;
    remote_reads(&l, &s, &pid);
    CHECK(shows_auto(&l.known), "the remote's read should say Auto");
    CHECK(knows_all(&l.known) && known_true(&l.known, &s.lamp), "the remote's read should teach Auto's levels");

    /* The remote's temperature in Auto: the brightness went back, asked once it's quiet. */
    remote_reads(&l, &s, &pid);
    uint32_t last = now_ms;
    for (int k = 0; k < 3; k++) {
        remote_sends(&l, &s, pid, 0xc3, 0x30);
        pid = (uint8_t)((pid + 1) & 3);
        last = now_ms - 100;
    }
    CHECK(!s.in_auto && s.lamp.brightness == 0xe4, "the sim: the temperature should end Auto");
    CHECK(l.known.auto_known && !l.known.lamp.auto_mode && !l.known.brightness_known && l.known.temperature_known,
          "a temperature frame in Auto: not in Auto, brightness unknown");
    halo_link_tx_t tx;
    now_ms = last + 2000;
    CHECK(!halo_link_query_due(&l, now_ms) && !next_tx(&l, &tx), "asked while the remote may still talk");
    remote_sends(&l, &s, pid, 0xff, 0x00);   /* the remote again: the wait starts over */
    pid = (uint8_t)((pid + 1) & 3);
    last = now_ms - 100;
    now_ms = last + 4999;
    CHECK(!halo_link_query_due(&l, now_ms), "asked 4999 ms after the remote's last frame");
    now_ms = last + 5000;
    CHECK(halo_link_query_due(&l, now_ms), "not asked once the remote was quiet 5 s");
    unsigned questions = questions_now(&l, &s);
    CHECK(questions == 2 && knows_all(&l.known) && known_true(&l.known, &s.lamp) && l.known.lamp.brightness == 0xe4,
          "asking should read the brightness it went back to (%u questions)", questions);

    /* Auto again, then the dial: the temperature went back, asked once it's quiet. */
    remote_reads(&l, &s, &pid);
    for (int k = 0; k < 3; k++) {
        remote_sends(&l, &s, pid, 0xe1, 0x01);
        pid = (uint8_t)((pid + 1) & 3);
    }
    now_ms += 3000;
    remote_reads(&l, &s, &pid);
    CHECK(shows_auto(&l.known) && known_true(&l.known, &s.lamp), "Auto again: read by the remote");
    remote_reads(&l, &s, &pid);
    remote_sends(&l, &s, pid, 0xc5, 0xcf);
    last = now_ms - 100;
    CHECK(!s.in_auto && s.lamp.temperature == 0x30, "the sim: the dial should end Auto");
    CHECK(l.known.auto_known && !l.known.lamp.auto_mode && !l.known.temperature_known && l.known.brightness_known,
          "the dial in Auto: not in Auto, temperature unknown");
    now_ms = last + 4999;
    CHECK(!next_tx(&l, &tx), "asked before the remote was quiet");
    now_ms = last + 5000;
    questions = questions_now(&l, &s);
    CHECK(questions == 2 && knows_all(&l.known) && known_true(&l.known, &s.lamp) && l.known.lamp.temperature == 0x30,
          "asking should read the temperature it went back to (%u questions)", questions);
    now_ms += 60000;
    CHECK(questions_now(&l, &s) == 0, "asked again with everything known");
}

/* Auto on request (MQTT auto/set): the remote's frame, 3 copies, then the lamp
 * is asked quiet_ms later, as the remote reads it ~3 s after its press. Out of
 * Auto at the levels it shows: a brightness frame, then the level the lamp put
 * back.
 */
static void test_auto_on_request(void)
{
    halo_link_config_t c = with_query();
    c.quiet_ms = 5000;
    halo_link_t l;
    halo_link_init(&l, &c, 44);
    sim_t s = {.deferred = true, .answers = true,
               .lamp = {.power = true, .front = true, .back = false, .brightness = 0xc8, .temperature = 0x40},
               .auto_levels = {.brightness = 0xfe, .temperature = 0x36}};
    questions_now(&l, &s);
    CHECK(knows_all(&l.known) && l.known.auto_known && !l.known.lamp.auto_mode, "setup: set by hand, all known");

    halo_lamp_t t = l.known.lamp;
    t.auto_mode = true;
    halo_link_set_target(&l, &t);
    unsigned questions, frames = frames_now(&l, &s, HALO_PAYLOAD_AUTO, &questions);
    uint32_t done_at = now_ms;
    CHECK(frames == 3 && questions == 0 && s.in_auto && s.lamp.brightness == 0xfe,
          "Auto: %u Auto frames, %u questions, sim in Auto %d", frames, questions, s.in_auto);
    CHECK(!l.known.auto_known && !l.known.brightness_known && !l.known.temperature_known && l.known.lights_known,
          "after our Auto frame: Auto and levels unknown, lights known");
    halo_link_tx_t tx;
    now_ms = done_at + 4000;
    CHECK(!next_tx(&l, &tx), "asked before quiet_ms");
    now_ms = done_at + 5000;
    questions = questions_now(&l, &s);
    CHECK(questions == 2 && shows_auto(&l.known) && knows_all(&l.known) && known_true(&l.known, &s.lamp),
          "the lamp should be asked once (%u questions) and say Auto, with its levels", questions);

    /* The same again: already in Auto, nothing to send. */
    CHECK(halo_link_set_target(&l, &t) == HALO_LINK_DONE && !next_tx(&l, &tx), "Auto again sent something");

    /* Out of Auto at the levels it shows. */
    t = l.known.lamp;
    t.auto_mode = false;
    halo_link_set_target(&l, &t);
    unsigned brightness = frames_now(&l, &s, HALO_PAYLOAD_BRIGHTNESS, &questions);
    CHECK(!s.in_auto && matches(&s.lamp, &t) && brightness > 0 && questions == 0 && knows_all(&l.known) &&
              l.known.auto_known && !l.known.lamp.auto_mode && known_true(&l.known, &s.lamp),
          "out of Auto: sim in Auto %d, lamp %02X/%u, %u brightness frames, %u questions", s.in_auto,
          s.lamp.brightness, s.lamp.temperature, brightness, questions);

    /* Auto while off isn't sent: the target just turns it off. */
    t.power = false;
    t.auto_mode = true;
    halo_link_set_target(&l, &t);
    frames = frames_now(&l, &s, HALO_PAYLOAD_AUTO, &questions);
    CHECK(frames == 0 && !s.lamp.power && !s.in_auto, "Auto while off: %u Auto frames", frames);

    /* A lamp that ignores it: asked once, says set by hand, and nothing is sent again. */
    halo_link_init(&l, &c, 45);
    sim_t deaf = {.answers = true, .lamp = {.power = true, .front = true, .back = true, .brightness = 0xc8,
                                             .temperature = 0x40}};
    questions_now(&l, &deaf);
    t = l.known.lamp;
    t.auto_mode = true;
    halo_link_set_target(&l, &t);
    deaf.auto_levels.brightness = 0;   /* keeps its levels */
    frames = 0;
    while (next_tx(&l, &tx)) {
        frames += halo_payload_decode(tx.frame.payload).kind == HALO_PAYLOAD_AUTO;
        if (halo_payload_decode(tx.frame.payload).kind == HALO_PAYLOAD_AUTO) {
            tx.frame.payload[0] = 0xff;   /* the lamp takes it as a wake-up */
            tx.frame.payload[1] = 0x00;
        }
        sim_answer(&l, &deaf, &tx.frame);
    }
    now_ms += 5000;
    questions = questions_now(&l, &deaf);
    CHECK(frames == 3 && questions == 2 && l.known.auto_known && !l.known.lamp.auto_mode && knows_all(&l.known),
          "ignored: %u Auto frames, %u questions, Auto known %d on %d", frames, questions, l.known.auto_known,
          l.known.lamp.auto_mode);
    now_ms += 60000;
    CHECK(!next_tx(&l, &tx), "sent again after the lamp said set by hand");
}

/* A favourite's levels aren't in its frames, and the remote doesn't read the
 * lamp after it: the lamp is asked once the remote is quiet. The frames are the
 * bench's, from front only to the favourite with both lights.
 */
static void test_favourite_asks_when_quiet(void)
{
    halo_link_config_t c = with_query();
    c.quiet_ms = 5000;
    halo_link_t l;
    halo_link_init(&l, &c, 42);
    sim_t s = {.answers = true,
               .lamp = {.power = true, .front = true, .back = false, .brightness = 0xfe, .temperature = 0x36},
               .fav = {.brightness = 0xa0, .temperature = 0x50}};
    questions_now(&l, &s);
    CHECK(knows_all(&l.known), "setup: all known");

    uint8_t pid = 0;
    remote_reads(&l, &s, &pid);
    static const uint8_t press[][2] = {{0xc3, 0x36}, {0xc5, 0xfe}, {0xd1, 0x00}, {0xd1, 0x00},
                                       {0xc9, 0xf9}, {0xc9, 0xe0}, {0xc9, 0xe0}};
    for (unsigned k = 0; k < sizeof press / sizeof press[0]; k++) {
        remote_sends(&l, &s, pid, press[k][0], press[k][1]);
        pid = (uint8_t)((pid + 1) & 3);
    }
    uint32_t last = now_ms - 100;
    CHECK(l.known.lights_known && l.known.lamp.front && l.known.lamp.back && !l.known.brightness_known &&
              !l.known.temperature_known && l.known.auto_known && !l.known.lamp.auto_mode,
          "after the favourite: lights both, levels unknown, not in Auto");
    halo_link_tx_t tx;
    now_ms = last + 4999;
    CHECK(!next_tx(&l, &tx), "asked before the remote was quiet");
    now_ms = last + 5000;
    unsigned questions = questions_now(&l, &s);
    CHECK(questions == 2 && knows_all(&l.known) && known_true(&l.known, &s.lamp) &&
              l.known.lamp.brightness == 0xa0 && l.known.lamp.temperature == 0x50,
          "the favourite's levels should be read (%u questions)", questions);
    now_ms += HALO_LINK_QUERY_CAP_MS;
    CHECK(questions_now(&l, &s) == 0, "asked again with everything known");
}

static void test_soak(const halo_link_config_t *c, bool deferred, unsigned min_done, const char *name)
{
    halo_link_t l;
    halo_link_init(&l, c, 7);
    bool asks = c->query_retry_ms != 0;
    sim_t s = {.miss = 0.2, .ack_loss = 0.1, .deferred = deferred, .answers = asks};
    if (asks) {
        s.lamp = (halo_lamp_t){.front = true, .brightness = HALO_BRIGHTNESS_MIN};   /* a lamp that answers */
    }
    halo_lamp_t target = {0}, previous = {0};
    bool promised = false;
    unsigned done = 0, failed = 0, cancelled = 0, broken = 0, frames = 0, learned = 0, wrong = 0, reboots = 0;
    /* SILENT never twice without DONE or ANSWERED between; ANSWERED only after FAILED or SILENT. */
    unsigned silent = 0, answered = 0, out_of_order = 0, questions = 0, polls = 0;
    bool told_quiet = false;
    for (int step = 0; step < 50000; step++) {
        double r = urand();
        if (asks && r < 0.002) {
            /* the S3 restarts: it knows nothing, and asks */
            halo_link_init(&l, c, (uint32_t)step);
            promised = false;
            told_quiet = false;
            reboots++;
            continue;
        }
        if (r < 0.3) {
            previous = target;
            target = (halo_lamp_t){.power = urand() < 0.8, .front = urand() < 0.7, .back = urand() < 0.7,
                                   .brightness = (uint8_t)(HALO_BRIGHTNESS_MIN + test_rand() % 179),
                                   .temperature = (uint8_t)(test_rand() % 101)};
            if (!target.front && !target.back) {
                target.front = true;
            }
            promised = halo_link_set_target(&l, &target) == HALO_LINK_DONE;
            done += promised;
            told_quiet &= !promised;
        } else if (r < 0.35) {
            /* someone uses the remote; the listener hears it */
            uint8_t flags = 0x80 | (test_rand() & 1 ? 0x40 : 0) | 0x01 | (test_rand() & 1 ? 0x04 : 0x02);
            uint8_t value =
                flags & 0x04 ? (uint8_t)(HALO_BRIGHTNESS_MIN + test_rand() % 179) : (uint8_t)(test_rand() % 101);
            halo_esb_frame_t f = {.address = LAMP, .length = 2, .payload = {flags, value}};
            sim_remote(&s, f.payload);
            cancelled += halo_link_heard(&l, &f, now_ms) == HALO_LINK_CANCELLED;
            promised = false;
        } else if (r < 0.355) {
            now_ms += 4000;   /* a quiet spell: the lamp needs waking again */
        } else {
            halo_link_tx_t tx;
            /* A poll: a round started with nothing unknown, the lamp answering. */
            bool idle_and_known = knows_all(&l.known) && l.known.auto_known && !l.query_left && !l.has_target &&
                                  !l.silent && !l.silent_rounds;
            if (next_tx(&l, &tx)) {
                polls += idle_and_known && l.query_left;
                if (tx.attempt > 1 && urand() < 0.1) {
                    /* the remote during the retry gap: the radio checks pending before sending */
                    uint8_t value = (uint8_t)(HALO_BRIGHTNESS_MIN + test_rand() % 179);
                    halo_esb_frame_t f = {.address = LAMP, .length = 2, .payload = {0xc5, value}};
                    sim_remote(&s, f.payload);
                    cancelled += halo_link_heard(&l, &f, now_ms) == HALO_LINK_CANCELLED;
                    promised = false;
                    if (!halo_link_pending(&l)) {
                        continue;
                    }
                }
                frames++;
                questions += (tx.frame.payload[0] == 0xfe || tx.frame.payload[0] == 0xfd) && tx.attempt == 1;
                if (urand() < 0.1) {   /* a new target lands while this frame is on the air */
                    halo_lamp_t next = urand() < 0.5 ? previous : target;   /* half the time: dragged back */
                    previous = target;
                    target = next;
                    target.brightness = urand() < 0.5 ? target.brightness
                                                      : (uint8_t)(HALO_BRIGHTNESS_MIN + test_rand() % 179);
                    promised = halo_link_set_target(&l, &target) == HALO_LINK_DONE;
                    done += promised;
                    told_quiet &= !promised;
                }
                halo_link_event_t e = sim_answer(&l, &s, &tx.frame);
                if (e == HALO_LINK_DONE) {
                    done++;
                    promised = true;
                    told_quiet = false;
                }
                failed += e == HALO_LINK_FAILED;
                if (e == HALO_LINK_SILENT || e == HALO_LINK_ANSWERED) {
                    bool says_quiet = e == HALO_LINK_SILENT;
                    out_of_order += told_quiet == says_quiet;
                    silent += says_quiet;
                    answered += !says_quiet;
                    told_quiet = says_quiet;
                }
                told_quiet |= e == HALO_LINK_FAILED;
                if (e == HALO_LINK_LEARNED) {
                    learned++;
                    wrong += !known_true(&l.known, &s.lamp) || l.has_target;
                }
            }
        }
        broken += promised && !matches(&s.lamp, &target);
    }
    printf("  soak (%s): %u frames, %u done, %u failed, %u cancelled by the remote, %u steps with a broken promise\n",
           name, frames, done, failed, cancelled, broken);
    if (asks) {
        printf("    %u restarts, %u questions, %u polls, learned %u times from the lamp's answers, %u of them wrong; "
               "%u silent, %u answered again\n",
               reboots, questions, polls, learned, wrong, silent, answered);
        /* Most restarts get a command before the questions are through, and that teaches the state. */
        CHECK(learned > reboots / 4, "%s: asking barely learned anything (%u times, %u restarts)", name, learned,
              reboots);
    }
    CHECK(broken == 0, "%s: %u steps where the lamp didn't match a target reported DONE", name, broken);
    CHECK(wrong == 0, "%s: %u answers learned that the lamp didn't show", name, wrong);
    CHECK(out_of_order == 0, "%s: %u SILENT or ANSWERED out of order", name, out_of_order);
    CHECK(c->poll_ms ? polls > 0 : polls == 0, "%s: %u polls with poll_ms %u", name, polls, (unsigned)c->poll_ms);
    CHECK(done > min_done, "%s: soak barely did anything (%u done)", name, done);
}

/* Settle a lamp at t, then leave it alone for `quiet_ms`. */
static void settle(halo_link_t *l, sim_t *s, const halo_lamp_t *t, uint32_t quiet_ms)
{
    unsigned frames = 0;
    halo_link_set_target(l, t);
    run(l, s, &frames);
    CHECK(matches(&s->lamp, t), "setup: lamp doesn't match after %u frames", frames);
    now_ms += quiet_ms;
}

/* The bench: one frame per state is ACKed, but the lamp keeps its old lights. */
static void test_lone_frame_not_shown(void)
{
    halo_link_t l;
    halo_link_init(&l, &cfg, 12);
    sim_t s = {.deferred = true};
    halo_lamp_t t = {.power = true, .front = true, .back = false, .brightness = 0xe3, .temperature = 21};
    unsigned frames = 0;
    halo_link_set_target(&l, &t);
    run(&l, &s, &frames);
    t.front = false;
    t.back = true;
    halo_link_set_target(&l, &t);
    CHECK(run(&l, &s, &frames) == HALO_LINK_DONE, "one-frame link should believe it's done");
    CHECK(!matches(&s.lamp, &t) && s.lamp.front && !s.lamp.back,
          "the deferred lamp should still show the old lights after a lone frame");

    halo_link_init(&l, &remote_cfg, 12);
    s = (sim_t){.deferred = true};
    t.front = true;
    t.back = false;
    settle(&l, &s, &t, 10000);
    t.front = false;
    t.back = true;
    halo_link_set_target(&l, &t);
    CHECK(run(&l, &s, &frames) == HALO_LINK_DONE && matches(&s.lamp, &t), "copies didn't get the lights across");
}

/* Both lights, all off, then the back one: the lamp must not turn on with both
 * (what it remembers) and drop the front one a frame later. Same from the front
 * one to the back one, and back to both.
 */
static void test_on_with_other_lights(void)
{
    halo_link_t l;
    halo_link_init(&l, &remote_cfg, 13);
    sim_t s = {.deferred = true};
    halo_lamp_t t = {.power = true, .front = true, .back = true, .brightness = 0x80, .temperature = 20};
    settle(&l, &s, &t, 10000);
    halo_lamp_t off = t;
    off.power = off.front = off.back = false;
    settle(&l, &s, &off, 10000);
    CHECK(!s.lamp.power && s.lamp.front && s.lamp.back, "off should keep both lights");
    const struct { bool front, back; } next[] = {{false, true}, {true, false}, {true, true}, {false, true}};
    for (unsigned i = 0; i < sizeof next / sizeof next[0]; i++) {
        s.flashes = 0;
        t.front = next[i].front;
        t.back = next[i].back;
        settle(&l, &s, &t, 10000);
        CHECK(s.flashes == 0, "turning on with other lights flashed the old ones (step %u)", i);
        settle(&l, &s, &off, 10000);
    }
    /* Unknown lights: nothing to do but turn it on. */
    halo_link_init(&l, &remote_cfg, 14);
    t.front = false;
    t.back = true;
    settle(&l, &s, &t, 10000);
}

/* What the remote does after a rest, frame by frame (docs/protocol.md):
 * FF 00, FF 00 100 ms later, the state 4 ms later, then twice more 100 ms apart,
 * every frame with the next PID.
 */
static void test_remote_emission(void)
{
    halo_link_t l;
    halo_link_init(&l, &remote_cfg, 9);
    sim_t s = {.deferred = true};
    halo_lamp_t t = {.power = true, .front = true, .back = false, .brightness = 0xe3, .temperature = 21};
    unsigned frames = 0;
    halo_link_set_target(&l, &t);
    run(&l, &s, &frames);
    CHECK(frames == 2 + 3 + 3 && matches(&s.lamp, &t), "unknown lamp: wake-ups + 2 states x 3, got %u frames", frames);
    now_ms += 10000;

    t.front = false;
    t.back = true;
    CHECK(halo_link_set_target(&l, &t) == HALO_LINK_NONE, "lights change not sent");
    static const uint8_t want[5][2] = {{0xff, 0x00}, {0xff, 0x00}, {0x85, 0xe3}, {0x85, 0xe3}, {0x85, 0xe3}};
    static const unsigned gap[5] = {0, 100, 4, 100, 100};
    halo_link_tx_t tx;
    uint32_t prev = 0;
    uint8_t pid = 0;
    for (unsigned k = 0; k < 5; k++) {
        if (!next_tx(&l, &tx)) {
            CHECK(false, "frame %u missing", k);
            return;
        }
        CHECK(tx.frame.payload[0] == want[k][0] && tx.frame.payload[1] == want[k][1] && tx.attempt == 1,
              "frame %u: %02X%02X try %u", k, tx.frame.payload[0], tx.frame.payload[1], tx.attempt);
        if (k == 0) {
            CHECK(tx.delay_ms == 0, "the first wake-up should go at once, not after %u ms", tx.delay_ms);
        } else {
            CHECK(sent_at - prev == gap[k], "frame %u went %u ms after the last, want %u", k, sent_at - prev, gap[k]);
            CHECK(tx.frame.pid == ((pid + 1u) & 3u), "frame %u has PID %u after %u", k, tx.frame.pid, pid);
        }
        prev = sent_at;
        pid = tx.frame.pid;
        halo_link_event_t e = halo_link_result(&l, sim_receive(&s, &tx.frame));
        CHECK(e == (k == 4 ? HALO_LINK_DONE : HALO_LINK_NONE), "frame %u: event %d", k, e);
    }
    CHECK(!next_tx(&l, &tx), "more than two wake-ups and three copies");
    CHECK(matches(&s.lamp, &t), "lamp doesn't show the new lights");

    /* Still awake 1 s later: the remote sends the copies straight away (docs/protocol.md). */
    now_ms += 1000;
    t.front = true;
    halo_link_set_target(&l, &t);
    frames = 0;
    unsigned wakes = 0;
    while (next_tx(&l, &tx)) {
        frames++;
        wakes += tx.frame.payload[0] == 0xff;
        halo_link_result(&l, sim_receive(&s, &tx.frame));
    }
    CHECK(frames == 3 && wakes == 0, "awake: want 3 copies and no wake-up, got %u frames, %u wake-ups", frames, wakes);
    CHECK(matches(&s.lamp, &t), "lamp doesn't show both lights");
}

/* A lost ACK: that copy is retried with its PID (dropped by the lamp as a
 * repeat), and still three different PIDs go out.
 */
static void test_copies_survive_lost_acks(void)
{
    halo_link_t l;
    halo_link_init(&l, &remote_cfg, 10);
    sim_t s = {.deferred = true};
    halo_lamp_t t = {.power = true, .front = true, .back = true, .brightness = 0xa0, .temperature = 40};
    settle(&l, &s, &t, 100);
    t.back = false;
    halo_link_set_target(&l, &t);
    halo_link_tx_t tx;
    uint8_t pids[3];
    unsigned copies = 0, retries = 0, applied = s.applied;
    halo_link_event_t e = HALO_LINK_NONE;
    while (next_tx(&l, &tx)) {
        s.ack_loss = copies == 1 && tx.attempt == 1 ? 1.0 : 0.0;
        if (tx.attempt == 1 && copies < 3) {
            pids[copies++] = tx.frame.pid;
        }
        retries += tx.attempt > 1;
        e = halo_link_result(&l, sim_receive(&s, &tx.frame));
    }
    CHECK(e == HALO_LINK_DONE && copies == 3 && retries == 1, "want 3 copies + 1 retry, got %u + %u", copies, retries);
    CHECK(pids[0] != pids[1] && pids[1] != pids[2] && pids[0] != pids[2], "copies share a PID: %u %u %u", pids[0],
          pids[1], pids[2]);
    CHECK(s.applied - applied == 3, "the lamp should take 3 copies and drop the retry, took %u", s.applied - applied);
    CHECK(matches(&s.lamp, &t), "lamp doesn't show the new lights");
}

/* The lamp drops a repeat of its last frame, the remote's included: after
 * hearing the remote, our next frame takes the PID after the remote's.
 */
static void test_pid_follows_the_remote(void)
{
    halo_link_t l;
    halo_link_init(&l, &remote_cfg, 11);
    sim_t s = {.deferred = true};
    halo_lamp_t t = {.power = true, .front = true, .back = true, .brightness = 0xa0, .temperature = 40};
    settle(&l, &s, &t, 10000);
    for (uint8_t pid = 0; pid < 4; pid++) {
        halo_esb_frame_t poll = {.address = LAMP, .pid = pid, .length = 2, .payload = {0xff, 0x00}};
        CHECK(halo_link_heard(&l, &poll, now_ms) == HALO_LINK_NONE, "the remote's wake-up changed state");
        t.brightness = (uint8_t)(0xa1 + pid);
        halo_link_set_target(&l, &t);
        halo_link_tx_t tx;
        CHECK(next_tx(&l, &tx) && tx.frame.pid == ((pid + 1u) & 3u), "after the remote's PID %u ours is %u", pid,
              tx.frame.pid);
        halo_link_result(&l, sim_receive(&s, &tx.frame));
        unsigned frames = 0;
        run(&l, &s, &frames);
        now_ms += 10000;
    }
    CHECK(matches(&s.lamp, &t), "lamp left behind");
}

/* The same target again while its copies go out must not cut them short;
 * the remote mid-way withdraws the rest.
 */
static void test_copies_and_targets(void)
{
    halo_link_t l;
    halo_link_init(&l, &remote_cfg, 13);
    sim_t s = {.deferred = true};
    halo_lamp_t t = {.power = true, .front = true, .back = true, .brightness = 0xa0, .temperature = 40};
    settle(&l, &s, &t, 100);

    t.front = false;
    halo_link_set_target(&l, &t);
    halo_link_tx_t tx;
    CHECK(next_tx(&l, &tx) && halo_link_result(&l, sim_receive(&s, &tx.frame)) == HALO_LINK_NONE,
          "first copy reported done");
    CHECK(halo_link_set_target(&l, &t) == HALO_LINK_NONE, "the same target again cut the copies short");
    unsigned frames = 0;
    CHECK(run(&l, &s, &frames) == HALO_LINK_DONE && frames == 2, "want 2 more copies, got %u", frames);
    CHECK(matches(&s.lamp, &t), "lamp doesn't show the new lights");

    t.front = true;
    halo_link_set_target(&l, &t);
    CHECK(next_tx(&l, &tx), "nothing sent");
    halo_link_result(&l, sim_receive(&s, &tx.frame));
    halo_esb_frame_t dial = {.address = LAMP, .pid = 1, .length = 2, .payload = {0xc5, 0x60}};
    sim_remote(&s, dial.payload);
    CHECK(halo_link_heard(&l, &dial, now_ms) == HALO_LINK_CANCELLED, "the remote didn't cancel the copies");
    CHECK(!next_tx(&l, &tx), "copies still going out after the remote took over");
    CHECK(s.lamp.brightness == 0x60, "the remote's change was undone");
}

int main(void)
{
    test_srand(11);
    test_basic();
    test_neither_light_means_off();
    test_pid_rules();
    test_lost_ack_is_not_trusted();
    test_target_changes_mid_air();
    test_unencodable_target();
    test_heard();
    test_remote_during_retry_gap();
    test_lone_frame_not_shown();
    test_on_with_other_lights();
    test_remote_emission();
    test_copies_survive_lost_acks();
    test_pid_follows_the_remote();
    test_copies_and_targets();
    test_query_after_boot();
    test_query_backoff();
    test_poll();
    test_answered_after_failed();
    test_done_while_silent();
    test_query_stale_answers();
    test_heard_remote_questions();
    test_query_yields_to_target();
    test_auto_from_answers();
    test_auto_from_the_remote();
    test_favourite_asks_when_quiet();
    test_auto_on_request();
    test_soak(&cfg, false, 1000, "one frame per state");
    test_soak(&remote_cfg, true, 300, "like the remote, lamp as on the bench");
    halo_link_config_t asking = with_query();
    test_soak(&asking, true, 300, "like the remote, asking the lamp");
    halo_link_config_t polling = asking;
    polling.poll_ms = 3000;   /* shorter than the soak's quiet spells, so polls come often */
    test_soak(&polling, true, 300, "like the remote, asking the lamp and polling");
    return check_report("test_link");
}
