/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "spectrum.h"
#include <stdio.h>

static int fails;

static void check(int cond, int line, const char *expr)
{
	if (!cond) {
		fails++;
		printf("FAIL %d: %s\n", line, expr);
	}
}

#define CHECK(c) check((c), __LINE__, #c)

static void test_rate(void)
{
	CHECK(spectrum_points_per_s() == 40u);
	CHECK(SPECTRUM_SETTLE_MS == 25u);
	CHECK(spectrum_sweep_ms(64) == 1600u);
	CHECK(spectrum_span_points(2) == 64u);
	CHECK(spectrum_step_hz(1) == 25000u);
}

static void test_fit_centers_vfo(void)
{
	uint32_t origin = 0;
	uint16_t used = 0;
	uint32_t center = 146520000u;

	CHECK(spectrum_fit(center, 25000u, 64u, 136000000u, 174000000u, &origin, &used));
	CHECK(used == 64u);
	CHECK(origin == center - 32u * 25000u);
	CHECK(origin + 32u * 25000u == center);
	CHECK(origin + 63u * 25000u == center + 31u * 25000u);
}

static void test_fit_clips_band_edge(void)
{
	uint32_t origin = 0;
	uint16_t used = 0;

	CHECK(spectrum_fit(136050000u, 25000u, 64u, 136000000u, 174000000u, &origin, &used));
	CHECK(origin == 136000000u);
	CHECK(origin + (uint32_t)(used - 1u) * 25000u <= 174000000u);
	CHECK(!spectrum_fit(100000000u, 25000u, 64u, 136000000u, 174000000u, &origin, &used));
	CHECK(spectrum_fit(146000000u, 25000u, 64u, 146000000u, 146010000u, &origin, &used));
	CHECK(used == 1u && origin == 146000000u);
}

static void test_sweep_cadence(void)
{
	spectrum_view_t v;
	spectrum_ctrl_t c;
	uint32_t now = 1000u, hz = 0, tunes = 0;
	int guard = 0;

	CHECK(spectrum_begin(&v, &c, 146520000u, 2, 1, 136000000u, 174000000u, now));
	CHECK(v.active && v.points == 64u && v.step_hz == 25000u);
	CHECK(v.center_hz == 146520000u);
	CHECK(spectrum_width_hz(&v) == 63u * 25000u);
	CHECK(spectrum_on_sample(&v, &c, -120, true, now, &hz) == SPECTRUM_TUNE);
	CHECK(hz == v.origin_hz);
	spectrum_tuned(&v, &c, hz, now);
	tunes = 1;
	CHECK(spectrum_on_sample(&v, &c, -90, true, now + 24u, &hz) == SPECTRUM_HOLD);
	CHECK(v.bins[0] == 0);
	while (v.sweeps < 1u && guard++ < 200) {
		now += SPECTRUM_SETTLE_MS;
		CHECK(spectrum_on_sample(&v, &c, -110, true, now, &hz) == SPECTRUM_TUNE);
		spectrum_tuned(&v, &c, hz, now);
		tunes++;
	}
	CHECK(v.sweeps == 1u);
	CHECK(now == 1000u + 64u * SPECTRUM_SETTLE_MS);
	CHECK(tunes == 65u);
	CHECK(v.bins[0] == (uint8_t)(-110 + SPECTRUM_RSSI_OFFSET));
	CHECK(v.peak_dbm == -110);
	CHECK(spectrum_tx_is_blocked() == false);
	spectrum_block_tx(true);
	CHECK(spectrum_tx_is_blocked());
	spectrum_end(&v, &c);
	spectrum_block_tx(false);
	CHECK(!v.active && !spectrum_tx_is_blocked());
}

static void test_peak_and_gap(void)
{
	spectrum_view_t v;
	spectrum_ctrl_t c;
	uint32_t hz = 0, now = 0;

	CHECK(spectrum_begin(&v, &c, 145000000u, 0, 0, 136000000u, 174000000u, now));
	CHECK(v.points == 16u && v.step_hz == 12500u);
	CHECK(spectrum_on_sample(&v, &c, 0, true, now, &hz) == SPECTRUM_TUNE);
	spectrum_tuned(&v, &c, hz, now);
	now += 25u;
	CHECK(spectrum_on_sample(&v, &c, -40, true, now, &hz) == SPECTRUM_TUNE);
	CHECK(v.bins[0] == (uint8_t)(-40 + SPECTRUM_RSSI_OFFSET));
	CHECK(v.peak_dbm == -40 && v.peak_hz == v.origin_hz);
	spectrum_tuned(&v, &c, hz, now);
	now += 25u;
	CHECK(spectrum_on_sample(&v, &c, 0, false, now, &hz) == SPECTRUM_TUNE);
	CHECK(v.bins[1] == 0);
	CHECK(v.peak_dbm == -40);
	spectrum_end(&v, &c);
}

static void test_replan_keeps_center(void)
{
	spectrum_view_t v;
	spectrum_ctrl_t c;
	uint32_t center = 446000000u;

	CHECK(spectrum_begin(&v, &c, center, 2, 1, 400000000u, 480000000u, 0));
	v.bins[0] = 40;
	CHECK(spectrum_replan(&v, &c, 2, 3, 400000000u, 480000000u, 50));
	CHECK(v.center_hz == center);
	CHECK(v.step_hz == 100000u);
	CHECK(v.bins[0] == 0);
	CHECK(v.cursor == 0 && !c.have_tune);
	CHECK(spectrum_width_hz(&v) == 63u * 100000u);
}

int main(void)
{
	test_rate();
	test_fit_centers_vfo();
	test_fit_clips_band_edge();
	test_sweep_cadence();
	test_peak_and_gap();
	test_replan_keeps_center();
	if (fails) {
		printf("%d spectrum checks failed\n", fails);
		return 1;
	}
	printf("PASS spectrum planner: 40 points/s, 25 ms settle, %u-bin trace\n", SPECTRUM_BINS);
	return 0;
}
