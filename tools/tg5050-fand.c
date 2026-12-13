/* SPDX-License-Identifier: GPL-3.0-only */
/* Retronos TG5050 native hardware daemon (zero-fork steady state):
 *   - Active PWM fan curve (thermal_zone0..2 -> hwmon0/pwm1)
 *   - Performance mode (quiet / balanced / performance -> CPU + Mali-G57 GPU)
 *   - Physical FN toggle switch (GPIO 363, active-LOW: 0=ON, 1=OFF)
 *   - Auto-idle Wi-Fi power-save (10 min < 16 KiB & no active SSH -> off + rmmod)
 *
 * Replaces the BusyBox shell loop to eliminate per-second forks/jitter during
 * gameplay and cut resident RAM from ~2 MiB to < 300 KiB. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <fcntl.h>
#include <glob.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#define FAN_PWM        "/sys/class/hwmon/hwmon0/pwm1"
#define FN_GPIO        "363"
#define FN_VAL         "/sys/class/gpio/gpio363/value"
#define FN_MODE_FILE   "/mnt/SDCARD/.userdata/tg5050/fn_mode"
#define PERF_MODE_FILE "/mnt/SDCARD/.userdata/tg5050/perf_mode"
#define FAN_MODE_FILE  "/mnt/SDCARD/.userdata/tg5050/fan_mode"
#define FN_PERF_FLAG   "/tmp/tg5050_fn_perf"
#define GAME_POWER_FILE "/tmp/tg5050_game_power"
#define GPU_GOV        "/sys/class/devfreq/1800000.gpu/governor"
#define GPU_MAX_FREQ   "/sys/class/devfreq/1800000.gpu/max_freq"
/* TG5050 (A523/T527) proven hardware OPP ceilings (kHz for CPU, Hz for GPU):
 *   policy0 (4x little A55): 408000 .. 1416000 kHz
 *   policy4 (4x big A55):    408000 .. 2160000 kHz
 *   1800000.gpu (Mali-G57):  150000000 .. 888000000 Hz */
#define QUIET_CPU0_MAX "1032000\n"
#define QUIET_CPU4_MAX "1200000\n"
#define QUIET_GPU_MAX  "400000000\n"
#define FULL_GPU_MAX   "888000000\n"

static bool read_line(const char *path, char *buf, size_t n)
{
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	ssize_t r;

	if (fd < 0) return false;
	r = read(fd, buf, n - 1);
	close(fd);
	if (r <= 0) return false;
	buf[r] = '\0';
	while (r > 0 && (buf[r - 1] == '\n' || buf[r - 1] == '\r' || buf[r - 1] == ' '))
		buf[--r] = '\0';
	return true;
}

static bool write_str(const char *path, const char *s)
{
	int fd = open(path, O_WRONLY | O_CLOEXEC);

	if (fd < 0) return false;
	size_t len = strlen(s);
	bool ok = write(fd, s, len) == (ssize_t)len;
	close(fd);
	return ok;
}

static void write_file_create(const char *path, const char *s)
{
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);

	if (fd < 0) return;
	if (write(fd, s, strlen(s)) < 0) { /* best effort */ }
	close(fd);
}

static long long read_ll(const char *path, long long def)
{
	char buf[48], *end;

	if (!read_line(path, buf, sizeof buf)) return def;
	errno = 0;
	long long value = strtoll(buf, &end, 10);
	return errno || end == buf || *end ? def : value;
}

static void set_cpu_profile(const char *gov, bool quiet_cap)
{
	glob_t g;
	char val[32];

	snprintf(val, sizeof val, "%s\n", gov);
	if (glob("/sys/devices/system/cpu/cpufreq/policy*", 0, NULL, &g) == 0) {
		for (size_t i = 0; i < g.gl_pathc; i++) {
			char p[300], hwmax[32];
			const char *cap = NULL;

			snprintf(p, sizeof p, "%s/scaling_governor", g.gl_pathv[i]);
			write_str(p, val);

			if (quiet_cap) {
				if (strstr(g.gl_pathv[i], "policy0"))
					cap = QUIET_CPU0_MAX;
				else
					cap = QUIET_CPU4_MAX;
			} else {
				snprintf(p, sizeof p, "%s/cpuinfo_max_freq", g.gl_pathv[i]);
				if (read_line(p, hwmax, sizeof hwmax)) {
					strncat(hwmax, "\n", sizeof hwmax - strlen(hwmax) - 1);
					cap = hwmax;
				}
			}
			if (cap) {
				snprintf(p, sizeof p, "%s/scaling_max_freq", g.gl_pathv[i]);
				write_str(p, cap);
			}
		}
		globfree(&g);
	}
}

static void set_gpu_profile(const char *gov, const char *max_freq)
{
	char val[32];

	snprintf(val, sizeof val, "%s\n", gov);
	write_str(GPU_GOV, val);
	if (max_freq) write_str(GPU_MAX_FREQ, max_freq);
}

static void wifi_rfkill(int state)
{
	DIR *d = opendir("/sys/class/rfkill");
	struct dirent *e;
	char p[300], type[32];

	if (!d) return;
	while ((e = readdir(d))) {
		if (strncmp(e->d_name, "rfkill", 6) != 0) continue;
		snprintf(p, sizeof p, "/sys/class/rfkill/%s/type", e->d_name);
		if (read_line(p, type, sizeof type) && strcmp(type, "wlan") == 0) {
			snprintf(p, sizeof p, "/sys/class/rfkill/%s/state", e->d_name);
			write_str(p, state ? "1\n" : "0\n");
		}
	}
	closedir(d);
}

static void run_cmd(const char *cmd)
{
	int rc = system(cmd);
	(void)rc;
}

/* Scan /proc directly for an active dropbear child session (argv contains "-2")
 * without spawning ps/grep. */
static bool ssh_session_active(void)
{
	DIR *d = opendir("/proc");
	struct dirent *e;
	bool active = false;

	if (!d) return false;
	while ((e = readdir(d))) {
		if (!isdigit((unsigned char)e->d_name[0])) continue;
		char p[300], buf[512];
		int fd;
		ssize_t n;

		snprintf(p, sizeof p, "/proc/%s/cmdline", e->d_name);
		fd = open(p, O_RDONLY | O_CLOEXEC);
		if (fd < 0) continue;
		n = read(fd, buf, sizeof buf - 1);
		close(fd);
		if (n <= 0) continue;
		buf[n] = '\0';
		if (!strstr(buf, "dropbear")) continue;
		for (ssize_t i = 0; i < n; ) {
			const char *arg = buf + i;
			if (strcmp(arg, "-2") == 0) { active = true; break; }
			i += (ssize_t)strlen(arg) + 1;
		}
		if (active) break;
	}
	closedir(d);
	return active;
}

static void unload_wifi_if_idle(void)
{
	/* Unload AIC8800 kernel modules when Wi-Fi is down; also unload shared
	 * aic8800_bsp if Bluetooth is not active (frees 5 kernel threads + SDIO). */
	run_cmd("rmmod aic8800_fdrv 2>/dev/null");
	if (access("/sys/class/bluetooth/hci0", F_OK) != 0)
		run_cmd("rmmod aic8800_bsp 2>/dev/null");
}

enum { FN_NONE = 0, FN_MUTE, FN_PERF, FN_WIFI };

static int fn_active = FN_NONE;
static bool perf_on = false;

static void apply_fn_off(void)
{
	if (fn_active == FN_MUTE) {
		run_cmd("amixer -c 0 cset name='SPK Switch' on >/dev/null 2>&1");
	} else if (fn_active == FN_PERF) {
		perf_on = false;
		write_file_create(FN_PERF_FLAG, "0\n");
	} else if (fn_active == FN_WIFI) {
		wifi_rfkill(1);
		run_cmd("ifconfig wlan0 up >/dev/null 2>&1");
	}
	fn_active = FN_NONE;
}

static void apply_fn_on(int mode)
{
	if (mode == FN_MUTE) {
		/* Speaker hardware switch; zyperos/diatom plat_mute_poll handles DAC Volume,
		 * headphone/Bluetooth mute, SETMUTE and saved cur_vol cleanly without conflict. */
		run_cmd("amixer -c 0 cset name='SPK Switch' off >/dev/null 2>&1");
		fn_active = FN_MUTE;
	} else if (mode == FN_PERF) {
		perf_on = true;
		write_file_create(FN_PERF_FLAG, "1\n");
		fn_active = FN_PERF;
	} else if (mode == FN_WIFI) {
		run_cmd("ifconfig wlan0 down >/dev/null 2>&1");
		wifi_rfkill(0);
		fn_active = FN_WIFI;
	}
}

static int read_fn_mode(void)
{
	char buf[32];

	if (!read_line(FN_MODE_FILE, buf, sizeof buf)) return FN_MUTE;
	if (strcmp(buf, "performance") == 0) return FN_PERF;
	if (strcmp(buf, "wifi") == 0) return FN_WIFI;
	if (strcmp(buf, "off") == 0) return FN_NONE;
	return FN_MUTE;
}

int main(void)
{
	int cur_pwm = -1, cur_eff = -1; /* 0 quiet, 2 performance */
	unsigned tick = 0;
	long long last_wifi_bytes = 0;
	int wifi_idle_s = 0;
	sigset_t usr1_set;

	sigemptyset(&usr1_set);
	sigaddset(&usr1_set, SIGUSR1);
	sigprocmask(SIG_BLOCK, &usr1_set, NULL);

	if (access("/sys/class/gpio/gpio" FN_GPIO, F_OK) != 0)
		write_str("/sys/class/gpio/export", FN_GPIO "\n");
	write_file_create(FN_PERF_FLAG, "0\n");
	write_file_create(GAME_POWER_FILE, "idle\n");

	for (;;) {
		/* 1. Poll FN switch (GPIO 363 is active-LOW: 0=ON, 1=OFF) */
		char sw[8];
		if (read_line(FN_VAL, sw, sizeof sw)) {
			int mode = read_fn_mode();
			if (sw[0] == '0') {
				if (fn_active != mode) {
					if (fn_active != FN_NONE) apply_fn_off();
					apply_fn_on(mode);
				}
			} else if (fn_active != FN_NONE) {
				apply_fn_off();
			}
		}

		/* 2. Apply performance profile (woken instantaneously by SIGUSR1 from Diatom/UI):
		 *    - User 'performance': CPU/GPU performance @ full clocks
		 *    - FN forcing Performance: full clocks while a game runs; on the
		 *      shelf and menus (game power 'idle') Quiet clocks, so the switch
		 *      left on does not hold the SoC at top clocks and the fan on
		 *    - User 'quiet': always capped to Quiet clocks (even for 3D games)
		 *    - User 'balanced' (Smart Balanced):
		 *        * Shelf / Menu / 2D light|medium games -> Quiet (1.03/1.20 GHz, GPU 400 MHz)
		 *        * 3D / heavy ('full') games or Fast Forward -> Performance (2.16 GHz, GPU 888 MHz) */
		{
			char pbuf[32], gbuf[32] = "idle";
			int mode = 1; /* balanced */
			int eff;
			bool in_game;

			if (read_line(PERF_MODE_FILE, pbuf, sizeof pbuf)) {
				if (strcmp(pbuf, "quiet") == 0) mode = 0;
				else if (strcmp(pbuf, "performance") == 0) mode = 2;
			}
			read_line(GAME_POWER_FILE, gbuf, sizeof gbuf);
			in_game = strcmp(gbuf, "idle") != 0;
			if (mode == 2 || (perf_on && in_game)) {
				eff = 2;
			} else if (mode == 0 || perf_on) {
				eff = 0;
			} else {
				eff = strcmp(gbuf, "full") == 0 ? 2 : 0;
			}
			if (eff != cur_eff) {
				if (eff == 2) {
					set_cpu_profile("performance", false);
					set_gpu_profile("performance", FULL_GPU_MAX);
				} else {
					set_cpu_profile("schedutil", true);
					set_gpu_profile("simple_ondemand", QUIET_GPU_MAX);
				}
				cur_eff = eff;
			}
		}

		/* 3. PWM fan curve every 3s */
		if ((tick % 3) == 0) {
			int eff = cur_eff < 0 ? 1 : cur_eff;

			if (access(FAN_PWM, W_OK) == 0) {
				char fbuf[16] = "auto";
				int target = cur_pwm < 0 ? 0 : cur_pwm;

				read_line(FAN_MODE_FILE, fbuf, sizeof fbuf);
				if (strcmp(fbuf, "0") == 0) target = 0;
				else if (strcmp(fbuf, "1") == 0) target = 75;
				else if (strcmp(fbuf, "2") == 0) target = 135;
				else if (strcmp(fbuf, "3") == 0) target = 195;
				else if (strcmp(fbuf, "4") == 0) target = 255;
				else {
					static const char *const zones[3] = {
						"/sys/class/thermal/thermal_zone0/temp",
						"/sys/class/thermal/thermal_zone1/temp",
						"/sys/class/thermal/thermal_zone2/temp",
					};
					long long tmax = LLONG_MIN;
					for (int i = 0; i < 3; i++) {
						long long t = read_ll(zones[i], LLONG_MIN);
						if (t >= -40000 && t <= 150000 && t > tmax) tmax = t;
					}
					if (tmax == LLONG_MIN) target = 255;
					else if (eff == 2) {
						if (tmax >= 65000) target = 255;
						else if (tmax >= 54000) target = 185;
						else if (tmax >= 44000) target = 120;
						else if (tmax <= 40000) target = 0;
					} else if (eff == 0) {
						if (tmax >= 75000) target = 200;
						else if (tmax >= 64000) target = 90;
						else if (tmax <= 58000) target = 0;
					} else {
						if (tmax >= 72000) target = 255;
						else if (tmax >= 62000) target = 170;
						else if (tmax >= 54000) target = 100;
						else if (tmax <= 48000) target = 0;
					}
				}
				if (target != cur_pwm) {
					char out[16];
					snprintf(out, sizeof out, "%d\n", target);
					if (write_str(FAN_PWM, out)) cur_pwm = target;
				}
			}
		}

		/* 3. Auto-idle Wi-Fi power-save every 30s (10 min < 16 KiB & no SSH) */
		if ((tick % 30) == 0) {
			char op[16];
			if (read_line("/sys/class/net/wlan0/operstate", op, sizeof op) &&
			    strcmp(op, "up") == 0) {
				long long rx = read_ll("/sys/class/net/wlan0/statistics/rx_bytes", 0);
				long long tx = read_ll("/sys/class/net/wlan0/statistics/tx_bytes", 0);
				long long tot = rx + tx;
				long long diff = tot - last_wifi_bytes;
				last_wifi_bytes = tot;
				if (diff >= 16384 || ssh_session_active() ||
				    access("/var/run/hostapd/wlan0", F_OK) == 0) {
					wifi_idle_s = 0;
				} else {
					wifi_idle_s += 30;
					if (wifi_idle_s >= 600) {
						run_cmd("/etc/init.d/wpa_supplicant stop >/dev/null 2>&1");
						run_cmd("ifconfig wlan0 down >/dev/null 2>&1");
						wifi_rfkill(0);
						unload_wifi_if_idle();
						wifi_idle_s = 0;
					}
				}
			} else {
				wifi_idle_s = 0;
				last_wifi_bytes = 0;
			}
		}

		{
			struct timespec ts = { .tv_sec = 1, .tv_nsec = 0 };
			int sig = sigtimedwait(&usr1_set, NULL, &ts);
			if (sig != SIGUSR1) tick++;
		}
	}
	return 0;
}
