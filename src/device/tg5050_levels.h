/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_TG5050_LEVELS_H
#define ZYPEROS_TG5050_LEVELS_H

/* TrimUI Smart Pro S (TG5050 / sun55iw3 audiocodec):
 * Exact ALSA control name proven from kernel binary: "DAC Volume". */
#include "pixel2_levels.h"

#undef GAIN_CTL
#define GAIN_CTL "DAC Volume"

#endif
