// Adapted from desktopsetup/XD2Joy 38e3a59, GPL-3.0.
#define HM_REPORTS 8
#define HM_NONE 0xFFFFu

struct hm_report {
	uint8_t id;
	uint16_t bits;
	uint16_t x_off, y_off, wheel_off;
	uint8_t x_size, y_size, wheel_size;
	uint16_t btn_bit[8];
	uint16_t mod_bit[8];
	uint16_t keys_off;
	uint8_t keys_n;
	uint16_t bm_off;
	uint16_t bm_n;
	uint8_t bm_first;
};

struct hm_glob {
	uint16_t page;
	uint16_t count;
	uint8_t size;
	uint8_t id;
};

struct hm_run {
	uint32_t first, last;
};
#define HM_RUNS 8

static uint32_t hm_usage_at(const struct hm_run *run, uint8_t nrun,
			    uint16_t page, uint32_t j)
{
	uint32_t u = 0;

	for (uint8_t s = 0; s < nrun; s++) {
		uint32_t n = run[s].last - run[s].first + 1U;

		if (j < n) {
			u = run[s].first + j;
			break;
		}
		j -= n;
		u = run[s].last;
	}
	if (!(u >> 16)) {
		u |= (uint32_t)page << 16;
	}
	return u;
}

static struct hm_report *hm_report_for(struct hm_report *out, uint8_t *n,
				       uint8_t max, uint8_t id)
{
	struct hm_report *r;

	for (uint8_t i = 0; i < *n; i++) {
		if (out[i].id == id) {
			return &out[i];
		}
	}
	if (*n >= max) {
		return NULL;
	}
	r = &out[(*n)++];
	memset(r, 0, sizeof(*r));
	r->id = id;
	r->x_off = HM_NONE;
	r->y_off = HM_NONE;
	r->wheel_off = HM_NONE;
	for (uint8_t b = 0; b < 8; b++) {
		r->btn_bit[b] = HM_NONE;
		r->mod_bit[b] = HM_NONE;
	}
	return r;
}

static void hm_input(struct hm_report *r, const struct hm_glob *g,
		     uint8_t flags, const struct hm_run *run, uint8_t nrun)
{
	uint32_t total = (uint32_t)r->bits + (uint32_t)g->size * g->count;

	if (flags & 0x01) {
	} else if (flags & 0x02) {
		for (uint32_t j = 0; j < g->count && j < 1024; j++) {
			uint32_t u = hm_usage_at(run, nrun, g->page, j);
			uint32_t off = (uint32_t)r->bits + j * g->size;
			uint16_t pg = (uint16_t)(u >> 16), id = (uint16_t)u;

			if (off >= HM_NONE) {
				break;
			}
			if (pg == 0x01 && (flags & 0x04)) {
				if (id == 0x30 && r->x_off == HM_NONE) {
					r->x_off = (uint16_t)off;
					r->x_size = g->size;
				} else if (id == 0x31 && r->y_off == HM_NONE) {
					r->y_off = (uint16_t)off;
					r->y_size = g->size;
				} else if (id == 0x38 &&
					   r->wheel_off == HM_NONE) {
					r->wheel_off = (uint16_t)off;
					r->wheel_size = g->size;
				}
			} else if (pg == 0x09 && g->size == 1) {
				if (id >= 1 && id <= 8 &&
				    r->btn_bit[id - 1] == HM_NONE) {
					r->btn_bit[id - 1] = (uint16_t)off;
				}
			} else if (pg == 0x07 && g->size == 1) {
				if (id >= 0xE0 && id <= 0xE7) {
					if (r->mod_bit[id - 0xE0] == HM_NONE) {
						r->mod_bit[id - 0xE0] =
							(uint16_t)off;
					}
				} else if (id < 0xE0) {
					if (!r->bm_n) {
						r->bm_off = (uint16_t)off;
						r->bm_first = (uint8_t)id;
						r->bm_n = 1;
					} else if (off == (uint32_t)r->bm_off +
							  r->bm_n &&
						   id == (uint32_t)r->bm_first +
							 r->bm_n) {
						r->bm_n++;
					}
				}
			}
		}
	} else if ((hm_usage_at(run, nrun, g->page, 0) >> 16) == 0x07 &&
		   g->size == 8 && !r->keys_n) {
		r->keys_off = r->bits;
		r->keys_n = g->count > 255 ? 255 : (uint8_t)g->count;
	}
	r->bits = total >= HM_NONE ? (uint16_t)(HM_NONE - 1U) : (uint16_t)total;
}

static uint8_t hm_parse(const uint8_t *m, uint16_t len, struct hm_report *out,
			uint8_t max)
{
	struct hm_glob g = { 0 }, saved[2];
	struct hm_run run[HM_RUNS];
	uint32_t umin = 0, umax = 0;
	bool have_min = false, have_max = false;
	uint8_t nsaved = 0, nrun = 0, n = 0;
	uint32_t i = 0;

	while (i < len) {
		uint8_t b = m[i++];
		uint8_t size = b & 0x03, type = (b >> 2) & 0x03, tag = b >> 4;
		uint32_t v = 0;

		if (b == 0xFE) {
			if (i >= len) {
				break;
			}
			i += 2U + m[i];
			continue;
		}
		if (size == 3) {
			size = 4;
		}
		if (i + size > len) {
			break;
		}
		for (uint8_t k = 0; k < size; k++) {
			v |= (uint32_t)m[i + k] << (8 * k);
		}
		i += size;

		if (type == 1) {
			if (tag == 0) {
				g.page = (uint16_t)v;
			} else if (tag == 7) {
				g.size = v > 255 ? 255 : (uint8_t)v;
			} else if (tag == 8) {
				g.id = (uint8_t)v;
			} else if (tag == 9) {
				g.count = v > 0xFFFFu ? 0xFFFFu : (uint16_t)v;
			} else if (tag == 10) {
				if (nsaved < (sizeof(saved)/sizeof(saved[0]))) {
					saved[nsaved++] = g;
				}
			} else if (tag == 11) {
				if (nsaved) {
					g = saved[--nsaved];
				}
			}
		} else if (type == 2) {
			uint32_t u = (size == 4) ? v : (v & 0xFFFFu);
			bool add = false;
			uint32_t first = u;

			if (tag == 0) {
				add = true;
			} else if (tag == 1) {
				if (have_max) {
					add = true;
					u = umax;
					have_max = false;
				} else {
					umin = u;
					have_min = true;
				}
			} else if (tag == 2) {
				if (have_min) {
					add = true;
					first = umin;
					have_min = false;
				} else {
					umax = u;
					have_max = true;
				}
			}
			if (add && nrun < HM_RUNS) {
				run[nrun].first = first;
				run[nrun].last = u;
				nrun++;
			}
		} else if (type == 0) {
			if (tag == 8) {
				struct hm_report *r =
					hm_report_for(out, &n, max, g.id);

				if (r) {
					hm_input(r, &g, (uint8_t)v, run, nrun);
				}
			}
			nrun = 0;
			have_min = false;
			have_max = false;
		}
	}
	return n;
}

static uint16_t hm_bytes(const struct hm_report *r)
{
	return (uint16_t)((r->bits + 7U) / 8U);
}


#define HM_UNBOUND 0xFF
static uint8_t hm_by_len(const struct hm_report *rep, uint8_t nrep,
			 uint16_t len)
{
	uint8_t hit = HM_UNBOUND;

	for (uint8_t k = 0; k < nrep; k++) {
		if (hm_bytes(&rep[k]) != len) {
			continue;
		}
		if (hit != HM_UNBOUND) {
			return HM_UNBOUND;
		}
		hit = k;
	}
	return hit;
}

static int32_t hm_get(const uint8_t *d, uint16_t len, uint16_t off,
		      uint8_t size, bool sgn)
{
	uint32_t v = 0;

	if (!size || size > 32 || (uint32_t)off + size > (uint32_t)len * 8U) {
		return 0;
	}
	for (uint8_t k = 0; k < size; k++) {
		uint16_t bit = (uint16_t)(off + k);

		if (d[bit >> 3] & (1U << (bit & 7))) {
			v |= (uint32_t)1 << k;
		}
	}
	if (sgn && size < 32 && (v & ((uint32_t)1 << (size - 1)))) {
		v |= 0xFFFFFFFFu << size;
	}
	return (int32_t)v;
}

static bool hm_has_kbd(const struct hm_report *r)
{
	if (r->keys_n || r->bm_n) {
		return true;
	}
	for (uint8_t b = 0; b < 8; b++) {
		if (r->mod_bit[b] != HM_NONE) {
			return true;
		}
	}
	return false;
}

static bool hm_has_ptr(const struct hm_report *r)
{
	if ((r->x_off != HM_NONE && r->y_off != HM_NONE) ||
	    r->wheel_off != HM_NONE) {
		return true;
	}
	for (uint8_t b = 0; b < 8; b++) {
		if (r->btn_bit[b] != HM_NONE) {
			return true;
		}
	}
	return false;
}

static bool hm_kbd_decode(const struct hm_report *r, const uint8_t *d,
			  uint16_t len, uint8_t *mods, uint8_t keys[6])
{
	uint8_t n = 0;

	if (!hm_has_kbd(r)) {
		return false;
	}
	*mods = 0;
	memset(keys, 0, 6);
	for (uint8_t b = 0; b < 8; b++) {
		if (r->mod_bit[b] != HM_NONE &&
		    hm_get(d, len, r->mod_bit[b], 1, false)) {
			*mods |= (uint8_t)(1U << b);
		}
	}
	for (uint8_t i = 0; i < r->keys_n; i++) {
		uint8_t k = (uint8_t)hm_get(d, len,
					    (uint16_t)(r->keys_off + 8U * i),
					    8, false);

		if (r->keys_n <= 6) {
			keys[i] = k;
			if (k) {
				n = (uint8_t)(i + 1U);
			}
		} else if (k && n < 6) {
			keys[n++] = k;
		}
	}
	for (uint16_t i = 0; i < r->bm_n && n < 6; i++) {
		uint16_t usage = (uint16_t)(r->bm_first + i);

		if (usage >= 4 &&
		    hm_get(d, len, (uint16_t)(r->bm_off + i), 1, false)) {
			keys[n++] = (uint8_t)usage;
		}
	}
	return true;
}


static bool kbd_decode_len(const uint8_t *d, uint16_t len, uint8_t *mods,
			   uint8_t keys[6])
{
	uint8_t key_off;

	if (len == 8) {
		key_off = 2;
	} else if (len == 7) {
		key_off = 1;
	} else {
		return false;
	}
	*mods = d[0];
	memcpy(keys, d + key_off, 6);
	return true;
}


#define HM_XY 0x01
#define HM_WHEEL 0x02
#define HM_BTN 0x04

static uint8_t hm_mouse_decode(const struct hm_report *r, const uint8_t *d,
			       uint16_t len, int16_t *x, int16_t *y,
			       int8_t *wheel, uint8_t *btn)
{
	uint8_t have = 0;
	int32_t v;

	if (r->x_off != HM_NONE && r->y_off != HM_NONE) {
		v = hm_get(d, len, r->x_off, r->x_size, true);
		*x = (v > 32767) ? 32767 : (v < -32768) ? -32768 : (int16_t)v;
		v = hm_get(d, len, r->y_off, r->y_size, true);
		*y = (v > 32767) ? 32767 : (v < -32768) ? -32768 : (int16_t)v;
		have |= HM_XY;
	}
	if (r->wheel_off != HM_NONE) {
		v = hm_get(d, len, r->wheel_off, r->wheel_size, true);
		*wheel = (v > 127) ? 127 : (v < -128) ? -128 : (int8_t)v;
		have |= HM_WHEEL;
	}
	for (uint8_t b = 0; b < 8; b++) {
		if (r->btn_bit[b] == HM_NONE) {
			continue;
		}
		if (!(have & HM_BTN)) {
			*btn = 0;
			have |= HM_BTN;
		}
		if (hm_get(d, len, r->btn_bit[b], 1, false)) {
			*btn |= (uint8_t)(1U << b);
		}
	}
	return have;
}


static bool mouse_decode_len(const uint8_t *d, uint16_t len, int16_t *x,
			     int16_t *y, int8_t *wheel, uint8_t *btn)
{
	if (len == 7) {
		*x = (int16_t)(d[2] | ((uint16_t)(d[3] & 0x0F) << 8));
		*y = (int16_t)((d[3] >> 4) | ((uint16_t)d[4] << 4));
		if (*x & 0x0800) {
			*x |= (int16_t)0xF000;
		}
		if (*y & 0x0800) {
			*y |= (int16_t)0xF000;
		}
		*btn = d[0];
		*wheel = (int8_t)d[5];
	} else if (len >= 6 && len <= 8) {
		*btn = d[0];
		*x = (int16_t)((uint16_t)d[1] | ((uint16_t)d[2] << 8));
		*y = (int16_t)((uint16_t)d[3] | ((uint16_t)d[4] << 8));
		*wheel = (int8_t)d[5];
	} else if (len >= 4 && len < 6) {
		*btn = d[0];
		*x = (int8_t)d[1];
		*y = (int8_t)d[2];
		*wheel = (int8_t)d[3];
	} else {
		return false;
	}
	return true;
}
