/* SPDX-License-Identifier: GPL-3.0-only */
/* TrimUI Smart Pro S (TG5050) core options tuned for Allwinner A523/T527
 * (8x Cortex-A55 up to 2.16 GHz) + Mali-G57 MC1 (888 MHz) on its 1280x720
 * IPS display. Players can still override any option per-system or per-game
 * in the in-game Core Settings menu. */
#include "profile.h"

const dev_default dev_coreopts_tg5050[] = {
	/* Dreamcast (flycast2021): native 640x480 VGA instead of RK3326's 320x240,
	 * fast per-strip alpha sorting, threaded rendering, and normal auto-skip. */
	{ "coreopt..reicast_internal_resolution", "640x480" },
	{ "coreopt.DC.reicast_alpha_sorting",     "per-strip (fast, least accurate)" },
	{ "coreopt.DC.reicast_auto_skip_frame",   "some" },
	{ "coreopt.DC.reicast_threaded_rendering","enabled" },
	/* Nintendo 64 (Mupen64Plus-Next & ParallelN64): crisp 640x480 (2x native)
	 * with HLE RSP, dynamic recompiler, and Rumble Pak enabled. */
	{ "coreopt..mupen64plus-43screensize", "640x480" },
	{ "coreopt.N64.mupen64plus-EnableFBEmulation", "False" },
	{ "coreopt.N64.mupen64plus-pak1", "rumble" },
	{ "coreopt.N64.parallel-n64-gfxplugin", "glide64" },
	{ "coreopt.N64.parallel-n64-gfxplugin-accuracy", "medium" },
	{ "coreopt.N64.parallel-n64-framerate", "fullspeed" },
	{ "coreopt.N64.parallel-n64-rspplugin", "hle" },
	{ "coreopt.N64.parallel-n64-cpucore", "dynamic_recompiler" },
	{ "coreopt.N64.parallel-n64-screensize", "640x480" },
	{ "coreopt.N64.parallel-n64-pak1", "rumble" },
	/* PlayStation 1 (PCSX ReARMed): 2x NEON enhanced resolution for crisp
	 * 3D geometry on the 1280x720 panel. */
	{ "coreopt.PS1.pcsx_rearmed_neon_enhancement_enable", "enabled" },
	{ "coreopt.PS1.pcsx_rearmed_neon_enhancement_no_main", "disabled" },
	{ "coreopt.PS1.pcsx_rearmed_analog_combo", "l3+r3" },
	/* 3DO (Opera): offload DSP to its own CPU core. */
	{ "coreopt..opera_dsp_threaded", "enabled" },
	/* PSP (PPSSPP): 2x internal resolution (960x544) with Vulkan, JIT,
	 * fast memory, hardware transform, software skinning, lazy texture
	 * caching, medium splines, and 4x anisotropic filtering on Mali-G57.
	 * Vulkan, as the stock firmware's PPSSPP offers it: God of War: Ghost of
	 * Sparta's same scene ran at 0.93x on it and 0.61x on OpenGL ES
	 * (Diatom's Vulkan frames, diatom/src/hw_vk.c, 2026-12-10). OpenGL ES
	 * stays a choice in the game's Core Settings. */
	{ "coreopt.PSP.ppsspp_backend",                       "vulkan" },
	{ "coreopt.PSP.ppsspp_cpu_core",                      "JIT" },
	{ "coreopt.PSP.ppsspp_fast_memory",                   "enabled" },
	{ "coreopt.PSP.ppsspp_internal_resolution",           "960x544" },
	{ "coreopt.PSP.ppsspp_auto_frameskip",                "disabled" },
	{ "coreopt.PSP.ppsspp_frameskip",                     "disabled" },
	{ "coreopt.PSP.ppsspp_frame_duplication",             "disabled" },
	{ "coreopt.PSP.ppsspp_gpu_hardware_transform",        "enabled" },
	{ "coreopt.PSP.ppsspp_software_skinning",             "enabled" },
	{ "coreopt.PSP.ppsspp_lazy_texture_caching",          "enabled" },
	{ "coreopt.PSP.ppsspp_spline_quality",                "Medium" },
	{ "coreopt.PSP.ppsspp_skip_gpu_readbacks",            "enabled" },
	{ "coreopt.PSP.ppsspp_texture_anisotropic_filtering", "4x" },
	{ "coreopt.PSP.ppsspp_texture_scaling_level",         "disabled" },
	/* PrBoom (DOOM): enable haptic rumble. */
	{ "coreopt.DOOM.prboom-rumble",  "enabled" },
	{ NULL, NULL },
};
