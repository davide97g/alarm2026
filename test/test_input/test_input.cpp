// Test della macchina a stati dei pulsanti (ButtonFsm): scenari reali
// + confronto con evaluate_input_state() originale su sequenze casuali.
#include <unity.h>
#include <random>
#include <vector>
#include "../../lib/logic/logic.cpp"
#include "../legacy/legacy_logic.h"

void setUp() {}
void tearDown() {}

static const int64_t LONG_US = 800000; // LONG_PRESS_MS_DEFAULT

// Simula input_task(): un campione ogni 20 ms mentre i tasti sono "tracciati"
struct Bench {
    ButtonFsm fsm;
    int64_t now = 1000000;
    std::vector<InputEvent> events;
    Bench() { fsm.longPressUs = LONG_US; }
    void hold(bool a, bool b, int64_t ms) {
        for (int64_t t = 0; t < ms; t += 20) {
            InputEvent e = fsm.step(a, b, now);
            if (e != INPUT_NONE) events.push_back(e);
            now += 20000;
        }
    }
};

static void test_short_press_a() {
    Bench b;
    b.hold(true, false, 100);
    b.hold(false, false, 100);
    TEST_ASSERT_EQUAL(1, b.events.size());
    TEST_ASSERT_EQUAL(INPUT_BTN_A_SHORT, b.events[0]);
    TEST_ASSERT_TRUE(b.fsm.idle());
}

static void test_long_press_b_fires_once_while_held() {
    Bench b;
    b.hold(false, true, 2000);
    b.hold(false, false, 100);
    TEST_ASSERT_EQUAL(1, b.events.size());
    TEST_ASSERT_EQUAL(INPUT_BTN_B_LONG, b.events[0]);
}

static void test_combo_short_and_long() {
    Bench s;
    s.hold(true, true, 200);
    s.hold(false, false, 100);
    TEST_ASSERT_EQUAL(1, s.events.size());
    TEST_ASSERT_EQUAL(INPUT_BTN_AB_SHORT, s.events[0]);

    Bench l;
    l.hold(true, true, 1500);
    l.hold(false, false, 100);
    TEST_ASSERT_EQUAL(1, l.events.size());
    TEST_ASSERT_EQUAL(INPUT_BTN_AB_LONG, l.events[0]);
}

static void test_bounce_shorter_than_debounce_is_ignored() {
    ButtonFsm f;
    f.longPressUs = LONG_US;
    TEST_ASSERT_EQUAL(INPUT_NONE, f.step(true, false, 1000000));
    TEST_ASSERT_EQUAL(INPUT_NONE, f.step(false, false, 1010000)); // 10 ms < 30 ms
    TEST_ASSERT_EQUAL(INPUT_NONE, f.step(false, false, 1100000));
    TEST_ASSERT_TRUE(f.idle());
}

// Stessa sequenza grezza alle due implementazioni: eventi e stato devono coincidere
static void test_matches_original_on_random_sequences() {
    std::mt19937 rng(7);
    for (int seq = 0; seq < 3000; seq++) {
        ButtonFsm n;
        legacy::InputState o;
        n.longPressUs = o.LONG_PRESS_US = (int64_t)std::uniform_int_distribution<int>(100, 3000)(rng) * 1000;
        int64_t now = std::uniform_int_distribution<int>(0, 5)(rng) * 1000;
        bool a = false, b = false;
        for (int step = 0; step < 400; step++) {
            int r = std::uniform_int_distribution<int>(0, 9)(rng);
            if (r == 0) a = !a;
            if (r == 1) b = !b;
            if (r == 2) { a = !a; b = !b; }
            // Passi brevi (rimbalzi) e lunghi (pressioni prolungate)
            now += std::uniform_int_distribution<int>(0, 1)(rng) ? std::uniform_int_distribution<int>(1, 40000)(rng)
                                                                 : std::uniform_int_distribution<int>(1, 1500000)(rng);
            TEST_ASSERT_EQUAL(o.evaluate(a, b, now), n.step(a, b, now));
            TEST_ASSERT_EQUAL(o.idle(), n.idle());
            TEST_ASSERT_EQUAL(o._pressTimeA_us, n.pressTimeA);
            TEST_ASSERT_EQUAL(o._pressTimeB_us, n.pressTimeB);
            TEST_ASSERT_EQUAL(o._inCombo, n.inCombo);
        }
    }
}

// --- Tasti premuti durante il refresh (InputGate) ---------------------------

struct Pressed { InputEvent e; int64_t start, emit; };

// Come Bench, ma tiene anche inizio pressione e istante dell'evento
struct TimedBench {
    ButtonFsm fsm;
    int64_t now = 1000000;
    std::vector<Pressed> events;
    TimedBench() { fsm.longPressUs = LONG_US; }
    void hold(bool a, bool b, int64_t ms) {
        for (int64_t t = 0; t < ms; t += 20) {
            InputEvent e = fsm.step(a, b, now);
            if (e != INPUT_NONE) events.push_back({e, fsm.eventStartUs, now});
            now += 20000;
        }
    }
    void click(int64_t downMs = 100, int64_t upMs = 100) { hold(true, false, downMs); hold(false, false, upMs); }
};

static const int64_t REFRESH_US = 600000; // Partial refresh misurato: ~0.6 s

// Simula loop(): ogni evento accettato porta a un refresh di REFRESH_US, poi
// input_ui_updated(). L'evento resta in coda finché il loop è occupato.
static std::vector<Pressed> runLoop(const std::vector<Pressed>& evs, InputGate& gate, int64_t busyUntil = 0) {
    std::vector<Pressed> taken;
    for (const Pressed& p : evs) {
        int64_t t = p.emit > busyUntil ? p.emit : busyUntil;
        if (!gate.accept(p.e, p.start, p.emit)) continue;
        taken.push_back(p);
        busyUntil = t + REFRESH_US;
        gate.uiUpdated(busyUntil);
    }
    return taken;
}

static void test_event_start_is_press_start() {
    TimedBench b;
    int64_t t0 = b.now;
    b.click();
    TEST_ASSERT_EQUAL(1, b.events.size());
    TEST_ASSERT_EQUAL(INPUT_BTN_A_SHORT, b.events[0].e);
    TEST_ASSERT_EQUAL_INT64(t0, b.events[0].start);
    TEST_ASSERT_TRUE(b.events[0].emit > b.events[0].start);

    TimedBench l;
    int64_t t1 = l.now;
    l.hold(false, true, 1200);
    TEST_ASSERT_EQUAL(INPUT_BTN_B_LONG, l.events[0].e);
    TEST_ASSERT_EQUAL_INT64(t1, l.events[0].start);
}

// 5 click veloci: il primo fa partire il refresh, gli altri arrivano durante
// e vengono scartati. Solo quello visto a schermo conta.
static void test_fast_clicks_during_refresh_are_dropped() {
    TimedBench b;
    for (int i = 0; i < 5; i++) b.click(60, 60); // 5 click in ~0.6 s
    TEST_ASSERT_EQUAL(5, b.events.size());
    InputGate gate;
    std::vector<Pressed> taken = runLoop(b.events, gate);
    TEST_ASSERT_EQUAL(1, taken.size());
    TEST_ASSERT_EQUAL_INT64(b.events[0].start, taken[0].start);
}

// 5 click: 3 presi prima del refresh (loop occupato, nessun refresh in corso),
// 2 premuti durante il refresh: si applicano 3, si scartano 2.
static void test_clicks_taken_before_refresh_count_rest_dropped() {
    TimedBench b;
    for (int i = 0; i < 3; i++) b.click(60, 60);
    int64_t refreshStart = b.now;
    for (int i = 0; i < 2; i++) b.click(60, 60);
    TEST_ASSERT_EQUAL(5, b.events.size());

    InputGate gate;
    int taken = 0;
    for (int i = 0; i < 5; i++) {
        if (i == 3) gate.uiUpdated(refreshStart + REFRESH_US); // Refresh con i primi 3
        if (gate.accept(b.events[i].e, b.events[i].start, b.events[i].emit)) taken++;
    }
    TEST_ASSERT_EQUAL(3, taken);
}

// Un click dopo la fine del refresh passa
static void test_click_after_refresh_is_taken() {
    TimedBench b;
    b.click();
    b.hold(false, false, 700); // Aspetta la fine del refresh
    b.click();
    InputGate gate;
    TEST_ASSERT_EQUAL(2, runLoop(b.events, gate).size());
}

// Pressione lunga iniziata durante il refresh ma scattata dopo: è voluta, passa.
// Una lunga scattata mentre lo schermo si aggiorna si scarta.
static void test_long_press_uses_trigger_time() {
    InputGate gate;
    gate.uiUpdated(2000000);
    TEST_ASSERT_TRUE(gate.accept(INPUT_BTN_B_LONG, 1500000, 2300000));
    TEST_ASSERT_FALSE(gate.accept(INPUT_BTN_B_LONG, 1000000, 1800000));
    TEST_ASSERT_TRUE(gate.accept(INPUT_BTN_AB_LONG, 1500000, 2300000));
    TEST_ASSERT_FALSE(gate.accept(INPUT_BTN_AB_SHORT, 1900000, 2100000));
    TEST_ASSERT_TRUE(gate.accept(INPUT_BTN_A_SHORT, 2000000, 2100000));
}

// Il cambio minuto e la sveglia (RTC) non si scartano mai
static void test_rtc_event_never_dropped() {
    InputGate gate;
    gate.uiUpdated(INT64_MAX);
    TEST_ASSERT_TRUE(gate.accept(INPUT_RTC_WAKEUP, 0, 0));
}

int main(int, char**) {
    UNITY_BEGIN();
    RUN_TEST(test_short_press_a);
    RUN_TEST(test_long_press_b_fires_once_while_held);
    RUN_TEST(test_combo_short_and_long);
    RUN_TEST(test_bounce_shorter_than_debounce_is_ignored);
    RUN_TEST(test_matches_original_on_random_sequences);
    RUN_TEST(test_event_start_is_press_start);
    RUN_TEST(test_fast_clicks_during_refresh_are_dropped);
    RUN_TEST(test_clicks_taken_before_refresh_count_rest_dropped);
    RUN_TEST(test_click_after_refresh_is_taken);
    RUN_TEST(test_long_press_uses_trigger_time);
    RUN_TEST(test_rtc_event_never_dropped);
    return UNITY_END();
}
