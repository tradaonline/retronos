/* SPDX-License-Identifier: GPL-3.0-only */
/* check-tg5050-gpuclock: the TG5050's GPU clock changes (tg5050-gpuclock.h)
 * against a stand-in GPU that hangs as the real one does: its clock's source
 * changed while it sleeps, then woken. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "tg5050-gpuclock.h"

static bool held, awake, perf, broken, hung, no_policy;
static long max_mhz;
static int fails;

/* The own PLL is the source above 600 MHz; simple_ondemand on a sleeping
 * GPU takes the lowest clock */
static bool own_pll(void) { return perf && max_mhz > 600; }

static bool wr(const char *path, const char *s)
{
	bool was = own_pll();

	if (!strcmp(path, GPU_POLICY)) {
		if (no_policy) return false;
		held = !strcmp(s, "always_on\n");
		if (held && !awake) {
			awake = true;
			if (broken) hung = true;
		}
		return true;
	}
	if (!strcmp(path, GPU_GOV)) perf = !strcmp(s, "performance\n");
	else if (!strcmp(path, GPU_MAX_FREQ)) max_mhz = atol(s) / 1000000;
	else return false;
	if (own_pll() != was && !awake) broken = true;
	return true;
}

static void start(void)   /* as the driver starts: 888 MHz, asleep */
{
	held = awake = broken = hung = no_policy = false;
	perf = true;
	max_mhz = 888;
}

static void sleep_and_wake(void)
{
	if (!held) awake = false;
	if (!awake && broken) hung = true;
	awake = true;
	if (!held) awake = false;
}

static void ok(bool good, const char *what)
{
	printf("  %s %s\n", good ? "ok  " : "FAIL", what);
	if (!good) fails++;
}

int main(void)
{
	bool good = true;

	start();
	wr(GPU_GOV, "simple_ondemand\n");
	wr(GPU_MAX_FREQ, "400000000\n");
	sleep_and_wake();
	ok(hung, "the stand-in hangs when a sleeping GPU's clock source changes");

	start();
	for (int i = 0; i < 100; i++) {
		good = gpu_clock_set(wr, "simple_ondemand\n", "400000000\n") && good;
		good = good && !perf && max_mhz == 400 && !held;
		sleep_and_wake();
		good = gpu_clock_set(wr, "performance\n", "888000000\n") && good;
		good = good && perf && max_mhz == 888 && !held;
		sleep_and_wake();
	}
	ok(good, "full and quiet clocks set, the GPU free to sleep after each");
	ok(!hung, "a sleeping GPU's clocks change without a hang");

	start();
	no_policy = true;
	good = !gpu_clock_set(wr, "simple_ondemand\n", "400000000\n");
	ok(good && perf && max_mhz == 888, "a GPU that can't be kept awake keeps its clocks, and it is said");
	return fails != 0;
}
