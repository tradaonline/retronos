/* SPDX-License-Identifier: GPL-3.0-only */
#include "pkdev.h"
#include "device/tg5050_levels.h"

#include <stdio.h>
#include <stdlib.h>
#include <sound/asound.h>
#include <sys/ioctl.h>

#undef BACKLIGHT
#define BACKLIGHT "/sys/class/backlight/backlight0/brightness"
#define BATTERY "/sys/class/power_supply/axp2202-battery/"

const unsigned char *const pkdev_ladder = bright_ladder;
const char *const pkdev_backlight_file = BACKLIGHT;
const char *const pkdev_menu_fb = NULL;

void pkdev_volume(int mixer, int vol, bool jack)
{
	struct snd_ctl_elem_info info = { .id = { .iface = SNDRV_CTL_ELEM_IFACE_MIXER, .name = GAIN_CTL } };
	const char *userdata = getenv("USERDATA_PATH");
	(void)jack;
	if (userdata && tg5050_fn_mute(userdata)) vol = 0;
	if (mixer >= 0 && ioctl(mixer, SNDRV_CTL_IOCTL_ELEM_INFO, &info) == 0 &&
	    info.type == SNDRV_CTL_ELEM_TYPE_INTEGER)
		pkdev_ctl_write(mixer, GAIN_CTL, tg5050_dac_raw(vol, info.value.integer.min, info.value.integer.max));
	pkdev_ctl_write(mixer, USB_CTL, px2_usb_raw(vol));
}

void pkdev_brightness(int level)
{
	FILE *f = fopen(BACKLIGHT, "w");
	if (!f) return;
	fprintf(f, "%d\n", bright_ladder[level]);
	fclose(f);
}

bool pkdev_battery(int *pct, bool *charging)
{
	*pct = pkdev_read_int(BATTERY "capacity");
	*charging = pkdev_read_int("/sys/class/power_supply/axp2202-usb/online") == 1;
	return *pct >= 0;
}

int pkdev_battery_mv(void)
{
	int uv = pkdev_read_int(BATTERY "voltage_now");
	return uv > 0 ? uv / 1000 : 0;
}
