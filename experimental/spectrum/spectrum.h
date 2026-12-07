/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef DM32_SPECTRUM_H
#define DM32_SPECTRUM_H
/*
 * Receive-only RSSI sweep planner.
 *
 * The FD6818 retune used by boards/dm32/radio_dm32.c rx_tune(), once the chip is
 * already in FM, is a handful of bit-banged frames: idle, band words, two
 * frequency words, bandwidth, and the RX state (hardware-dm32.md 8.1 and 8.3).
 * At 1 us low + 1 us high per bit that bus time is under 1 ms. It is not the
 * limit. fd6818_pll_locked() wants three consecutive 0x0C bit-9 reads, 1 ms
 * apart, and the normal receive path does not call it. The PLL lock time after
 * a retune is unmeasured (hardware-dm32.md 8.5). Zone scan therefore discards
 * RSSI for one 25 ms status period (RADIO_POLL_MS, zone-scan-25ms). This sweep
 * uses that same settle: one new point per poll, 40 points/s. A shorter dwell
 * is not claimed.
 *
 * 64 bins is the whole trace. At 25 kHz that is 1.575 MHz in 1.6 s. Wider steps
 * cover more spectrum in the same time; they do not make the sweep faster.
 */
#include <stdbool.h>
#include <stdint.h>

#define SPECTRUM_BINS 64u
#define SPECTRUM_SETTLE_MS 25u
#define SPECTRUM_POLL_MS 25u
#define SPECTRUM_RSSI_OFFSET 160
#define SPECTRUM_DRAW_MS 100u

enum {
	SPECTRUM_CMD_STOP = 0,
	SPECTRUM_CMD_START = 1,
	SPECTRUM_CMD_SPAN = 2,
	SPECTRUM_CMD_STEP = 3
};

enum {
	SPECTRUM_HOLD = 0,
	SPECTRUM_TUNE = 1
};

#define SPECTRUM_PACK(cmd, index) \
	((int32_t)(((uint32_t)(cmd) & 0xffu) | (((uint32_t)(index) & 0xffu) << 8)))
#define SPECTRUM_CMD(arg) ((uint8_t)((uint32_t)(arg) & 0xffu))
#define SPECTRUM_INDEX(arg) ((uint8_t)(((uint32_t)(arg) >> 8) & 0xffu))

typedef struct {
	uint32_t origin_hz;
	uint32_t step_hz;
	uint32_t center_hz;
	uint32_t cursor_hz;
	uint32_t peak_hz;
	int16_t peak_dbm;
	int16_t cursor_dbm;
	uint16_t points;
	uint16_t cursor;
	uint16_t sweeps;
	uint8_t span_i;
	uint8_t step_i;
	bool active;
	bool restore_fault;
	bool refused;
	uint8_t bins[SPECTRUM_BINS]; /* 0 = no reading; otherwise dBm + SPECTRUM_RSSI_OFFSET */
} spectrum_view_t;

typedef struct {
	uint32_t tuned_ms;
	bool have_tune;
} spectrum_ctrl_t;

uint8_t spectrum_span_count(void);
uint8_t spectrum_step_count(void);
uint16_t spectrum_span_points(uint8_t index);
uint32_t spectrum_step_hz(uint8_t index);
uint32_t spectrum_points_per_s(void);
uint32_t spectrum_sweep_ms(uint16_t points);
uint32_t spectrum_width_hz(const spectrum_view_t *v);

/* Place `points` steps of `step_hz` around center, clipped to [lo_hz, hi_hz]. */
bool spectrum_fit(uint32_t center_hz, uint32_t step_hz, uint16_t points,
		  uint32_t lo_hz, uint32_t hi_hz, uint32_t *origin_hz, uint16_t *used);

bool spectrum_begin(spectrum_view_t *v, spectrum_ctrl_t *c, uint32_t center_hz,
		    uint8_t span_i, uint8_t step_i, uint32_t lo_hz, uint32_t hi_hz, uint32_t now_ms);
bool spectrum_replan(spectrum_view_t *v, spectrum_ctrl_t *c, uint8_t span_i, uint8_t step_i,
		     uint32_t lo_hz, uint32_t hi_hz, uint32_t now_ms);

/* SPECTRUM_TUNE: program *hz, then call spectrum_tuned(). SPECTRUM_HOLD: leave the synthesizer. */
int spectrum_on_sample(spectrum_view_t *v, spectrum_ctrl_t *c, int16_t rssi_dbm, bool valid,
		       uint32_t now_ms, uint32_t *hz);
void spectrum_tuned(spectrum_view_t *v, spectrum_ctrl_t *c, uint32_t hz, uint32_t now_ms);
void spectrum_end(spectrum_view_t *v, spectrum_ctrl_t *c);

/* Cross-task PTT gate. Set by the radio task around the whole session, including a failed restore. */
void spectrum_block_tx(bool on);
bool spectrum_tx_is_blocked(void);

#endif
