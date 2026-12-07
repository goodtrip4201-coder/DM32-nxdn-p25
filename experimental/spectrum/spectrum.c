/* SPDX-License-Identifier: GPL-3.0-or-later */
#if defined(SPECTRUM_HOST_TEST)
#include "spectrum.h"
#else
#include "radio/spectrum.h"
#endif
#include <string.h>

#if defined(SPECTRUM_HOST_TEST) || CONFIG_SPECTRUM
static const uint16_t span_points[] = { 16u, 32u, 64u };
static const uint32_t step_hz_tab[] = { 12500u, 25000u, 50000u, 100000u, 250000u };

static volatile bool tx_block;

uint8_t spectrum_span_count(void)
{
	return (uint8_t)(sizeof span_points / sizeof span_points[0]);
}

uint8_t spectrum_step_count(void)
{
	return (uint8_t)(sizeof step_hz_tab / sizeof step_hz_tab[0]);
}

uint16_t spectrum_span_points(uint8_t index)
{
	if (index >= spectrum_span_count())
		index = (uint8_t)(spectrum_span_count() - 1u);
	return span_points[index];
}

uint32_t spectrum_step_hz(uint8_t index)
{
	if (index >= spectrum_step_count())
		index = (uint8_t)(spectrum_step_count() - 1u);
	return step_hz_tab[index];
}

uint32_t spectrum_points_per_s(void)
{
	return 1000u / SPECTRUM_SETTLE_MS;
}

uint32_t spectrum_sweep_ms(uint16_t points)
{
	return (uint32_t)points * SPECTRUM_SETTLE_MS;
}

uint32_t spectrum_width_hz(const spectrum_view_t *v)
{
	if (v == NULL || v->points < 2u || v->step_hz == 0u)
		return 0u;
	return (uint32_t)(v->points - 1u) * v->step_hz;
}

void spectrum_block_tx(bool on)
{
	__atomic_store_n(&tx_block, on, __ATOMIC_RELEASE);
}

bool spectrum_tx_is_blocked(void)
{
	return __atomic_load_n(&tx_block, __ATOMIC_ACQUIRE);
}

bool spectrum_fit(uint32_t center_hz, uint32_t step_hz, uint16_t points,
		  uint32_t lo_hz, uint32_t hi_hz, uint32_t *origin_hz, uint16_t *used)
{
	uint32_t back, origin, room;

	if (origin_hz == NULL || used == NULL || step_hz == 0u || points == 0u || lo_hz > hi_hz ||
	    center_hz < lo_hz || center_hz > hi_hz)
		return false;
	if (points > SPECTRUM_BINS)
		points = SPECTRUM_BINS;
	back = (uint32_t)(points / 2u) * step_hz;
	origin = center_hz > back ? center_hz - back : lo_hz;
	if (origin < lo_hz)
		origin = lo_hz;
	if (origin > hi_hz)
		return false;
	room = (hi_hz - origin) / step_hz;
	if (room + 1u < points)
		points = (uint16_t)(room + 1u);
	if (points == 0u)
		return false;
	*origin_hz = origin;
	*used = points;
	return true;
}

static void clear_trace(spectrum_view_t *v, spectrum_ctrl_t *c)
{
	memset(v->bins, 0, sizeof v->bins);
	v->cursor = 0;
	v->sweeps = 0;
	v->peak_hz = 0;
	v->peak_dbm = INT16_MIN;
	v->cursor_dbm = 0;
	v->cursor_hz = v->origin_hz;
	c->have_tune = false;
	c->tuned_ms = 0;
}

bool spectrum_begin(spectrum_view_t *v, spectrum_ctrl_t *c, uint32_t center_hz,
		    uint8_t span_i, uint8_t step_i, uint32_t lo_hz, uint32_t hi_hz, uint32_t now_ms)
{
	uint32_t origin = 0, step;
	uint16_t used = 0;

	(void)now_ms;
	if (v == NULL || c == NULL)
		return false;
	if (span_i >= spectrum_span_count())
		span_i = (uint8_t)(spectrum_span_count() - 1u);
	if (step_i >= spectrum_step_count())
		step_i = (uint8_t)(spectrum_step_count() - 1u);
	step = spectrum_step_hz(step_i);
	if (!spectrum_fit(center_hz, step, spectrum_span_points(span_i), lo_hz, hi_hz, &origin, &used))
		return false;
	memset(v, 0, sizeof *v);
	memset(c, 0, sizeof *c);
	v->origin_hz = origin;
	v->step_hz = step;
	v->center_hz = center_hz;
	v->points = used;
	v->span_i = span_i;
	v->step_i = step_i;
	v->active = true;
	clear_trace(v, c);
	return true;
}

bool spectrum_replan(spectrum_view_t *v, spectrum_ctrl_t *c, uint8_t span_i, uint8_t step_i,
		     uint32_t lo_hz, uint32_t hi_hz, uint32_t now_ms)
{
	spectrum_view_t next;
	spectrum_ctrl_t ctrl;
	uint32_t center;

	if (v == NULL || !v->active)
		return false;
	center = v->center_hz;
	if (!spectrum_begin(&next, &ctrl, center, span_i, step_i, lo_hz, hi_hz, now_ms))
		return false;
	*v = next;
	*c = ctrl;
	return true;
}

static void store_bin(spectrum_view_t *v, int16_t rssi_dbm, bool valid)
{
	int enc;

	if (!valid) {
		v->bins[v->cursor] = 0;
		v->cursor_dbm = 0;
		return;
	}
	enc = (int)rssi_dbm + SPECTRUM_RSSI_OFFSET;
	if (enc < 1)
		enc = 1;
	if (enc > 255)
		enc = 255;
	v->bins[v->cursor] = (uint8_t)enc;
	v->cursor_dbm = rssi_dbm;
	if (rssi_dbm > v->peak_dbm) {
		v->peak_dbm = rssi_dbm;
		v->peak_hz = v->cursor_hz;
	}
}

int spectrum_on_sample(spectrum_view_t *v, spectrum_ctrl_t *c, int16_t rssi_dbm, bool valid,
		       uint32_t now_ms, uint32_t *hz)
{
	if (v == NULL || c == NULL || hz == NULL || !v->active || v->points == 0u)
		return SPECTRUM_HOLD;
	if (!c->have_tune) {
		*hz = v->origin_hz + (uint32_t)v->cursor * v->step_hz;
		v->cursor_hz = *hz;
		return SPECTRUM_TUNE;
	}
	if ((uint32_t)(now_ms - c->tuned_ms) < SPECTRUM_SETTLE_MS)
		return SPECTRUM_HOLD;
	store_bin(v, rssi_dbm, valid);
	v->cursor++;
	if (v->cursor >= v->points) {
		v->cursor = 0;
		if (v->sweeps != UINT16_MAX)
			v->sweeps++;
	}
	c->have_tune = false;
	*hz = v->origin_hz + (uint32_t)v->cursor * v->step_hz;
	v->cursor_hz = *hz;
	return SPECTRUM_TUNE;
}

void spectrum_tuned(spectrum_view_t *v, spectrum_ctrl_t *c, uint32_t hz, uint32_t now_ms)
{
	if (v == NULL || c == NULL)
		return;
	c->have_tune = true;
	c->tuned_ms = now_ms;
	v->cursor_hz = hz;
}

void spectrum_end(spectrum_view_t *v, spectrum_ctrl_t *c)
{
	if (c != NULL) {
		c->have_tune = false;
		c->tuned_ms = 0;
	}
	if (v != NULL) {
		v->active = false;
		v->restore_fault = false;
	}
}
#endif
