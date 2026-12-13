/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_TG5050_LEVELS_H
#define ZYPEROS_TG5050_LEVELS_H

/* TrimUI Smart Pro S (TG5050 / sun55iw3 audiocodec):
 * Exact ALSA control name proven from kernel binary: "DAC Volume". */
#include "pixel2_levels.h"

#undef GAIN_CTL
#define GAIN_CTL "DAC Volume"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static inline long tg5050_dac_raw(int vol, long min, long max)
{
	return vol <= 0 ? min : min + (max - min) * (50 + vol * 5 / 2) / 100;
}

static inline bool tg5050_fn_mute(const char *userdata)
{
	char path[320], mode[32] = "";
	FILE *f = fopen("/sys/class/gpio/gpio363/value", "r");
	if (!f) return false;
	int c = fgetc(f);
	fclose(f);
	if (c != '0') return false;
	if (snprintf(path, sizeof path, "%s/fn_mode", userdata) >= (int)sizeof path) return false;
	f = fopen(path, "r");
	if (f) {
		if (!fgets(mode, sizeof mode, f)) mode[0] = '\0';
		fclose(f);
	}
	return mode[0] == '\0' || mode[0] == '\n' || strncmp(mode, "mute", 4) == 0;
}

#endif
