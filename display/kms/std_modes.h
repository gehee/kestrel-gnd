/*
 * Standard HDMI timings (CEA-861) a screen may take without listing them, for
 * DISPLAY > Screen Mode's "not listed" choices.
 *
 * A screen's EDID is not the whole of what it shows: Caddx's stock VRX Pro app
 * sets its HDMI output from a table of these very timings (720p and 1080p at
 * 50, 60, 100 and 120 Hz, as drmModeModeInfo in ar_ldy_gnd 18.21.10) whatever
 * the screen lists, so a 1080p100 picture goes out at 100 Hz on glasses that
 * list only 60 and 120. Seen here too: an Alienware that lists no 100 Hz mode
 * showed 1080p100 at 100 Hz (2026-11-28). They are never used unless the user
 * picks one - the made-up CVT timings this used to drive above 60 Hz left
 * XREAL glasses black - and a pick goes on trial like any other mode.
 *
 * 1080p100 is 1080p120's 297 MHz clock with longer lines, 1080p50 is 1080p60's
 * likewise: a sink that takes the one usually takes the other.
 */
#ifndef KMS_STD_MODES_H
#define KMS_STD_MODES_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <xf86drmMode.h>

#include "display/mode_key.h"

struct kms_std_mode {
	uint32_t clock;                                    /* kHz */
	uint16_t hd, hss, hse, ht, vd, vss, vse, vt;
	uint32_t hz;
};

static const struct kms_std_mode kms_std_modes[] = {
	{ 297000, 1920, 2008, 2052, 2200, 1080, 1084, 1089, 1125, 120 },   /* VIC 63 */
	{ 297000, 1920, 2448, 2492, 2640, 1080, 1084, 1089, 1125, 100 },   /* VIC 64 */
	{ 148500, 1920, 2008, 2052, 2200, 1080, 1084, 1089, 1125,  60 },   /* VIC 16 */
	{ 148500, 1920, 2448, 2492, 2640, 1080, 1084, 1089, 1125,  50 },   /* VIC 31 */
	{ 148500, 1280, 1390, 1430, 1650,  720,  725,  730,  750, 120 },   /* VIC 47 */
	{ 148500, 1280, 1720, 1760, 1980,  720,  725,  730,  750, 100 },   /* VIC 41 */
	{  74250, 1280, 1390, 1430, 1650,  720,  725,  730,  750,  60 },   /* VIC 4 */
	{  74250, 1280, 1720, 1760, 1980,  720,  725,  730,  750,  50 },   /* VIC 19 */
};
#define KMS_STD_MODE_COUNT ((int)(sizeof(kms_std_modes) / sizeof(kms_std_modes[0])))

/* The standard timing for w x h @ hz into *m; 0 if there is none. */
static inline int kms_std_mode(uint16_t w, uint16_t h, uint32_t hz, drmModeModeInfo *m)
{
	for (int i = 0; i < KMS_STD_MODE_COUNT; i++) {
		const struct kms_std_mode *s = &kms_std_modes[i];
		if (s->hd != w || s->vd != h || s->hz != hz) continue;
		memset(m, 0, sizeof(*m));
		m->clock = s->clock;
		m->hdisplay = s->hd; m->hsync_start = s->hss; m->hsync_end = s->hse; m->htotal = s->ht;
		m->vdisplay = s->vd; m->vsync_start = s->vss; m->vsync_end = s->vse; m->vtotal = s->vt;
		m->vrefresh = s->hz;
		m->flags = DRM_MODE_FLAG_PHSYNC | DRM_MODE_FLAG_PVSYNC;   /* as stock's: 0x5 */
		m->type = DRM_MODE_TYPE_USERDEF;
		snprintf(m->name, sizeof(m->name), "%ux%u", s->hd, s->vd);
		return 1;
	}
	return 0;
}

/* Whether the connector lists w x h @ hz at exactly the standard timing's rate
 * (within 0.05%, as Screen Mode Auto counts "in step"). A CPO1F41 lists
 * 1080p120 at 120.192 Hz: the standard 120.000 is then worth offering too -
 * twice a 60 fps camera, where 120.192 asks the camera for 60.096 fps, faster
 * than its 60 fps mode goes. */
static inline int kms_std_listed_exactly(const drmModeConnector *conn, const drmModeModeInfo *std_mode)
{
	const double want = std_mode->clock * 1000.0 / std_mode->htotal / std_mode->vtotal;
	for (int i = 0; conn && i < conn->count_modes; i++) {
		const drmModeModeInfo *c = &conn->modes[i];
		if (c->hdisplay != std_mode->hdisplay || c->vdisplay != std_mode->vdisplay ||
		    (c->flags & DRM_MODE_FLAG_INTERLACE) || !c->htotal || !c->vtotal) continue;
		const double hz = c->clock * 1000.0 / c->htotal / c->vtotal;
		if (hz > want * 0.9995 && hz < want * 1.0005) return 1;
	}
	return 0;
}

/* Whether the connector lists w x h @ hz itself (progressive). */
static inline int kms_mode_listed(const drmModeConnector *conn, uint16_t w, uint16_t h, uint32_t hz)
{
	for (int i = 0; conn && i < conn->count_modes; i++)
		if (conn->modes[i].hdisplay == w && conn->modes[i].vdisplay == h && conn->modes[i].vrefresh == hz &&
		    !(conn->modes[i].flags & DRM_MODE_FLAG_INTERLACE))
			return 1;
	return 0;
}

/*
 * FAST: w x h @ hz drawn as fast as a faster listed mode at that size, then
 * held - its clock and lines, the frame made longer with blank lines after
 * the picture (the front porch, where VRR and Refresh Sync FOLLOW lengthen a
 * frame too). The screen sees a line rate it already knows and only a longer
 * vertical blank: the likeliest way to get 100 Hz out of a 120 Hz screen.
 * 1080p100 from a 240 Hz mode draws the picture in 3.9 ms instead of 9.6: the
 * middle of the screen lit 2.9 ms sooner, the bottom 5.7. Not a standard
 * timing - more screens refuse it than a standard one - but an Alienware that
 * lists 240 Hz took it (2026-11-28).
 *
 * base_hz: the listed rate whose lines it keeps; 0, the fastest. The frame is
 * made long enough that the refresh lands on hz or just under it, never over:
 * a camera held to it (Refresh Sync LEAD) slows down freely but speeds up only
 * by its sensor mode's headroom. Into *m; 0 where there is no such listed
 * mode at least 15% faster.
 */
static inline int kms_fast_mode_from(const drmModeConnector *conn, uint16_t w, uint16_t h, uint32_t hz,
                                     uint32_t base_hz, drmModeModeInfo *m)
{
	const drmModeModeInfo *base = NULL;
	for (int i = 0; conn && hz && i < conn->count_modes; i++) {
		const drmModeModeInfo *c = &conn->modes[i];
		if (c->hdisplay != w || c->vdisplay != h || (c->flags & DRM_MODE_FLAG_INTERLACE)) continue;
		if (c->vrefresh * 100 < hz * 115 || !c->clock || !c->htotal) continue;
		if (base_hz && c->vrefresh != base_hz) continue;
		if (!base || c->vrefresh > base->vrefresh ||
		    (c->vrefresh == base->vrefresh && c->clock > base->clock)) base = c;
	}
	if (!base) return 0;
	const double lines = (base->clock * 1000.0) / ((double)base->htotal * hz);
	uint32_t vt = (uint32_t)lines;
	if (lines - vt > 1e-6) vt++;   /* at or under hz */
	if (vt > 0xffff || vt <= base->vtotal) return 0;
	*m = *base;
	m->vsync_start = (uint16_t)(vt - (base->vtotal - base->vsync_start));
	m->vsync_end = (uint16_t)(m->vsync_start + (base->vsync_end - base->vsync_start));
	m->vtotal = (uint16_t)vt;
	m->vrefresh = hz;
	m->type = DRM_MODE_TYPE_USERDEF;
	snprintf(m->name, sizeof(m->name), "%ux%u", w, h);
	return 1;
}
static inline int kms_fast_mode(const drmModeConnector *conn, uint16_t w, uint16_t h, uint32_t hz,
                                drmModeModeInfo *m)
{
	return kms_fast_mode_from(conn, w, h, hz, 0, m);
}

/* The listed rates FAST w x h @ hz can be built from (kms_fast_mode_from's
 * base_hz), fastest first, each once; how many, at most max. */
static inline int kms_fast_bases(const drmModeConnector *conn, uint16_t w, uint16_t h, uint32_t hz,
                                 uint32_t *out, int max)
{
	int n = 0;
	for (int i = 0; conn && hz && i < conn->count_modes; i++) {
		const drmModeModeInfo *c = &conn->modes[i];
		if (c->hdisplay != w || c->vdisplay != h || (c->flags & DRM_MODE_FLAG_INTERLACE)) continue;
		if (c->vrefresh * 100 < hz * 115 || !c->clock || !c->htotal) continue;
		int seen = 0;
		for (int k = 0; k < n; k++) seen |= out[k] == c->vrefresh;
		if (seen || n >= max) continue;
		int at = n++;
		while (at > 0 && out[at - 1] < c->vrefresh) { out[at] = out[at - 1]; at--; }
		out[at] = c->vrefresh;
	}
	return n;
}

#endif
