// SPDX-License-Identifier: GPL-3.0-only
// Motion algorithms adapted from desktopsetup/XD2Joy 38e3a59.
// BLE notifications, PC input and report scheduling share one NimBLE task.
#pragma once
#include "XData_gyro.h"
#define REPORT_MS 15
#define JM_GAIN_DEFAULT 32
static inline uint32_t motion_ms(void){return (uint32_t)(esp_timer_get_time()/1000);}
#define MOUSE_GAIN_DEFAULT 250
#define MOUSE_GAIN_MIN 10
#define MOUSE_GAIN_MAX 1000
#define LMOUSE_GAIN_DEFAULT 420
#define LMOUSE_ACCEL_DEFAULT true
static uint16_t mouse_gain = MOUSE_GAIN_DEFAULT;

#define ACCEL_LO_DEFAULT 24
#define ACCEL_SLOW_DEFAULT 4
#define ACCEL_FAST_DEFAULT 70
#define ACCEL_LO_MIN 5
#define ACCEL_LO_MAX 100
#define ACCEL_SLOW_MIN 1
#define ACCEL_SLOW_MAX 2000
#define ACCEL_FAST_MIN 2
#define ACCEL_FAST_MAX 5000
static bool accel_on;
static uint16_t accel_lo = ACCEL_LO_DEFAULT;
static int32_t accel_slow = ACCEL_SLOW_DEFAULT;
static int32_t accel_fast = ACCEL_FAST_DEFAULT;
static int32_t accel_rate;
static int32_t accel_acc;
static const int32_t accel_tau = 200000;
static int64_t accel_t;

static void accel_decay(int64_t now)
{
	int64_t dt = now - accel_t;
	int32_t d;

	if (dt <= 0) {
		return;
	}
	accel_t = now;
	if (dt > 500000) {
		accel_acc = 0;
		accel_rate = 0;
		return;
	}
	d = (int32_t)((int64_t)accel_acc * dt / accel_tau);
	accel_acc = (d >= accel_acc) ? 0 : accel_acc - d;
	accel_rate = (int32_t)((int64_t)accel_acc * 1000000 / accel_tau);
}

static void accel_feed(int16_t x, int16_t y, int64_t now)
{
	accel_decay(now);
	accel_acc += (x < 0 ? -x : x) + (y < 0 ? -y : y);
	accel_rate = (int32_t)((int64_t)accel_acc * 1000000 / accel_tau);
}

static uint16_t accel_lo_gain(void)
{
	int32_t lo = (int32_t)mouse_gain * accel_lo / 100;

	return (uint16_t)(lo < 1 ? 1 : lo);
}

static uint16_t gain_now(void)
{
	int64_t r, slow, span;
	uint16_t hi = mouse_gain, lo;

	if (!accel_on || accel_lo >= 100 || accel_fast <= accel_slow) {
		return hi;
	}
	lo = accel_lo_gain();
	accel_decay(esp_timer_get_time());
	r = (int64_t)accel_rate * hi;
	slow = (int64_t)accel_slow * 10000;
	if (r <= slow) {
		return lo;
	}
	span = (int64_t)(accel_fast - accel_slow) * 10000;
	if (r >= slow + span) {
		return hi;
	}
	return (uint16_t)(lo + (int64_t)(hi - lo) * (r - slow) / span);
}

static const int32_t flow_k = 1;
static const int32_t flow_stretch = 125;
static const int32_t flow_max = 200000;
static const int32_t flow_first = 30000;
#define FLOW_EMA 2
#define FLOW_STALE_US 500000
#define FLOW_OWED_MAX 32767000

struct flow_axis {
	int32_t rem;
	int32_t win;
	int32_t acc;
	int32_t gap;
	int32_t per;
	int64_t last;
	int64_t at;
};
static struct flow_axis flow_x, flow_y;
static int64_t flow_taken;

static void flow_clear(void)
{
	memset(&flow_x, 0, sizeof(flow_x));
	memset(&flow_y, 0, sizeof(flow_y));
}

static void flow_advance(struct flow_axis *f, int64_t t)
{
	int64_t dt = t - f->at;
	int32_t out;

	f->at = t;
	if (!f->rem || dt <= 0) {
		return;
	}
	if (dt >= f->win) {
		out = f->rem;
		f->win = 0;
	} else {
		out = (int32_t)((int64_t)f->rem * dt / f->win);
		f->win -= (int32_t)dt;
	}
	f->rem -= out;
	f->acc += out;
	f->acc = (f->acc > FLOW_OWED_MAX) ? FLOW_OWED_MAX :
		 (f->acc < -FLOW_OWED_MAX) ? -FLOW_OWED_MAX : f->acc;
}

static void flow_feed(struct flow_axis *f, int16_t c, int32_t g, int64_t t)
{
	int64_t gap, owed;

	if (!c) {
		return;
	}
	flow_advance(f, t);
	gap = f->last ? t - f->last : INT64_MAX;
	if (gap >= 2000) {
		f->last = t;
		if (gap > flow_max) {
			f->gap = 0;
			f->per = 0;
			f->win = flow_first;
		} else {
			int32_t per = (int32_t)(gap / (c < 0 ? -c : c));
			int64_t w, w2;

			if (!f->gap) {
				f->gap = (int32_t)gap;
				f->per = per;
			} else {
				f->gap += ((int32_t)gap - f->gap) / (1 << FLOW_EMA);
				f->per += (per - f->per) / (1 << FLOW_EMA);
			}
			w = (int64_t)f->gap * flow_stretch / 100;
			w2 = (int64_t)f->per * flow_k;
			if (w2 > w) {
				w = w2;
			}
			f->win = (w > flow_max) ? flow_max : (int32_t)w;
		}
	}
	owed = (int64_t)f->rem + (int32_t)c * g;
	f->rem = (owed > FLOW_OWED_MAX) ? FLOW_OWED_MAX :
		 (owed < -FLOW_OWED_MAX) ? -FLOW_OWED_MAX : (int32_t)owed;
}

static void flow_event(int16_t x, int16_t y, int64_t now)
{
	int32_t g;

	g = gain_now();
	flow_feed(&flow_x, x, g, now);
	flow_feed(&flow_y, y, g, now);
}

static int16_t flow_take(struct flow_axis *f, int64_t now)
{
	int32_t n;

	flow_advance(f, now);
	n = f->acc / 100;
	n = (n > 32767) ? 32767 : (n < -32768) ? -32768 : n;
	f->acc -= n * 100;
	return (int16_t)n;
}

static void flow_emit(int16_t *ox, int16_t *oy)
{
	int64_t now = esp_timer_get_time();

	if (flow_taken && now - flow_taken > FLOW_STALE_US) {
		flow_clear();
	}
	flow_taken = now;
	*ox = flow_take(&flow_x, now);
	*oy = flow_take(&flow_y, now);
}

#define PTR_REST_DEFAULT 10
static const uint16_t ptr_rest_s = PTR_REST_DEFAULT;
static volatile uint32_t ptr_used_ms;
static volatile bool ptr_used_ever;

static void ptr_used(void)
{
	ptr_used_ms = motion_ms();
	ptr_used_ever = true;
}

static bool ptr_resting(void)
{
	return !ptr_used_ever ||
	       (uint32_t)(motion_ms() - ptr_used_ms) >= (uint32_t)ptr_rest_s * 1000U;
}

#define PTR_WAKE_DEFAULT 64
static const uint16_t ptr_wake = PTR_WAKE_DEFAULT;
static uint32_t ptr_wake_sum;

static void ptr_moved(int32_t dx, int32_t dy)
{
	uint32_t m = (uint32_t)(dx < 0 ? -dx : dx) + (uint32_t)(dy < 0 ? -dy : dy);

	if (m > 65535U) {
		m = 65535U;
	}
	ptr_wake_sum = ptr_wake_sum * 7U / 8U + m;
	if (m && ptr_wake_sum >= ptr_wake) {
		ptr_used();
	}
}

#define MOTION_AT 0x10
#define MOTION_NBITS (40 * 8)
#define SAMPLE_STRIDE 88
#define SAMPLE_COUNT 3

static const int8_t sweep_sx = -1;
static const int8_t sweep_sy = -1;

static const uint16_t sweep_qlo = 11, sweep_qhi = 58;
static const uint16_t sweep_plo = 64, sweep_phi = 79;
static const int16_t sweep_smooth = 6;
static const int32_t sweep_knee = 3000;
static int32_t pend_x, pend_y;

#define GYRO_A 154
#define GYRO_STRIDE 89
static const int8_t gyro_lr = 0;
static const int8_t gyro_ud = 2;
static const int16_t sweep_dead = 1;

static int32_t rate_spend(int32_t *pend, int32_t add)
{
	int32_t d = sweep_smooth;
	int32_t mag, out;

	*pend += add;
	mag = (*pend < 0) ? -*pend : *pend;

	if (mag > sweep_knee) {
		d = (d * sweep_knee) / mag;
		if (d < 1) {
			d = 1;
		}
	}
	if (*pend > -d && *pend < d) {
		out = *pend;
	} else {
		out = *pend / d;
	}
	*pend -= out;
	return out;
}

static const int16_t sweep_gainr = 32;

static int16_t rpt_dx, rpt_dy;

static void motion_put(uint8_t *r, uint16_t bit, int16_t v, uint8_t w)
{
	uint32_t at = MOTION_AT + (bit >> 3);
	uint8_t sh = bit & 7;
	uint8_t lo = 24 - sh - w;
	uint32_t acc, mask;

	if (w < 4 || w > 16 || (uint32_t)bit + w > MOTION_NBITS) {
		return;
	}
	acc = ((uint32_t)r[at] << 16) | ((uint32_t)r[at + 1] << 8) |
	      ((sh + w > 16) ? r[at + 2] : 0U);
	mask = (((1UL << w) - 1UL) << lo);
	acc = (acc & ~mask) | ((((uint32_t)(uint16_t)v) << lo) & mask);
	r[at] = (uint8_t)(acc >> 16);
	r[at + 1] = (uint8_t)(acc >> 8);
	if (sh + w > 16) {
		r[at + 2] = (uint8_t)acc;
	}
}

static const uint8_t sweep_slots = SAMPLE_COUNT;

static uint32_t isqrt32(uint32_t n)
{
	uint32_t x = n, y = 0, b = 1UL << 30;

	while (b > x) {
		b >>= 2;
	}
	while (b) {
		if (x >= y + b) {
			x -= y + b;
			y = (y >> 1) + b;
		} else {
			y >>= 1;
		}
		b >>= 2;
	}
	return y;
}

static uint8_t rot_test;
static uint16_t rot_bidx;
static int16_t tri_vx, tri_vy;

static const uint8_t rot_blen = 89;

static int16_t rot_clamp16(int32_t v)
{
	return (int16_t)((v > 32767) ? 32767 : (v < -32768) ? -32768 : v);
}

#define JM_ONE (1L << 30)
#define JM_ACC_A 100
#define JM_GYR_A 142
#define JM_ACC_B 190
#define JM_GYR_B 229
#define JM_ACC_C 277
#define JM_Q_HDR 32
#define JM_Q_IDX 34
#define JM_Q_PART 37
#define JM_HALF_NUM 148985
#define JM_HALF_DEN 1000
#define JM_TILT_STOP 985

static int32_t jm_q[4];
static int32_t jm_t[4];
static int32_t jm_up0[3];
static uint32_t jm_ms;
static bool jm_live;
static int16_t jm_gain = JM_GAIN_DEFAULT;

static uint32_t jm_get(const uint8_t *r, uint16_t bit, uint8_t w)
{
	uint32_t v = 0;
	uint8_t i;

	for (i = 0; i < w; i++) {
		uint16_t p = (uint16_t)(bit + i);

		v |= (uint32_t)((r[MOTION_AT + (p >> 3)] >> (p & 7)) & 1U) << i;
	}
	return v;
}

static int32_t jm_gets(const uint8_t *r, uint16_t bit, uint8_t w)
{
	uint32_t v = jm_get(r, bit, w);

	return (v & (1UL << (w - 1))) ? (int32_t)v - (int32_t)(1UL << w)
				      : (int32_t)v;
}

static void jm_put(uint8_t *r, uint16_t bit, uint8_t w, uint32_t v)
{
	uint8_t i;

	for (i = 0; i < w; i++) {
		uint16_t p = (uint16_t)(bit + i);
		uint8_t m = (uint8_t)(1U << (p & 7));

		if ((v >> i) & 1U) {
			r[MOTION_AT + (p >> 3)] |= m;
		} else {
			r[MOTION_AT + (p >> 3)] &= (uint8_t)~m;
		}
	}
}

static void jm_qmul(const int32_t a[4], const int32_t b[4], int32_t o[4])
{
	o[0] = (int32_t)(((int64_t)a[0] * b[0] - (int64_t)a[1] * b[1] -
			  (int64_t)a[2] * b[2] - (int64_t)a[3] * b[3]) >> 30);
	o[1] = (int32_t)(((int64_t)a[0] * b[1] + (int64_t)a[1] * b[0] +
			  (int64_t)a[2] * b[3] - (int64_t)a[3] * b[2]) >> 30);
	o[2] = (int32_t)(((int64_t)a[0] * b[2] - (int64_t)a[1] * b[3] +
			  (int64_t)a[2] * b[0] + (int64_t)a[3] * b[1]) >> 30);
	o[3] = (int32_t)(((int64_t)a[0] * b[3] + (int64_t)a[1] * b[2] -
			  (int64_t)a[2] * b[1] + (int64_t)a[3] * b[0]) >> 30);
}

static void jm_qnorm(int32_t q[4])
{
	int64_t n2 = 0;
	int32_t f;
	uint8_t i;

	for (i = 0; i < 4; i++) {
		n2 += (int64_t)q[i] * q[i];
	}
	f = (int32_t)(((3LL << 30) - (n2 >> 30)) >> 1);
	for (i = 0; i < 4; i++) {
		q[i] = (int32_t)(((int64_t)q[i] * f) >> 30);
	}
}

static void jm_exp(const int32_t h[3], int32_t d[4])
{
	int32_t p[3] = { h[0] / 4, h[1] / 4, h[2] / 4 };
	int32_t h2 = (int32_t)(((int64_t)p[0] * p[0] + (int64_t)p[1] * p[1] +
				(int64_t)p[2] * p[2]) >> 30);
	int32_t f = (int32_t)(JM_ONE - h2 / 6);
	int32_t a[4], b[4];
	uint8_t i;

	a[0] = (int32_t)(JM_ONE - h2 / 2);
	for (i = 0; i < 3; i++) {
		a[1 + i] = (int32_t)(((int64_t)p[i] * f) >> 30);
	}
	jm_qmul(a, a, b);
	jm_qnorm(b);
	jm_qmul(b, b, d);
	jm_qnorm(d);
}

static void jm_turn(int32_t q[4], const int32_t h[3])
{
	int32_t d[4], o[4];

	jm_exp(h, d);
	jm_qmul(q, d, o);
	memcpy(q, o, sizeof(o));
	jm_qnorm(q);
}

static void jm_turn_base(int32_t q[4], const int32_t h[3])
{
	int32_t d[4], o[4];

	jm_exp(h, d);
	jm_qmul(d, q, o);
	memcpy(q, o, sizeof(o));
	jm_qnorm(q);
}

static void jm_unpack(const uint8_t *r, int32_t q[4])
{
	uint8_t idx = (uint8_t)jm_get(r, JM_Q_IDX, 2), i;
	int64_t n2 = 1LL << 40;
	int32_t v[3], big;
	uint32_t root;

	for (i = 0; i < 3; i++) {
		v[i] = (int32_t)jm_get(r, (uint16_t)(JM_Q_PART + 21 * i), 21) -
		       (1L << 20);
		n2 += (int64_t)v[i] * v[i];
	}
	root = isqrt32((uint32_t)(n2 >> 12)) << 6;
	big = (int32_t)((1LL << 50) / root);
	q[idx] = big;
	for (i = 0; i < 3; i++) {
		q[(idx + 1 + i) & 3] = (int32_t)(((int64_t)v[i] * big) >> 20);
	}
	jm_qnorm(q);
}

static void jm_pack(uint8_t *r, const int32_t q[4])
{
	uint8_t idx = 0, i;

	for (i = 1; i < 4; i++) {
		int32_t a = (q[i] < 0) ? -q[i] : q[i];
		int32_t b = (q[idx] < 0) ? -q[idx] : q[idx];

		if (a > b) {
			idx = i;
		}
	}
	jm_put(r, JM_Q_HDR, 2, 3);
	jm_put(r, JM_Q_IDX, 2, idx);
	jm_put(r, JM_Q_IDX + 2, 1, 0);
	for (i = 0; i < 3; i++) {
		int64_t v = ((int64_t)q[(idx + 1 + i) & 3] * (1LL << 20)) / q[idx];

		v += 1L << 20;
		v = (v < 0) ? 0 : (v > (1L << 21) - 1) ? (1L << 21) - 1 : v;
		jm_put(r, (uint16_t)(JM_Q_PART + 21 * i), 21, (uint32_t)v);
	}
}

static void jm_to_body(const int32_t q[4], int32_t v[3])
{
	int64_t w = q[0], x = q[1], y = q[2], z = q[3];
	int64_t m[9], o[3];
	uint8_t i;

	m[0] = (int64_t)JM_ONE - ((2 * (y * y + z * z)) >> 30);
	m[1] = (2 * (x * y - w * z)) >> 30;
	m[2] = (2 * (x * z + w * y)) >> 30;
	m[3] = (2 * (x * y + w * z)) >> 30;
	m[4] = (int64_t)JM_ONE - ((2 * (x * x + z * z)) >> 30);
	m[5] = (2 * (y * z - w * x)) >> 30;
	m[6] = (2 * (x * z - w * y)) >> 30;
	m[7] = (2 * (y * z + w * x)) >> 30;
	m[8] = (int64_t)JM_ONE - ((2 * (x * x + y * y)) >> 30);
	for (i = 0; i < 3; i++) {
		o[i] = (m[i] * v[0] + m[3 + i] * v[1] + m[6 + i] * v[2] +
			(1LL << 29)) >> 30;
	}
	for (i = 0; i < 3; i++) {
		v[i] = (int32_t)o[i];
	}
}

static void jm_reset(void)
{
	jm_live = false;
}

static void jm_room(const int32_t up[3], uint32_t dms, int64_t *hi, int64_t *lo)
{
	int64_t stop = (int64_t)JM_TILT_STOP * (JM_ONE / 1000);

	*hi = 32767;
	*lo = 32767;
	if (up[2] > 0) {
		int64_t den = (int64_t)up[2] * dms;

		*hi = (stop > up[1]) ? (stop - up[1]) * 3603604 / den : 0;
		*lo = (stop > -up[1]) ? (stop + up[1]) * 3603604 / den : 0;
	} else if (up[1] > 0) {
		*hi = 0;
	} else {
		*lo = 0;
	}
}

static void jm_apply(uint8_t *r, int32_t vx, int32_t vy)
{
	uint32_t now = motion_ms();
	uint32_t dms;
	int32_t acc[3][3], g[2][3], up[3], w[3], h[3], was[4], d[4];
	int64_t lr, ud, big;
	uint8_t s, k;

	for (k = 0; k < 3; k++) {
		acc[0][k] = jm_gets(r, (uint16_t)(JM_ACC_A + 14 * k), 14);
		acc[1][k] = jm_gets(r, (uint16_t)(JM_ACC_B + 13 * k), 13);
		acc[2][k] = jm_gets(r, (uint16_t)(JM_ACC_C + 14 * k), 14);
		g[0][k] = jm_gets(r, (uint16_t)(JM_GYR_A + 16 * k), 16);
		g[1][k] = jm_gets(r, (uint16_t)(JM_GYR_B + 16 * k), 16);
	}
	if (!jm_live) {
		uint32_t len = isqrt32((uint32_t)((int64_t)acc[0][0] * acc[0][0] +
						  (int64_t)acc[0][1] * acc[0][1] +
						  (int64_t)acc[0][2] * acc[0][2]));

		jm_unpack(r, jm_q);
		jm_t[0] = JM_ONE;
		jm_t[1] = 0;
		jm_t[2] = 0;
		jm_t[3] = 0;
		for (k = 0; k < 3; k++) {
			jm_up0[k] = (int32_t)(((int64_t)acc[0][k] * JM_ONE) /
					      (int64_t)(len ? len : 1U));
		}
		jm_ms = now - REPORT_MS;
		jm_live = true;
	}
	dms = now - jm_ms;
	jm_ms = now;
	dms = (dms < 1U) ? 1U : (dms > 100U) ? 100U : dms;

	memcpy(up, jm_up0, sizeof(up));
	jm_to_body(jm_t, up);

	lr = (int64_t)vx * jm_gain * REPORT_MS / (16 * (int64_t)dms);
	ud = (int64_t)vy * jm_gain * REPORT_MS / (16 * (int64_t)dms);
	big = ((lr < 0) ? -lr : lr) + ((ud < 0) ? -ud : ud);
	if (big > 32000) {
		lr = lr * 32000 / big;
		ud = ud * 32000 / big;
	}
	int64_t hi, lo;

	jm_room(up, dms, &hi, &lo);
	ud = (ud > hi) ? hi : (ud < -lo) ? -lo : ud;

	memcpy(was, jm_t, sizeof(was));
	h[0] = (int32_t)((ud * dms * JM_HALF_NUM) / JM_HALF_DEN);
	h[1] = 0;
	h[2] = 0;
	jm_turn(jm_t, h);
	big = (lr * dms * JM_HALF_NUM) / JM_HALF_DEN;
	for (k = 0; k < 3; k++) {
		h[k] = (int32_t)((big * jm_up0[k]) >> 30);
	}
	jm_turn_base(jm_t, h);

	was[1] = -was[1];
	was[2] = -was[2];
	was[3] = -was[3];
	jm_qmul(was, jm_t, d);
	{
		int32_t v2 = (int32_t)(((int64_t)d[1] * d[1] + (int64_t)d[2] * d[2] +
					(int64_t)d[3] * d[3]) >> 30);
		int32_t v4 = (int32_t)(((int64_t)v2 * v2) >> 30);
		int64_t f = (int64_t)JM_ONE + v2 / 6 + (int64_t)3 * v4 / 40;
		int64_t den = (int64_t)JM_HALF_NUM * dms;

		for (k = 0; k < 3; k++) {
			int64_t num = ((((int64_t)d[1 + k] * f) >> 30) *
				       ((d[0] < 0) ? -1 : 1)) * JM_HALF_DEN;

			w[k] = (int32_t)((num + ((num < 0) ? -den / 2 : den / 2)) / den);
		}
	}

	for (s = 0; s < 3; s++) {
		jm_to_body(jm_t, acc[s]);
	}
	for (k = 0; k < 3; k++) {
		g[0][k] = rot_clamp16(g[0][k] + w[k]);
		g[1][k] = rot_clamp16(g[1][k] + w[k]);
		h[k] = (int32_t)(((int64_t)(g[0][k] + g[1][k]) * dms * JM_HALF_NUM) /
				 (2 * JM_HALF_DEN));
	}
	jm_turn(jm_q, h);

	jm_put(r, 0, 12, now & 0xFFFU);
	jm_put(r, 12, 12, dms);
	jm_pack(r, jm_q);
	for (k = 0; k < 3; k++) {
		jm_put(r, (uint16_t)(JM_ACC_A + 14 * k), 14, (uint32_t)acc[0][k]);
		jm_put(r, (uint16_t)(JM_ACC_B + 13 * k), 13, (uint32_t)acc[1][k]);
		jm_put(r, (uint16_t)(JM_ACC_C + 14 * k), 14, (uint32_t)acc[2][k]);
		jm_put(r, (uint16_t)(JM_GYR_A + 16 * k), 16, (uint32_t)g[0][k]);
		jm_put(r, (uint16_t)(JM_GYR_B + 16 * k), 16, (uint32_t)g[1][k]);
	}
}

static uint16_t rest_at;

static void rest_pose(uint8_t *r)
{
	memcpy(r + ROT_PLAY_AT, ROT_PLAY[rest_at], ROT_PLAY_LEN);
	if (++rest_at >= rot_blen) {
		rest_at = 0;
	}
	jm_put(r, JM_ACC_A, 14, 0);
	jm_put(r, JM_ACC_B, 13, 0);
	jm_put(r, JM_ACC_C, 14, 0);
	jm_apply(r, 0, 0);
}

static void rot_apply(uint8_t *r)
{
	memcpy(r + ROT_PLAY_AT, ROT_PLAY[rot_bidx], ROT_PLAY_LEN);
	jm_apply(r, tri_vx, tri_vy);
	if (++rot_bidx >= rot_blen) {
		rot_bidx = 0;
	}
	tri_vx = 0;
	tri_vy = 0;
}

static void rot_test_set(int n)
{
	jm_reset();
	rot_test = (uint8_t)n;
	rot_bidx = 0;
	pend_x = 0;
	pend_y = 0;
}

static void sweep_apply(uint8_t *r)
{
	uint8_t s;

	for (s = 0; s < sweep_slots; s++) {
		uint16_t base = (uint16_t)(56 + s * SAMPLE_STRIDE);
		uint16_t b;

		for (b = sweep_qlo; b <= sweep_qhi; b++) {
			uint16_t bit = base + b;

			if (bit >= MOTION_NBITS) {
				break;
			}
			if (b >= sweep_plo && b <= sweep_phi) {
				continue;
			}
			r[MOTION_AT + (bit >> 3)] &=
				(uint8_t)~(0x80u >> (bit & 7));
		}
	}
	int32_t dx = rpt_dx, dy = rpt_dy, vx, vy;
	int16_t f[3] = { 0, 0, 0 };
	uint8_t sm, k;

	if (dx <= sweep_dead && dx >= -sweep_dead) {
		dx = 0;
	}
	if (dy <= sweep_dead && dy >= -sweep_dead) {
		dy = 0;
	}
	vx = rate_spend(&pend_x, dx * sweep_gainr * sweep_sx);
	vy = rate_spend(&pend_y, dy * sweep_gainr * sweep_sy);
	vx = (vx > 32767) ? 32767 : (vx < -32768) ? -32768 : vx;
	vy = (vy > 32767) ? 32767 : (vy < -32768) ? -32768 : vy;
	f[gyro_lr] = (int16_t)vx;
	f[gyro_ud] = (int16_t)vy;
	tri_vx = (int16_t)vx;
	tri_vy = (int16_t)vy;
	for (sm = 0; sm < 2; sm++) {
		for (k = 0; k < 3; k++) {
			motion_put(r, (uint16_t)(GYRO_A + sm * GYRO_STRIDE +
						 k * 16), f[k], 16);
		}
	}
}

enum {MODE_STICK,MODE_MOUSE,MODE_GYRO};
static int mode;
static bool invert_x,invert_y,swap_mouse;
static int64_t stream_at,last_move,last_frame;
static int32_t sum_x,sum_y;
static unsigned moves,mouse_frames,gyro_frames,desk_frames;
static int last_x,last_y,last_rate_x,last_rate_y;
static void motion_reset(void){
    flow_clear();flow_taken=0;
    accel_acc=accel_rate=0;accel_t=0;
    ptr_used_ever=false;ptr_wake_sum=0;
    last_move=last_frame=0;sum_x=sum_y=0;
    last_x=last_y=last_rate_x=last_rate_y=0;
    tri_vx=tri_vy=rpt_dx=rpt_dy=0;
    rot_test_set(mode==MODE_GYRO?7:0);
    rest_at=0;
}
static void motion_input(int x,int y,int64_t now){
    if(mode==MODE_STICK || !(x||y))return;
    x=rot_clamp16(invert_x?-x:x);
    y=rot_clamp16(invert_y?-y:y);
    if(last_move && now-last_move>FLOW_STALE_US){
        flow_clear();flow_taken=0;
        sum_x=sum_y=0;
    }
    if(mode==MODE_MOUSE){
        accel_feed(x,y,now);
        flow_event(x,y,now);
    }
    sum_x=rot_clamp16(sum_x+x);
    sum_y=rot_clamp16(sum_y+y);
    moves++;last_move=now;
}
// Called only for the right half, once per scheduled input notification.
static void motion_report(uint8_t *r,int64_t now){
    if(last_frame && now-last_frame>FLOW_STALE_US)motion_reset();
    last_frame=now;
    int16_t dx=sum_x,dy=sum_y,wx=0,wy=0;
    sum_x=sum_y=0;
    if(mode==MODE_MOUSE){
        flow_emit(&wx,&wy);
        ptr_moved(dx,dy);
        if(now-stream_at<3000000 || ptr_resting())r[13]=0xff;
        if(r[13]!=0xff)desk_frames++;
        if(wx||wy)mouse_frames++;
    }else r[13]=0xff;
    r[9]=(uint8_t)wx;r[10]=(uint16_t)wx>>8;
    r[11]=(uint8_t)wy;r[12]=(uint16_t)wy>>8;
    last_x=wx;last_y=wy;
    rpt_dx=mode==MODE_GYRO?dx:0;
    rpt_dy=mode==MODE_GYRO?dy:0;
    sweep_apply(r);
    if(rot_test){
        if(tri_vx||tri_vy)gyro_frames++;
        last_rate_x=tri_vx;last_rate_y=tri_vy;
        rot_apply(r);
    }else if(r[13]==0xff){
        rest_pose(r);
    }else{
        uint32_t ms=motion_ms(),dt=ms-jm_ms;
        jm_ms=ms;
        jm_put(r,0,12,ms&4095);
        jm_put(r,12,12,dt<1?1:dt>2000?2000:dt);
    }
    r[14]=0;
}
