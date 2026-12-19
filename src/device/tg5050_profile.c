/* SPDX-License-Identifier: GPL-3.0-only */
/* TrimUI Smart Pro S (TG5050) device profile for Retronos Stage-2 UI bring-up.
 * Hardware facts proven from PLAST1.LOG on real TG5050 (2026-12-07):
 *   - Panel: 1280x720 landscape (sunxi-drm card0-DSI-1, fb0 U:1280x720p-0)
 *   - Thermal zones: cpul_thermal_zone, cpub_thermal_zone, gpu_thermal_zone
 *   - PMIC: axp2202-battery / axp2202-usb
 *   - Input: trimui_inputd (Smart Pro S controller, SMARTPRO_INPUT layout) */
#include "profile.h"
#include "tg5050_input.h"
#include "tg5050_gpio.h"
#include "../sidelights.h"

extern const dev_default dev_coreopts_tg5050[];

static const dev_button tg5050_buttons[] = {
	{ IN_UP,     "UP",     DEV_CAP_DPAD,     DEV_ICON_NONE, 0 },
	{ IN_DOWN,   "DOWN",   DEV_CAP_DPAD,     DEV_ICON_NONE, 0 },
	{ IN_LEFT,   "LEFT",   DEV_CAP_DPAD,     DEV_ICON_NONE, 0 },
	{ IN_RIGHT,  "RIGHT",  DEV_CAP_DPAD,     DEV_ICON_NONE, 0 },
	{ IN_ACCEPT, "A",      DEV_CAP_ROUND,    DEV_ICON_NONE, 0 },
	{ IN_BACK,   "B",      DEV_CAP_ROUND,    DEV_ICON_NONE, 0 },
	{ IN_X,      "X",      DEV_CAP_ROUND,    DEV_ICON_NONE, 0 },
	{ IN_Y,      "Y",      DEV_CAP_ROUND,    DEV_ICON_NONE, 0 },
	{ IN_L1,     "L1",     DEV_CAP_SHOULDER, DEV_ICON_NONE, 0 },
	{ IN_R1,     "R1",     DEV_CAP_SHOULDER, DEV_ICON_NONE, 0 },
	{ IN_L2,     "L2",     DEV_CAP_SHOULDER, DEV_ICON_NONE, 0 },
	{ IN_R2,     "R2",     DEV_CAP_SHOULDER, DEV_ICON_NONE, 0 },
	{ IN_SELECT, "SELECT", DEV_CAP_ROUND,    DEV_ICON_SQUARE, 0 },
	{ IN_START,  "START",  DEV_CAP_ROUND,    DEV_ICON_PLAY,   0 },
	{ IN_MENU,   "MENU",   DEV_CAP_ROUND,    DEV_ICON_NONE, 0 },
	{ IN_VOLUP,  "VOL+",   DEV_CAP_PILL,     DEV_ICON_NONE, 0 },
	{ IN_VOLDN,  "VOL-",   DEV_CAP_PILL,     DEV_ICON_NONE, 0 },
	{ IN_POWER,  "POWER",  DEV_CAP_ROUND,    DEV_ICON_NONE, 0 },
};

static const char *const tg5050_zones[] = {
	"cpul_thermal_zone", "cpub_thermal_zone", "gpu_thermal_zone", NULL
};

const device_profile device_profile_tg5050 = {
	.id = "tg5050",
	.name = "TrimUI Smart Pro S",
	.short_name = "Smart Pro S",
	.kernel = { "Allwinner", "Smart Pro S" },
	.userdata = "tg5050",
	.boot_label = "TG5050BOOT",
	.screen = {
		.panel_w = 720, .panel_h = 1280, .turn = 270,
		.active_w_mm = 109.8f, .active_h_mm = 61.8f,
		.aspect_w = 16, .aspect_h = 9,
		.still = false,
	},
	.chords = {
		.bright = DEV_BRIGHT_MENU_VOL,
		.menu_on_release = true,
		.lr2_taps = true,
		.battery_chord = true,
		.home_chord = false,
	},
	.input = TG5050_INPUT,
	.sdl_pad = TG5050_SDL_PAD,
	.buttons = tg5050_buttons,
	.n_buttons = (int)(sizeof tg5050_buttons / sizeof tg5050_buttons[0]),
	.model = &td_model_smartpro,
	.bluetooth = true,
	.gpu_shaders = true,
	.gpu_frames = true,
	.fn_switch = true,
	.coreopts = dev_coreopts_tg5050,
	.speaker_mono = false,
	.rumble = true,
	.stick_gains = false,
	.player2 = true,
	.link_wifi = true,
	.link_cable = false,
	.usb_shared_port = false,
	.screen_colors = false,
	.side_lights = LIGHTS_ALL,
	.wifi = DEV_WIFI_BUILTIN,
	.thermal_zones = tg5050_zones,
	.batt_empty_mv = 3400,
	.gpio = DEV_GPIO(TG5050_GPIO),
	.usb_5v = NULL,
};
