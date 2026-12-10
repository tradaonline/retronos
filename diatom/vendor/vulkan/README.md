# Vulkan headers, vendored

The Khronos Group's Vulkan API headers, for Diatom's Vulkan frames
(`src/hw_vk.c`): a core that draws with Vulkan (PPSSPP's) on a port whose
GPU driver has Vulkan (the TrimUI Smart Pro S's Mali-G57, `port/tg5050.c`).
Diatom links no Vulkan library. The port hands it the driver's own
`vkGetInstanceProcAddr`, and every call goes through the pointers that
function gives, so these headers are all the build reads.

- Upstream: https://github.com/KhronosGroup/Vulkan-Headers, as PPSSPP v1.20.4
  carries them (`ext/vulkan`, PPSSPP commit `510d982`, VK_HEADER_VERSION 321):
  `vulkan.h`, `vulkan_core.h`, `vk_platform.h`, `vk_icd.h` (the loader's
  surface structs, for the surface the Mali-G57's driver leaves to its loader)
  and `vk_video/*.h`, byte for byte
- **Apache-2.0 OR MIT** (`vulkan_core.h`, `vulkan.h`, `vk_platform.h`),
  Apache-2.0 (`vk_icd.h`, `vk_video/`), as each file's header says.

`src/libretro_vulkan.h` beside `src/libretro.h` is libretro's Vulkan API
header from libretro-common (MIT, its own notice), as PPSSPP v1.20.4 carries
it (`libretro/libretro-common/include/libretro_vulkan.h`).
