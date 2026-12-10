/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef ZYPEROS_INBUTTON_H
#define ZYPEROS_INBUTTON_H

/* The launcher's buttons, as every device reports them (src/platform.h's
 * in_state): the logical buttons of src/inmodel.h, which each device's
 * profile maps its own codes and axes onto (src/device/profile.h,
 * dev_input). A header of its own, with no SDL, so a file that the checks
 * link without SDL can name them: src/tour.c, whose key table and hand
 * mapping tools/tour-check.c holds. */
typedef enum {
	IN_LEFT, IN_RIGHT, IN_UP, IN_DOWN,
	IN_ACCEPT, IN_BACK, IN_X, IN_Y,
	IN_L1, IN_R1, IN_START, IN_SELECT, IN_MENU,
	IN_VOLUP, IN_VOLDN, IN_BRIGHTUP, IN_BRIGHTDN,
	IN_POWER,
	/* The lower shoulders: the menu music's track before and the next on
	 * the home and the games shelf (2026-11-06). Last, so the
	 * numbers of the others stand. On the Pixel 2 each is pressed when it
	 * is let go without the other, L2+R2 being the battery level there
	 * (src/device/pixel2.c). */
	IN_L2, IN_R2,
	/* The sticks' clicks, on a handheld with sticks (the R36S): buttons the
	 * launcher names and draws (L3, R3), which no screen acts on. Last, so
	 * the numbers of the others stand. */
	IN_L3, IN_R3,
	/* The right stick pushed, a direction each, on a handheld whose right
	 * stick the launcher reads (the R36S, the Smart Pro): as the left stick
	 * is the d-pad's four, these are its own, in the d-pad's order (src/
	 * inmodel.h). No screen moves with them; the tutorial answers them. Last,
	 * so the numbers of the others stand. */
	IN_RS_LEFT, IN_RS_RIGHT, IN_RS_UP, IN_RS_DOWN,
	/* Dedicated Home / Quick Controls button (e.g. TG5050 KEY_HOME) */
	IN_HOME,
	IN_COUNT,
	IN_NONE = -1,
} in_button;

#endif
