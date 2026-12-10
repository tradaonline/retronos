/* TrimUI Smart Pro S (TG5050 / Allwinner A523 + Mali-G57 MC1) Diatom port:
 * Uses the shared KMSDRM + GBM + EGL + GLES2 port (port/pixel2.c) with
 * TG5050's proven input table, backlight0, and sun55iw3 audiocodec. */
#define RK_PORT          "tg5050"
#include "../../src/device/tg5050_input.h"
#define RK_KEYS          TG5050_KEYS
#define RK_STICKS        1
#define RK_DMC           0
#define RK_JACK          1
#define BACKLIGHT        "/sys/class/backlight/backlight0/brightness"
#define GAIN_CTL         "DAC Volume"
#define RK_AUTO_GAIN_SCALE 1
#define RK_TG5050_POWER    1
#define RK_FB_FORMAT     DRM_FORMAT_XRGB8888
/* The Mali-G57's driver has Vulkan 1.2 (an installable client driver: the
 * same libmali as its EGL and GLES), with dma-buf import and sync files,
 * which Diatom's Vulkan frames need (src/hw_vk.c). Checked on the device
 * 2026-12-10. */
#define RK_VULKAN_ICD    "libmali.so.1"

#include "pixel2.c"
