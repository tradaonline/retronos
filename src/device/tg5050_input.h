/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_TG5050_INPUT_H
#define ZYPEROS_TG5050_INPUT_H

/* TrimUI Smart Pro S (TG5050) controls via trimui_inputd (uinput).
 * Verified on real TG5050 hardware (2026-12-07):
 *   - D-pad arrives on ABS_HAT0X / ABS_HAT0Y (translated to BTN_DPAD_* in
 *     pixel2.c poll_fd).
 *   - Face buttons follow positional Xbox/SDL order:
 *     BTN_EAST = A (right), BTN_SOUTH = B (bottom),
 *     BTN_WEST = X (left/top-swap verified), BTN_NORTH = Y.
 *   - Left stick on ABS_X / ABS_Y, right stick on ABS_RX / ABS_RY. */
#include "devinput.h"
#include "evcode.h"

static const dev_code TG5050_KEYS[] = {
	{ EVC_BTN_DPAD_UP,   IN_UP },     { EVC_BTN_DPAD_DOWN,  IN_DOWN },
	{ EVC_BTN_DPAD_LEFT, IN_LEFT },   { EVC_BTN_DPAD_RIGHT, IN_RIGHT },
	{ EVC_BTN_EAST,      IN_ACCEPT }, { EVC_BTN_SOUTH,      IN_BACK },
	{ EVC_BTN_WEST,      IN_X },      { EVC_BTN_NORTH,      IN_Y },
	{ EVC_BTN_TL,        IN_L1 },     { EVC_BTN_TR,         IN_R1 },
	{ EVC_BTN_TL2,       IN_L2 },     { EVC_BTN_TR2,        IN_R2 },
	{ EVC_BTN_SELECT,    IN_SELECT }, { EVC_BTN_START,      IN_START },
	{ EVC_BTN_MODE,      IN_MENU },
	{ EVC_KEY_VOLUMEUP,  IN_VOLUP },  { EVC_KEY_VOLUMEDOWN, IN_VOLDN },
	{ EVC_KEY_POWER,     IN_POWER },  { EVC_KEY_HOMEPAGE,   IN_HOME },
};

#define TG5050_INPUT { DEV_KEYS(TG5050_KEYS), { \
	{ true, EVC_ABS_X,  EVC_ABS_Y,  IN_LEFT,    0 }, \
	{ true, EVC_ABS_RX, EVC_ABS_RY, IN_RS_LEFT, 0 } } }

/* Verified on live TG5050 hardware (sd/tg5050/portmaster.txt):
 *   - GUID 03000eab5e0400008e02000014010000, CRC-16 ab0e (LE 0eab)
 *   - a:b1 (A cap), b:b0 (B cap), x:b3, y:b2, L1:b4, R1:b5, L2:b6, R2:b7,
 *     START:b9, SELECT:b8, D-pad on ABS_HAT0X/Y (h0.1/h0.4/h0.8/h0.2). */
#define TG5050_SDL_PAD { "03000eab5e0400008e02000014010000", "TRIMUI Smart Pro S Controller", "ab0e", 11, 1, \
                         true, true, { 1, 0, 3, 2, 4, 5, 6, 7, 9, 8 } }

#endif
