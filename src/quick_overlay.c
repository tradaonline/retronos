/* SPDX-License-Identifier: GPL-3.0-only */
/* Quick Controls Overlay (HOME button): a native ZyperOS 3x2 card modal
 * drawn directly with ZyperOS's design-system primitives (ds/panel.h,
 * ui_round_rect, ui_glyph_draw, theme()) so every tile has generous padding
 * and zero border overlap:
 *   Row 1: Performance (Quiet/Balanced/Performance), Fan (Auto/0..4), Wi-Fi
 *   Row 2: Bluetooth, Audio (Mute/Volume %), Vibration (On/Off + haptic buzz) */
#include "panel.h"
#include "bt.h"
#include "bt_screen.h"
#include "db.h"
#include "ingame_screen.h"
#include "rumble.h"
#include "spawn.h"
#include "zyperdraw.h"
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

static const char *const PERF_KEYS[] = { "quiet", "balanced", "performance" };
static const char *const FAN_KEYS[]  = { "auto", "0", "1", "2", "3", "4" };
static const int         FAN_PWMS[]  = { -1,     0,   75,  135, 195, 255 };

static const char *perf_label(int i)
{
	if (i == 0) return T(S_QUICK_PERF_QUIET);
	if (i == 2) return T(S_QUICK_PERF_HIGH);
	return T(S_QUICK_PERF_BALANCED);
}

static void fan_label(int i, char *out, size_t n)
{
	if (i <= 0) snprintf(out, n, "%s", T(S_QUICK_FAN_AUTO));
	else if (i == 1) snprintf(out, n, "%s", T(S_QUICK_FAN_OFF));
	else if (i >= 5) snprintf(out, n, "%s", T(S_QUICK_FAN_MAX));
	else snprintf(out, n, T(S_QUICK_FAN_LEVEL), i - 1);
}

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
				eff.u.rumble.strong_magnitude = 0xFFFF;
				eff.u.rumble.weak_magnitude = 0xFFFF;
				eff.replay.length = 120;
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

static void write_sysfs(const char *path, const char *val)
{
	FILE *f = fopen(path, "w");

	if (f) {
		fputs(val, f);
		fclose(f);
	}
}

static void stick_leds_apply(bool on)
{
	/* Use TrimUI's kernel /sys/class/led_anim/ driver (effect 4 = static,
	 * 0 = disable). Writing individual sunxi_led1..16 sysfs nodes collides
	 * with led_anim and triggers sunxi_ledc_complete led xfer timeout. */
	if (on) {
		const ds_theme *thm = theme();
		char hex[16];

		snprintf(hex, sizeof hex, "%02X%02X%02X \n",
		         (unsigned)thm->accent.r, (unsigned)thm->accent.g, (unsigned)thm->accent.b);
		write_sysfs("/sys/class/led_anim/enable", "1\n");
		write_sysfs("/sys/class/led_anim/max_scale", "30\n");
		write_sysfs("/sys/class/led_anim/effect_enable", "1\n");
		write_sysfs("/sys/class/led_anim/effect_rgb_hex_lr", hex);
		write_sysfs("/sys/class/led_anim/effect_cycles_lr", "-1\n");
		write_sysfs("/sys/class/led_anim/effect_duration_lr", "1000\n");
		write_sysfs("/sys/class/led_anim/effect_lr", "4\n");
	} else {
		/* Stop any active kernel effect and clear all 23 latched WS2812
		 * pixels immediately via frame_hex; triggering effect_lr=4 then
		 * immediately writing effect_enable=0 cancelled the clear before its
		 * 100 ms timer ever fired, leaving the rings stuck lit. */
		write_sysfs("/sys/class/led_anim/effect_enable", "0\n");
		write_sysfs("/sys/class/led_anim/effect_lr", "0\n");
		write_sysfs("/sys/class/led_anim/effect_rgb_hex_lr", "000000 \n");
		write_sysfs("/sys/class/led_anim/max_scale", "60\n");
		write_sysfs("/sys/class/led_anim/frame_hex",
		            "000000 000000 000000 000000 000000 000000 000000 "
		            "000000 000000 000000 000000 000000 000000 000000 "
		            "000000 000000 000000 000000 000000 000000 000000 "
		            "000000 000000 \n");
		if (plat_side_light_parts())
			plat_side_lights_set(plat_side_lights());
	}
}

static bool fn_switch_mode(char *out, size_t n)
{
	/* Read hardware truth directly (GPIO 363 active-LOW + fn_mode) so the
	 * Quick Overlay tile is always 100% in sync with the FN switch OSD pill
	 * and tg5050-fand with zero daemon-poll lag. */
	if (out && n) out[0] = '\0';
	if (plat_has_fn_switch()) {
		char path[512], mode[32] = "";
		FILE *f = fopen("/sys/class/gpio/gpio363/value", "r");
		int ch = 0;

		if (f) {
			ch = fgetc(f);
			fclose(f);
		}
		if (ch != '0') return false;
		snprintf(path, sizeof path, "%s/fn_mode", P_USERDATA);
		f = fopen(path, "r");
		if (f) {
			if (!fgets(mode, sizeof mode, f)) mode[0] = '\0';
			fclose(f);
		}
		if (out && n) snprintf(out, n, "%s", mode);
		return true;
	}
	return false;
}

static bool fn_mode_is(const char *want)
{
	char mode[32];

	return fn_switch_mode(mode, sizeof mode) && strncmp(mode, want, strlen(want)) == 0;
}

static volatile int g_wifi_busy;   /* 0 idle, 1 turning on, -1 turning off */
static volatile int g_bt_busy;     /* 0 idle, 1 turning on, -1 turning off */

static void *wifi_toggle_thread(void *arg)
{
	if (arg) wifi_up();
	else wifi_down();
	g_wifi_busy = 0;
	return NULL;
}

static void *bt_toggle_thread(void *arg)
{
	if (arg) bt_up();
	else bt_down();
	g_bt_busy = 0;
	return NULL;
}

/* Over a program of its own this process is the panel's alone and ends with
 * it (src/portmenu.h), while a radio takes seconds to come up: its script
 * runs as a process that outlives this one, and a thread here only waits for
 * it to say what the tile shows. Not first in line when memory runs out, as
 * this process is (PORT_MENU_OOM) and what it starts would be: the script
 * starts wpa_supplicant and bluetoothd, which stay. */
typedef struct { volatile int *busy; long pid; } radio_wait;

static void *radio_wait_thread(void *arg)
{
	radio_wait *w = arg;
	char proc[32];

	snprintf(proc, sizeof proc, "/proc/%ld", w->pid);
	while (access(proc, F_OK) == 0) usleep(100000);
	*w->busy = 0;
	return NULL;
}

static void start_radio_detached(bool is_bt, bool turn_on)
{
	static radio_wait wait[2];
	volatile int *busy = is_bt ? &g_bt_busy : &g_wifi_busy;
	char *argv[] = { "/bin/sh", "-c", "echo 0 > /proc/self/oom_score_adj; exec \"$0\" \"$1\"",
	                 is_bt ? "/etc/init.d/bluetooth" : "/etc/init.d/wpa_supplicant",
	                 turn_on ? "start" : "stop", NULL };
	pthread_t tid;
	long pid;

	if (*busy) return;
	if ((pid = spawn_detached(argv, NULL, NULL)) < 0) {
		fprintf(stderr, "quick controls: cannot run %s %s\n", argv[3], argv[4]);
		return;
	}
	*busy = turn_on ? 1 : -1;
	wait[is_bt] = (radio_wait){ busy, pid };
	if (pthread_create(&tid, NULL, radio_wait_thread, &wait[is_bt]) == 0)
		pthread_detach(tid);
	else
		*busy = 0;
}

static void start_radio_toggle(bool is_bt, bool turn_on)
{
	pthread_t tid;

	if (g_port_menu) {
		start_radio_detached(is_bt, turn_on);
		return;
	}
	if (is_bt) {
		if (g_bt_busy) return;
		g_bt_busy = turn_on ? 1 : -1;
		if (pthread_create(&tid, NULL, bt_toggle_thread, turn_on ? (void *)1 : NULL) == 0)
			pthread_detach(tid);
		else
			g_bt_busy = 0;
	} else {
		if (g_wifi_busy) return;
		g_wifi_busy = turn_on ? 1 : -1;
		if (pthread_create(&tid, NULL, wifi_toggle_thread, turn_on ? (void *)1 : NULL) == 0)
			pthread_detach(tid);
		else
			g_wifi_busy = 0;
	}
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
		snprintf(sub, n, "%s", T(S_QUICK_ON));
		return true;
	}
	snprintf(sub, n, "%s", T(S_QUICK_OFF));
	return false;
}

/* Copy `src` into `dst` (size `cap`), truncating cleanly on a UTF-8 codepoint
 * boundary with ASCII "..." so rendered text stays within `max_w` pixels. */
static void fit_text_ellipsis(TTF_Font *f, const char *src, int max_w, char *dst, size_t cap)
{
	size_t len;

	if (!cap) return;
	snprintf(dst, cap, "%s", src ? src : "");
	if (!f || max_w <= 0 || ui_text_width(f, dst) <= max_w) return;
	len = strlen(dst);
	while (len > 0) {
		size_t prev = len - 1;

		while (prev > 0 && ((unsigned char)dst[prev] & 0xC0) == 0x80) prev--;
		len = prev;
		if (len + 4 <= cap) {
			memcpy(dst + len, "...", 4);
			if (ui_text_width(f, dst) <= max_w) return;
		}
	}
	dst[0] = '\0';
}

static void draw_quick_panel(SDL_Renderer *r, const menu_row *rows, const int *marks,
                             int n, int sel, const char *legend)
{
	const ds_theme *thm = theme();
	TTF_Font *fh = ui_font(UI_F_LABEL), *fm = ui_font(UI_F_MENU), *fs = ui_font(UI_F_META);
	const int lh = ui_font_line(UI_F_LABEL), lm = ui_font_line(UI_F_MENU), ls = ui_font_line(UI_F_META);
	const int cols = 3, rows_n = 2;
	const int pad_x = 32, pad_top = 28, pad_bot = 28;
	const int head_rule_gap = 16, grid_gap_y = 24, card_gap = 20, th = 200;
	SDL_Rect panel;
	int inner, tw, y, gx, gy;

	panel.w = ZYPEROS_SCREEN_W - 120;
	inner = panel.w - 2 * pad_x;
	tw = (inner - (cols - 1) * card_gap) / cols;
	panel.h = pad_top + lh + head_rule_gap + DS_RULE + grid_gap_y
	        + rows_n * th + (rows_n - 1) * card_gap
	        + grid_gap_y + KEYHINTS_ROW + pad_bot;
	panel.x = (ZYPEROS_SCREEN_W - panel.w) / 2;
	panel.y = (ZYPEROS_SCREEN_H - panel.h) / 2;

	ds_panel_slab(r, &panel, CFG_NO_COLOR, true);
	SDL_SetRenderDrawBlendMode(r, SDL_BLENDMODE_BLEND);

	y = panel.y + pad_top;
	ui_text(r, fh, T(S_QUICK_TITLE), panel.x + panel.w / 2, ui_line_y(UI_F_LABEL, y), 0, UI_TEXT_SOFT);
	y += lh + head_rule_gap;
	ds_panel_rule(r, panel.x + pad_x, y, inner, ui_col(thm->edge, 255));
	gy = y + DS_RULE + grid_gap_y;
	gx = panel.x + pad_x;

	for (int i = 0; i < n; i++) {
		int col = i % cols, row = i / cols;
		SDL_Rect card = { gx + col * (tw + card_gap), gy + row * (th + card_gap), tw, th };
		bool on = (i == sel);
		SDL_Color icon_col = on ? ui_col(thm->on_accent, 255) : UI_TEXT_SOFT;
		SDL_Color ink = on ? ui_col(thm->on_accent, 255) : UI_TEXT;
		SDL_Color sub_col = on ? ui_col(thm->on_accent, 220) : UI_TEXT_DIM;
		const char *lab = rows[i].label ? rows[i].label : "";
		const char *val = rows[i].value ? rows[i].value : "";
		const int max_w = tw - 28;
		bool small_lab = ui_text_width(fm, lab) > max_w;
		TTF_Font *fn = small_lab ? fs : fm;
		ui_font_role fn_role = small_lab ? UI_F_META : UI_F_MENU;
		int lab_h = small_lab ? ls : lm;
		const int glyph_sz = 48, gap_icon = 14, gap_text = 6;
		int stack_h = glyph_sz + gap_icon + lab_h + gap_text + ls;
		int top0 = (card.h - stack_h) / 2;
		int ly = card.y + top0 + glyph_sz + gap_icon;
		int vy = ly + lab_h + gap_text;
		char lab_fit[96], val_fit[96];

		fit_text_ellipsis(fn, lab, max_w, lab_fit, sizeof lab_fit);
		fit_text_ellipsis(fs, val, max_w, val_fit, sizeof val_fit);

		ui_round_rect(r, &card, DS_RADIUS_CARD,
		              ui_col(on ? thm->accent : thm->raised, 255));
		ui_glyph_draw(r, (ui_glyph)marks[i], card.x + card.w / 2,
		              card.y + top0 + glyph_sz / 2, glyph_sz, icon_col);
		ui_text(r, fn, lab_fit, card.x + card.w / 2, ui_line_y(fn_role, ly), 0, ink);
		ui_text(r, fs, val_fit, card.x + card.w / 2, ui_line_y(UI_F_META, vy), 0, sub_col);
	}

	ds_panel_legend(r, legend, panel.x + pad_x, panel.x + panel.w - pad_x,
	                gy + rows_n * th + (rows_n - 1) * card_gap + grid_gap_y + KEYHINTS_ROW / 2);
}

/* The panel, on the shelf, or `over` a game with the `frame` it stopped on.
 * True when POWER, Auto Off or the battery closed it. */
static bool quick_run(app *a, bool over, SDL_Texture *frame)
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
	char wifi_sub[64], bt_sub[48], fan_sub[48], legend[192];
	menu_row rows[QO_N];
	int sel = 0, lv, open_settings = 0; /* 1 = wifi, 2 = bt */
	bool wifi_on = false, bt_on = false, leds_on = false, vib_on = true, dirty = true;
	bool hold_active = false, power = false;
	Uint32 hold_start = 0, last_poll = 0;
	rumble_level last_vib = RUMBLE_FULL;
	int prev_sel = -1;
	float k;

	if (plat_has_rumble() && rumble_menu() != RUMBLE_OFF)
		last_vib = rumble_menu();
	/* None of what queued up before it (menu_run's rule): over a game that is
	 * the very press of HOME that opened it, which this process hears on the
	 * keys' node as Diatom does, and which would close it again at once */
	plat_input_flush();
	memset(&a->in, 0, sizeof a->in);
	lv = panel_open();
	while (a->running && !want_quit) {
		Uint32 now = plat_now_ms();

		if (dirty || now - last_poll >= 400) {
			int perf_i = read_key_index("perf_mode", PERF_KEYS, 3, 1);
			int fan_i  = read_key_index("fan_mode",  FAN_KEYS,  6, 0);
			bool fn_perf = fn_mode_is("performance");
			bool fn_wifi = fn_mode_is("wifi");

			fan_label(fan_i, fan_sub, sizeof fan_sub);
			leds_on = read_key_index("stick_leds",  ONOFF_KEYS, 2, 1) == 0;
			vib_on  = plat_has_rumble()
			        ? (rumble_menu() != RUMBLE_OFF)
			        : (read_key_index("rumble_mode", ONOFF_KEYS, 2, 0) == 0);
			if (fn_wifi) {
				snprintf(wifi_sub, sizeof wifi_sub, "%s (FN)", T(S_QUICK_OFF));
				wifi_on = false;
			} else if (g_wifi_busy > 0) {
				snprintf(wifi_sub, sizeof wifi_sub, "%s", T(S_QUICK_TURNING_ON));
				wifi_on = true;
			} else if (g_wifi_busy < 0) {
				snprintf(wifi_sub, sizeof wifi_sub, "%s", T(S_QUICK_TURNING_OFF));
				wifi_on = false;
			} else {
				wifi_on = wifi_is_up(wifi_sub, sizeof wifi_sub);
			}
			if (g_bt_busy > 0) {
				snprintf(bt_sub, sizeof bt_sub, "%s", T(S_QUICK_TURNING_ON));
				bt_on = true;
			} else if (g_bt_busy < 0) {
				snprintf(bt_sub, sizeof bt_sub, "%s", T(S_QUICK_TURNING_OFF));
				bt_on = false;
			} else {
				bt_on = bt_is_up();
				snprintf(bt_sub, sizeof bt_sub, "%s",
				         !plat_has_bluetooth() ? T(S_QUICK_OFF) : (bt_on ? T(S_QUICK_ON) : T(S_QUICK_OFF)));
			}

			rows[QO_PERF] = (menu_row){ T(S_QUICK_PERF), fn_perf ? T(S_QUICK_PERF_FN) : perf_label(perf_i), true };
			rows[QO_FAN]  = (menu_row){ T(S_QUICK_FAN),  fan_sub,                                            true };
			rows[QO_WIFI] = (menu_row){ T(S_QUICK_WIFI), wifi_sub,                                           true };
			rows[QO_BT]   = (menu_row){ T(S_QUICK_BT),   bt_sub,                                             plat_has_bluetooth() };
			rows[QO_LEDS] = (menu_row){ T(S_QUICK_LEDS), leds_on ? T(S_QUICK_ON) : T(S_QUICK_OFF),           true };
			rows[QO_VIB]  = (menu_row){ T(S_QUICK_VIB),  vib_on  ? T(S_QUICK_ON) : T(S_QUICK_OFF),           true };
			dirty = false;
			last_poll = now;
		}

		if (sel != prev_sel) {
			if (!over && (sel == QO_WIFI || sel == QO_BT)) {
				keyhints_pack((const key_hint[]){
				                  { "A",                 T(S_QUICK_HINT_TOGGLE)   },
				                  { T(S_QUICK_HINT_HOLD_A), T(S_QUICK_HINT_SETTINGS) },
				                  { "B",                 T(S_QUICK_HINT_CLOSE)    },
				              }, 3, legend, sizeof legend);
			} else {
				keyhints_pack((const key_hint[]){
				                  { "A", T(S_QUICK_HINT_TOGGLE) },
				                  { "B", T(S_QUICK_HINT_CLOSE)  },
				              }, 2, legend, sizeof legend);
			}
			prev_sel = sel;
		}

		plat_input_poll(&a->in);
		if (a->in.quit_requested) { a->running = false; break; }
		if (a->in.pressed[IN_POWER] || idle_due(a)) { power = true; break; }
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
			hold_active = false;
		}
		int ud = in_repeat_axis(&a->in, IN_UP, IN_DOWN);
		if (ud) {
			in_button b = ud < 0 ? IN_UP : IN_DOWN;
			int to = sel >= 3 ? sel - 3 : sel + 3;

			moved_sound(a, b);
			sel = to;
			hold_active = false;
		}

		/* Wi-Fi & Bluetooth: short press A toggles non-blockingly; hold A
		 * (~650 ms) jumps straight into the full Settings screen to scan/pair,
		 * which is the shelf's: over a game there is only the toggle. */
		if (sel == QO_WIFI || sel == QO_BT) {
			if (a->in.pressed[IN_ACCEPT]) {
				hold_active = true;
				hold_start = now;
			}
			if (!over && hold_active && a->in.down[IN_ACCEPT] && now - hold_start >= 650) {
				hold_active = false;
				uisound_play(DS_SOUND_ACCEPT);
				open_settings = (sel == QO_WIFI) ? 1 : 2;
				break;
			}
			if (hold_active && !a->in.down[IN_ACCEPT]) {
				hold_active = false;
				if (sel == QO_WIFI) {
					if (fn_mode_is("wifi")) {
						uisound_play(DS_SOUND_DENY);
						plat_osd_notice(T(S_QUICK_FN_LOCKED), 2000);
					} else if (!g_wifi_busy) {
						bool next_on = !wifi_on;

						uisound_play(DS_SOUND_ACCEPT);
						db_set_int(db_dev(), "wifi", next_on ? 1 : 0);
						db_write_boot_env();
						start_radio_toggle(false, next_on);
						dirty = true;
					}
				} else if (!plat_has_bluetooth()) {
					uisound_play(DS_SOUND_DENY);
				} else if (!g_bt_busy) {
					bool next_on = !bt_on;

					uisound_play(DS_SOUND_ACCEPT);
					db_set_int(db_dev(), "bluetooth", next_on ? 1 : 0);
					db_write_boot_env();
					start_radio_toggle(true, next_on);
					dirty = true;
				}
			}
		} else if (a->in.pressed[IN_ACCEPT]) {
			if (sel == QO_PERF) {
				if (fn_mode_is("performance")) {
					/* Physical FN switch is forcing Performance ON; refuse silent
					 * background edits and remind user why it is locked. */
					uisound_play(DS_SOUND_DENY);
					plat_osd_notice(T(S_QUICK_FN_LOCKED), 2000);
				} else {
					int nxt = (read_key_index("perf_mode", PERF_KEYS, 3, 1) + 1) % 3;

					uisound_play(DS_SOUND_ACCEPT);
					write_key("perf_mode", PERF_KEYS[nxt]);
					dirty = true;
				}
			} else if (sel == QO_FAN) {
				int nxt = (read_key_index("fan_mode", FAN_KEYS, 6, 0) + 1) % 6;

				uisound_play(DS_SOUND_ACCEPT);
				write_key("fan_mode", FAN_KEYS[nxt]);
				fan_write_pwm(FAN_PWMS[nxt]);
				dirty = true;
			} else if (sel == QO_LEDS) {
				uisound_play(DS_SOUND_ACCEPT);
				leds_on = !leds_on;
				write_key("stick_leds", leds_on ? "on" : "off");
				stick_leds_apply(leds_on);
				dirty = true;
			} else if (sel == QO_VIB) {
				uisound_play(DS_SOUND_ACCEPT);
				if (plat_has_rumble()) {
					rumble_level cur = rumble_menu();
					if (cur != RUMBLE_OFF) {
						last_vib = cur;
						vib_on = false;
						rumble_menu_set(RUMBLE_OFF);
						write_key("rumble_mode", "off");
					} else {
						vib_on = true;
						rumble_menu_set(last_vib != RUMBLE_OFF ? last_vib : RUMBLE_FULL);
						write_key("rumble_mode", "on");
						plat_rumble_buzz((float)rumble_level_pct(rumble_menu()) / 100.0f, RUMBLE_BUZZ_MS);
					}
				} else {
					vib_on = !vib_on;
					write_key("rumble_mode", vib_on ? "on" : "off");
					if (vib_on) vibrator_pulse();
				}
				dirty = true;
			}
		}

		if (!panel_frame(a, lv, &k)) continue;
		tick_tint(a);
		tick_theme(a);
		if (over) {
			paused_backdrop(a, frame, k);
		} else {
			draw_shelf(a);
			ui_scrim_k(a->r, 0, k);
		}
		draw_quick_panel(a->r, rows, marks, QO_N, sel, legend);
		plat_draw_osd(a->r);
		plat_present();
		ui_frame_rest(8);
	}
	/* Over a game nothing of this process's is drawn after it: no leaving */
	panel_close(a, lv, over || power || !a->running);
	plat_input_flush();
	if (a->running && !power) {
		if (open_settings == 1) wifi_screen(a);
		else if (open_settings == 2) bt_screen(a);
	}
	return power;
}

bool quick_overlay_over(app *a, SDL_Texture *frame)
{
	return quick_run(a, true, frame);
}

void quick_overlay(app *a)
{
	if (quick_run(a, false, NULL)) power_off(a);
}
