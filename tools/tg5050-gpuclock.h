/* SPDX-License-Identifier: GPL-3.0-only */
/* The TG5050's GPU clocks, changed with the GPU awake.
 *
 * 888 MHz comes from the GPU's own PLL, the clocks up to 600 MHz from the
 * peripheral PLL. While the GPU sleeps its driver has that own PLL stopped,
 * and the clock's source changed then hangs the whole SoC (screen, card and
 * watchdog with it) at the GPU's next wake. Measured with the stock 5.15.147
 * kernel, 888 <-> 400 MHz: asleep, the first change hung it; awake, 1000
 * changes with a sleep and a wake after each did not.
 *
 * power_policy always_on powers the GPU before its write returns (Mali's
 * kbase_pm_set_policy), and coarse_demand, the driver's default, lets it
 * sleep again. */
#ifndef TG5050_GPUCLOCK_H
#define TG5050_GPUCLOCK_H

#include <stdbool.h>

#define GPU_GOV      "/sys/class/devfreq/1800000.gpu/governor"
#define GPU_MAX_FREQ "/sys/class/devfreq/1800000.gpu/max_freq"
#define GPU_POLICY   "/sys/class/devfreq/1800000.gpu/device/power_policy"

/* wr writes a line to a sysfs file, false when it could not. False when the
 * clocks are not as asked: unchanged if the GPU could not be kept awake. */
static bool gpu_clock_set(bool (*wr)(const char *path, const char *s),
                          const char *gov, const char *max_freq)
{
	bool ok;

	if (!wr(GPU_POLICY, "always_on\n")) return false;
	ok = wr(GPU_GOV, gov);
	ok = wr(GPU_MAX_FREQ, max_freq) && ok;
	return wr(GPU_POLICY, "coarse_demand\n") && ok;
}

#endif
