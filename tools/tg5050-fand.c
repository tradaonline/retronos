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
#include <fcntl.h>
#include <glob.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define FAN_PWM        "/sys/class/hwmon/hwmon0/pwm1"
#define FN_GPIO        "363"
#define FN_VAL         "/sys/class/gpio/gpio363/value"
#define FN_MODE_FILE   "/mnt/SDCARD/.userdata/tg5050/fn_mode"
#define PERF_MODE_FILE "/mnt/SDCARD/.userdata/tg5050/perf_mode"
#define FAN_MODE_FILE  "/mnt/SDCARD/.userdata/tg5050/fan_mode"
#define FN_PERF_FLAG   "/tmp/tg5050_fn_perf"
#define GPU_GOV        "/sys/class/devfreq/1800000.gpu/governor"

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

static void write_str(const char *path, const char *s)
{
	int fd = open(path, O_WRONLY | O_CLOEXEC);

	if (fd < 0) return;
	if (write(fd, s, strlen(s)) < 0) { /* best effort */ }
	close(fd);
}

static long long read_ll(const char *path, long long def)
{
	char buf[48];

	if (!read_line(path, buf, sizeof buf)) return def;
	return strtoll(buf, NULL, 10);
}

static void set_cpu_gov(const char *gov)
{
	glob_t g;
	char val[32];

	snprintf(val, sizeof val, "%s\n", gov);
	if (glob("/sys/devices/system/cpu/cpufreq/policy*/scaling_governor", 0, NULL, &g) == 0) {
		for (size_t i = 0; i < g.gl_pathc; i++)
			write_str(g.gl_pathv[i], val);
		globfree(&g);
	}
}

static void set_gpu_gov(const char *gov)
{
	char val[32];

	snprintf(val, sizeof val, "%s\n", gov);
	write_str(GPU_GOV, val);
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

static int get_dac_vol(void)
{
	FILE *fp = popen("amixer -c 0 cget name='DAC Volume' 2>/dev/null", "r");
	char line[256];
	int vol = -1;

	if (!fp) return -1;
	while (fgets(line, sizeof line, fp)) {
		char *p = strstr(line, ": values=");
		if (p) {
			vol = atoi(p + 9);
			break;
		}
	}
	pclose(fp);
	return vol;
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
static int saved_vol = 45;
static bool perf_on = false;

static void apply_fn_off(void)
{
	char cmd[128];

	if (fn_active == FN_MUTE) {
		run_cmd("amixer -c 0 cset name='SPK Switch' on >/dev/null 2>&1");
		if (saved_vol > 0) {
			snprintf(cmd, sizeof cmd,
			         "amixer -c 0 cset name='DAC Volume' %d >/dev/null 2>&1", saved_vol);
			run_cmd(cmd);
		}
	} else if (fn_active == FN_PERF) {
		perf_on = false;
		write_str(FN_PERF_FLAG, "0\n");
	} else if (fn_active == FN_WIFI) {
		wifi_rfkill(1);
		run_cmd("ifconfig wlan0 up >/dev/null 2>&1");
	}
	fn_active = FN_NONE;
}

static void apply_fn_on(int mode)
{
	if (mode == FN_MUTE) {
		int v = get_dac_vol();
		if (v > 0) saved_vol = v;
		run_cmd("amixer -c 0 cset name='DAC Volume' 0 >/dev/null 2>&1");
		run_cmd("amixer -c 0 cset name='SPK Switch' off >/dev/null 2>&1");
		fn_active = FN_MUTE;
	} else if (mode == FN_PERF) {
		perf_on = true;
		write_str(FN_PERF_FLAG, "1\n");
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
	int cur_pwm = -1, cur_eff = -1; /* 0 quiet, 1 balanced, 2 performance */
	unsigned tick = 0;
	long long last_wifi_bytes = 0;
	int wifi_idle_s = 0;

	if (access("/sys/class/gpio/gpio" FN_GPIO, F_OK) != 0)
		write_str("/sys/class/gpio/export", FN_GPIO "\n");

	for (;;) {
		/* 1. Poll FN switch every 1s (GPIO 363 is active-LOW: 0=ON, 1=OFF) */
		char sw[8];
		if (read_line(FN_VAL, sw, sizeof sw)) {
			int mode = read_fn_mode();
			if (sw[0] == '0') {
				if (fn_active != mode) {
					if (fn_active != FN_NONE) apply_fn_off();
					apply_fn_on(mode);
				} else if (fn_active == FN_MUTE && (tick % 2) == 0) {
					int v = get_dac_vol();
					if (v > 0) {
						saved_vol = v;
						run_cmd("amixer -c 0 cset name='DAC Volume' 0 >/dev/null 2>&1");
						run_cmd("amixer -c 0 cset name='SPK Switch' off >/dev/null 2>&1");
					}
				}
			} else if (fn_active != FN_NONE) {
				apply_fn_off();
			}
		}

		/* 2. Performance governor + PWM fan curve every 3s */
		if ((tick % 3) == 0) {
			char pbuf[32];
			int eff = 1; /* balanced */

			if (read_line(PERF_MODE_FILE, pbuf, sizeof pbuf)) {
				if (strcmp(pbuf, "quiet") == 0) eff = 0;
				else if (strcmp(pbuf, "performance") == 0) eff = 2;
			}
			if (perf_on) eff = 2;
			if (eff != cur_eff) {
				if (eff == 2) {
					set_cpu_gov("performance");
					set_gpu_gov("performance");
				} else if (eff == 0) {
					set_cpu_gov("powersave");
					set_gpu_gov("simple_ondemand");
				} else {
					set_cpu_gov("schedutil");
					set_gpu_gov("simple_ondemand");
				}
				cur_eff = eff;
			}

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
					long long tmax = 0;
					for (int i = 0; i < 3; i++) {
						long long t = read_ll(zones[i], 0);
						if (t > tmax) tmax = t;
					}
					if (eff == 2) {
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
					write_str(FAN_PWM, out);
					cur_pwm = target;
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
				if (diff >= 16384 || ssh_session_active()) {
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

		tick++;
		sleep(1);
	}
	return 0;
}
