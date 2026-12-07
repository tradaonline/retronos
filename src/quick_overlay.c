/* SPDX-License-Identifier: GPL-3.0-only */
/* Quick Controls Overlay (HOME button): a native ZyperOS 3x2 card modal
 * drawn directly with ZyperOS's design-system primitives (ds/panel.h,
 * ui_round_rect, ui_glyph_draw, theme()) so every tile has generous padding
 * and zero border overlap:
 *   Row 1: Performance (Quiet/Balanced/Performance), Fan (Auto/0..4), Wi-Fi
 *   Row 2: Bluetooth, Audio (Mute/Volume %), Vibration (On/Off + haptic buzz) */
#include "panel.h"
#include "bt.h"
#include "db.h"
#include "wifi.h"
#include "ds/panel.h"

#include <fcntl.h>
#include <linux/input.h>
#include <pthread.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#define QO_FAN_PWM "/sys/class/hwmon/hwmon0/pwm1"

static const char *const PERF_KEYS[]   = { "quiet", "balanced", "performance" };
static const char *const PERF_LABELS[] = { "Quiet", "Balanced", "Performance" };

static const char *const FAN_KEYS[]    = { "auto", "0", "1", "2", "3", "4" };
static const char *const FAN_LABELS[]  = { "Auto", "Off (0)", "Level 1", "Level 2", "Level 3", "Max (4)" };
static const int         FAN_PWMS[]    = { -1,     0,         75,        135,       195,       255 };

static int read_key_index(const char *file, const char *const *keys, int n, int def)
{
	char path[512], buf[32] = "";
	FILE *f;

	snprintf(path, sizeof path, "%s/%s", P_USERDATA, file);
	f = fopen(path, "r");
	if (f) {
		if (!fgets(buf, sizeof buf, f)) buf[0] = '\0';
		fclose(f);
	}
	for (int i = 0; i < n; i++)
		if (!strncmp(buf, keys[i], strlen(keys[i]))) return i;
	return def;
}

static void write_key(const char *file, const char *val)
{
	char path[512];
	FILE *f;

	snprintf(path, sizeof path, "%s/%s", P_USERDATA, file);
	f = fopen(path, "w");
	if (f) {
		fprintf(f, "%s\n", val);
		fclose(f);
	}
}

static void fan_write_pwm(int pwm)
{
	FILE *f;

	if (pwm < 0) return;
	f = fopen(QO_FAN_PWM, "w");
	if (f) {
		fprintf(f, "%d\n", pwm);
		fclose(f);
	}
}

/* Short haptic pulse on pwm-vibrator (event1 on TG5050) when Vibration is enabled.
 * Keep fd open across pulses: closing an input-ff fd immediately invokes
 * input_ff_flush() in the kernel and cancels the running effect. */
static void vibrator_pulse(void)
{
	static int vib_fd = -2;
	static int vib_id = -1;
	struct input_event play;

	if (vib_fd == -2) {
		char path[32], name[64];

		vib_fd = -1;
		for (int i = 0; i < 8; i++) {
			int fd;

			snprintf(path, sizeof path, "/dev/input/event%d", i);
			fd = open(path, O_RDWR | O_NONBLOCK | O_CLOEXEC);
			if (fd < 0) continue;
			name[0] = '\0';
			if (ioctl(fd, EVIOCGNAME(sizeof name), name) >= 0 &&
			    strstr(name, "vibrator")) {
				struct ff_effect eff;

				memset(&eff, 0, sizeof eff);
				eff.type = FF_RUMBLE;
				eff.id = -1;
				eff.u.rumble.strong_magnitude = 0xC000;
				eff.u.rumble.weak_magnitude = 0xC000;
				eff.replay.length = 90;
				if (ioctl(fd, EVIOCSFF, &eff) == 0) {
					vib_fd = fd;
					vib_id = eff.id;
					break;
				}
			}
			close(fd);
		}
	}
	if (vib_fd < 0 || vib_id < 0) return;
	memset(&play, 0, sizeof play);
	play.type = EV_FF;
	play.code = (unsigned short)vib_id;
	play.value = 1;
	if (write(vib_fd, &play, sizeof play) < 0) { /* ignore */ }
}

static pthread_mutex_t g_led_mx = PTHREAD_MUTEX_INITIALIZER;

static void *stick_leds_thread(void *arg)
{
	bool on = (arg != NULL);
	const ds_theme *thm = theme();
	int r = on ? (int)(thm->accent.r * 55 / 100) : 0;
	int g = on ? (int)(thm->accent.g * 55 / 100) : 0;
	int b = on ? (int)(thm->accent.b * 55 / 100) : 0;
	char path[64];

	/* 20 ms per channel write proven ZERO_ERRORS on TG5050 sunxi_ledc
	 * (3 ms caused sunxi_ledc_complete led xfer timeout). */
	pthread_mutex_lock(&g_led_mx);
	for (int i = 1; i <= 16; i++) {
		static const char ch[3] = { 'r', 'g', 'b' };
		int val[3] = { r, g, b };

		for (int c = 0; c < 3; c++) {
			FILE *f;

			snprintf(path, sizeof path, "/sys/class/leds/sunxi_led%d%c/brightness", i, ch[c]);
			f = fopen(path, "w");
			if (f) {
				fprintf(f, "%d\n", val[c]);
				fclose(f);
			}
			usleep(20000);
		}
	}
	pthread_mutex_unlock(&g_led_mx);
	return NULL;
}

static void stick_leds_apply(bool on)
{
	pthread_t tid;

	if (pthread_create(&tid, NULL, stick_leds_thread, on ? (void *)1 : NULL) == 0)
		pthread_detach(tid);
}

static bool bt_is_up(void)
{
	return access("/sys/class/bluetooth/hci0", F_OK) == 0;
}

static bool wifi_is_up(char *sub, size_t n)
{
	char ssid[64] = "", ip[64] = "";
	wifi_state st = wifi_status(ssid, sizeof ssid, ip, sizeof ip);

	if (st == WIFI_CONNECTED && ssid[0]) {
		snprintf(sub, n, "%s", ssid);
		return true;
	}
	if (st != WIFI_OFF) {
		snprintf(sub, n, "On");
		return true;
	}
	snprintf(sub, n, "Off");
	return false;
}

static void draw_quick_panel(SDL_Renderer *r, const menu_row *rows, const int *marks,
                             int n, int sel, const char *legend)
{
	const ds_theme *thm = theme();
	TTF_Font *fh = ui_font(UI_F_MENU), *fl = ui_font(UI_F_MENU), *fs = ui_font(UI_F_META);
	const int lh = ui_font_line(UI_F_MENU), ll = ui_font_line(UI_F_MENU), ls = ui_font_line(UI_F_META);
	const int cols = 3, rows_n = 2;
	const int pad = 32, gap = 18, th = 166;
	SDL_Rect panel;
	int inner, tw, y, gx, gy;

	panel.w = ZYPEROS_SCREEN_W - 120;
	inner = panel.w - 2 * pad;
	tw = (inner - (cols - 1) * gap) / cols;
	panel.h = 22 + lh + 14 + DS_RULE + 22 + rows_n * th + (rows_n - 1) * gap + 22 + KEYHINTS_ROW + 20;
	panel.x = (ZYPEROS_SCREEN_W - panel.w) / 2;
	panel.y = (ZYPEROS_SCREEN_H - panel.h) / 2;

	ds_panel_slab(r, &panel, CFG_NO_COLOR, true);
	SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

	y = panel.y + 22;
	ui_text(r, fh, "Quick Controls", panel.x + panel.w / 2, ui_line_y(UI_F_MENU, y), 0, UI_TEXT_SOFT);
	y += lh + 14;
	ds_panel_rule(r, panel.x + pad, y, inner, ui_col(thm->edge, 255));
	gy = y + DS_RULE + 22;
	gx = panel.x + pad;

	for (int i = 0; i < n; i++) {
		int col = i % cols, row = i / cols;
		SDL_Rect card = { gx + col * (tw + gap), gy + row * (th + gap), tw, th };
		bool on = (i == sel);
		SDL_Color ink = on ? ui_col(thm->on_accent, 255) : UI_TEXT;
		SDL_Color sub_col = on ? ui_col(thm->on_accent, 220) : UI_TEXT_DIM;
		const char *lab = rows[i].label ? rows[i].label : "";
		const char *val = rows[i].value ? rows[i].value : "";
		TTF_Font *fn = ui_text_width(fl, lab) <= tw - 24 ? fl : fs;
		ui_font_role fn_role = fn == fl ? UI_F_MENU : UI_F_META;

		ui_round_rect(r, &card, DS_RADIUS_CARD,
		              ui_col(on ? thm->accent : thm->raised, 255));
		ui_glyph_draw(r, (ui_glyph)marks[i], card.x + card.w / 2, card.y + 42, 40, ink);
		ui_text(r, fn, lab, card.x + card.w / 2,
		        ui_line_y(fn_role, card.y + 76), 0, ink);
		ui_text(r, fs, val, card.x + card.w / 2,
		        ui_line_y(UI_F_META, card.y + 76 + ll + 6), 0, sub_col);
		(void)ls;
	}

	ds_panel_legend(r, legend, panel.x + pad, panel.x + panel.w - pad,
	                gy + rows_n * th + (rows_n - 1) * gap + 22 + KEYHINTS_ROW / 2);
}

void quick_overlay(app *a)
{
	enum { QO_PERF = 0, QO_FAN = 1, QO_WIFI = 2, QO_BT = 3, QO_LEDS = 4, QO_VIB = 5, QO_N = 6 };
	static const int marks[QO_N] = {
		UI_GLYPH_CHARGE,
		UI_GLYPH_REPEAT,
		UI_GLYPH_WIFI,
		UI_GLYPH_BEACON,
		UI_GLYPH_WAND,
		UI_GLYPH_HEART,
	};
	static const char *const ONOFF_KEYS[] = { "on", "off" };
	char wifi_sub[64], bt_sub[32], legend[128];
	menu_row rows[QO_N];
	int sel = 0, lv;
	bool wifi_on = false, bt_on = false, leds_on = false, vib_on = true, dirty = true;
	float k;

	keyhints_pack((const key_hint[]){
	                  { "A", "Toggle" },
	                  { "B", "Close"  },
	              }, 2, legend, sizeof legend);

	lv = panel_open();
	while (a->running) {
		if (dirty) {
			int perf_i = read_key_index("perf_mode", PERF_KEYS, 3, 1);
			int fan_i  = read_key_index("fan_mode",  FAN_KEYS,  6, 0);

			leds_on = read_key_index("stick_leds",  ONOFF_KEYS, 2, 1) == 0;
			vib_on  = read_key_index("rumble_mode", ONOFF_KEYS, 2, 0) == 0;
			wifi_on = wifi_is_up(wifi_sub, sizeof wifi_sub);
			bt_on = bt_is_up();
			snprintf(bt_sub, sizeof bt_sub, "%s",
			         !plat_has_bluetooth() ? "Off" : (bt_on ? "On" : "Off"));

			rows[QO_PERF] = (menu_row){ "Performance", PERF_LABELS[perf_i],   true };
			rows[QO_FAN]  = (menu_row){ "Fan",         FAN_LABELS[fan_i],     true };
			rows[QO_WIFI] = (menu_row){ "Wi-Fi",       wifi_sub,              true };
			rows[QO_BT]   = (menu_row){ "Bluetooth",   bt_sub,                plat_has_bluetooth() };
			rows[QO_LEDS] = (menu_row){ "Stick LEDs",  leds_on ? "On" : "Off", true };
			rows[QO_VIB]  = (menu_row){ "Vibration",   vib_on ? "On" : "Off", true };
			dirty = false;
		}

		plat_input_poll(&a->in);
		if (a->in.quit_requested) { a->running = false; break; }
		if (a->in.pressed[IN_POWER]) {
			panel_close(a, lv, true);
			power_off(a);
			return;
		}
		if (a->in.pressed[IN_BACK] || a->in.pressed[IN_HOME] || a->in.pressed[IN_MENU]) {
			uisound_play(DS_SOUND_BACK);
			break;
		}

		int lr = in_repeat_axis(&a->in, IN_LEFT, IN_RIGHT);
		if (lr) {
			in_button b = lr < 0 ? IN_LEFT : IN_RIGHT;
			int row_base = (sel / 3) * 3;
			int col = (sel % 3 + lr + 3) % 3;

			moved_sound(a, b);
			sel = row_base + col;
		}
		int ud = in_repeat_axis(&a->in, IN_UP, IN_DOWN);
		if (ud) {
			in_button b = ud < 0 ? IN_UP : IN_DOWN;
			int to = sel >= 3 ? sel - 3 : sel + 3;

			moved_sound(a, b);
			sel = to;
		}

		if (a->in.pressed[IN_ACCEPT]) {
			if (sel == QO_PERF) {
				int nxt = (read_key_index("perf_mode", PERF_KEYS, 3, 1) + 1) % 3;

				uisound_play(DS_SOUND_ACCEPT);
				write_key("perf_mode", PERF_KEYS[nxt]);
				dirty = true;
			} else if (sel == QO_FAN) {
				int nxt = (read_key_index("fan_mode", FAN_KEYS, 6, 0) + 1) % 6;

				uisound_play(DS_SOUND_ACCEPT);
				write_key("fan_mode", FAN_KEYS[nxt]);
				fan_write_pwm(FAN_PWMS[nxt]);
				dirty = true;
			} else if (sel == QO_WIFI) {
				uisound_play(DS_SOUND_ACCEPT);
				if (wifi_on) wifi_down();
				else wifi_up();
				db_set_int(db_dev(), "wifi", wifi_on ? 0 : 1);
				db_write_boot_env();
				dirty = true;
			} else if (sel == QO_BT) {
				if (!plat_has_bluetooth()) {
					uisound_play(DS_SOUND_DENY);
				} else {
					uisound_play(DS_SOUND_ACCEPT);
					if (bt_on) bt_down();
					else bt_up();
					db_set_int(db_dev(), "bluetooth", bt_on ? 0 : 1);
					db_write_boot_env();
					dirty = true;
				}
			} else if (sel == QO_LEDS) {
				uisound_play(DS_SOUND_ACCEPT);
				leds_on = !leds_on;
				write_key("stick_leds", leds_on ? "on" : "off");
				stick_leds_apply(leds_on);
				dirty = true;
			} else if (sel == QO_VIB) {
				uisound_play(DS_SOUND_ACCEPT);
				vib_on = !vib_on;
				write_key("rumble_mode", vib_on ? "on" : "off");
				if (vib_on) vibrator_pulse();
				dirty = true;
			}
		}

		if (!panel_frame(a, lv, &k)) continue;
		tick_tint(a);
		tick_theme(a);
		draw_shelf(a);
		ui_scrim_k(a->r, 0, k);
		draw_quick_panel(a->r, rows, marks, QO_N, sel, legend);
		plat_draw_osd(a->r);
		plat_present();
		ui_frame_rest(8);
	}
	panel_close(a, lv, !a->running);
	plat_input_flush();
}
