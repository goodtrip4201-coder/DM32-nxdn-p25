/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"
#if CONFIG_SPECTRUM
#include "ui_nav.h"
#include "fmt.h"
#include "radio/spectrum.h"

static void step_text(sbuf_t *b, uint32_t hz)
{
	if (hz % 1000u == 0u) {
		sb_u32(b, hz / 1000u, 1);
	} else {
		sb_u32(b, hz / 1000u, 1);
		sb_chr(b, '.');
		sb_u32(b, (hz % 1000u) / 100u, 1);
	}
	sb_chr(b, 'k');
}

static int bar_height(uint8_t sample, int plot_h)
{
	int dbm, above;

	if (sample == 0 || plot_h <= 1)
		return sample ? 1 : 0;
	dbm = (int)sample - SPECTRUM_RSSI_OFFSET;
	if (dbm <= -130)
		return 1;
	above = dbm + 130;
	if (above > 90)
		above = 90;
	return 1 + above * (plot_h - 1) / 90;
}

static void spectrum_draw(void)
{
	const radio_view_t *v = ui_view();
	const spectrum_view_t *s = &v->spectrum;
	const font_t *font = ui_layout.small;
	const font_t *tick = ui_layout.tiny;
	char text[32];
	sbuf_t b;
	int y, w;

	gfx_clear(ui_col.bg);
	sb_init(&b, text, sizeof text);
	if (s->active && s->points) {
		sb_u32(&b, s->points, 1);
		sb_str(&b, "pts ");
		step_text(&b, s->step_hz);
	} else {
		sb_str(&b, TR(SPECTRUM_RX, "RX only"));
	}
	y = ui_draw_top(v, &ui_st, TR(SPECTRUM_TITLE, "Spectrum"), text) + 2;
	w = gfx_width();
	if (s->refused || s->restore_fault) {
		gfx_text(font, 0, y, s->restore_fault ? TR(SPECTRUM_RESTORE, "Restore failed") :
			 TR(SPECTRUM_FAIL, "Sweep couldn't start"), ui_col.warn);
	} else if (!s->active) {
		gfx_text(font, 0, y, TR(SPECTRUM_RX, "RX only"), ui_col.dim);
	} else {
		int left, right, top, bottom, gap, bar_w, i, plot_h;

		sb_init(&b, text, sizeof text);
		sb_freq(&b, s->center_hz);
		gfx_text(font, 0, y, text, ui_col.fg);
		sb_init(&b, text, sizeof text);
		if (s->cursor_dbm < 0)
			sb_i32(&b, s->cursor_dbm);
		else
			sb_str(&b, "--");
		sb_str(&b, " dBm");
		gfx_text(font, w - gfx_text_width(font, text), y, text, ui_col.fg);
		left = 4;
		right = w - 5;
		top = y + font->h + 3;
		bottom = ui_layout.hint_y - tick->h - 4;
		plot_h = bottom - top;
		if (plot_h > 4 && right > left && s->points) {
			gap = (right - left + 1) / (int)s->points;
			if (gap < 1)
				gap = 1;
			bar_w = gap > 1 ? gap - 1 : 1;
			for (i = 0; i < (int)s->points; i++) {
				int x = left + i * gap;
				int h = bar_height(s->bins[i], plot_h);
				color_t color = (uint16_t)i == s->cursor ? ui_col.tx : ui_col.rx;

				if (x > right)
					break;
				if (h > 0)
					gfx_fill(x, bottom - h, bar_w, h, color);
			}
			gfx_hline(left, bottom, right - left + 1, ui_col.line);
			sb_init(&b, text, sizeof text);
			if (s->peak_dbm > INT16_MIN / 2) {
				sb_str(&b, "pk ");
				sb_i32(&b, s->peak_dbm);
			} else {
				sb_str(&b, TR(SPECTRUM_RX, "RX only"));
			}
			gfx_text(tick, left, bottom + 1, text, ui_col.dim);
		}
	}
	ui_draw_bottom(&ui_st, TR(SPECTRUM_HINT, "Up/Down Span  OK Step"));
	ui_draw_banner(&ui_st);
}

static bool spectrum_key(const input_event_t *ev)
{
	const spectrum_view_t *s = &ui_view()->spectrum;
	uint8_t index;

	if (!s->active)
		return false;
	if (ev->gesture == GESTURE_PRESS && ev->action == ACT_SELECT) {
		index = (uint8_t)((s->step_i + 1u) % spectrum_step_count());
		return radio_req_spectrum(SPECTRUM_CMD_STEP, index);
	}
	if ((ev->gesture == GESTURE_PRESS || ev->gesture == GESTURE_REPEAT) &&
	    (ev->action == ACT_NAV_UP || ev->action == ACT_NAV_DOWN)) {
		index = s->span_i;
		if (ev->action == ACT_NAV_UP && index + 1u < spectrum_span_count())
			index++;
		else if (ev->action == ACT_NAV_DOWN && index > 0u)
			index--;
		else
			return true;
		return radio_req_spectrum(SPECTRUM_CMD_SPAN, index);
	}
	return false;
}

static void spectrum_enter(void)
{
	if (!radio_req_spectrum(SPECTRUM_CMD_START, 0)) {
		ui_toast(TR(SPECTRUM_FAIL, "Sweep couldn't start"));
		ui_pop();
	}
}

static void spectrum_leave(void)
{
	(void)radio_req_spectrum(SPECTRUM_CMD_STOP, 0);
}

const ui_scr_def_t ui_spectrum_screen = {
	.name = "spectrum", .flags = SF_FIELD, .prefix = TRN(SPECTRUM_TITLE, "Spectrum"),
	.draw = spectrum_draw, .key = spectrum_key, .enter = spectrum_enter, .leave = spectrum_leave,
};
#else
typedef int spectrum_ui_omitted;
#endif
