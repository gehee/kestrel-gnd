/*
 * DISPLAY > Screen Mode's saved key, read and written in one place (no libdrm
 * needed).
 */
#ifndef KMS_MODE_KEY_H
#define KMS_MODE_KEY_H

#include <stdio.h>
#include <string.h>

/*
 * Screen Mode's saved key: "1920x1080@100" as the screen lists it, "@100!" its
 * standard timing, "@100F" FAST from the fastest listed mode, "@100F120" FAST
 * from the listed 120 Hz one. kind: 0 listed, 1 standard, 2 FAST; fast_base 0
 * for the fastest. 1 if it reads as one.
 */
struct kms_mode_key {
	unsigned w, h, hz;
	int kind;
	unsigned fast_base;
};
static inline int kms_parse_mode_key(const char *s, struct kms_mode_key *k)
{
	memset(k, 0, sizeof(*k));
	int used = 0;
	if (!s || sscanf(s, "%ux%u@%u%n", &k->w, &k->h, &k->hz, &used) != 3) return 0;
	const char *t = s + used;
	if (*t == '!') { k->kind = 1; return t[1] == 0; }
	if (*t == 'F') {
		k->kind = 2;
		if (t[1] && sscanf(t + 1, "%u", &k->fast_base) != 1) return 0;
		return 1;
	}
	return *t == 0;
}
static inline void kms_format_mode_key(char *out, size_t n, unsigned w, unsigned h, unsigned hz, int kind,
                                       unsigned fast_base)
{
	if (kind == 2 && fast_base) snprintf(out, n, "%ux%u@%uF%u", w, h, hz, fast_base);
	else snprintf(out, n, "%ux%u@%u%s", w, h, hz, kind == 2 ? "F" : kind == 1 ? "!" : "");
}

#endif
