/* Cores that draw with Vulkan: libretro's Vulkan hardware rendering, on a
 * port whose driver has Vulkan (diatom_port_vk_get_instance_proc_addr).
 *
 * PPSSPP draws the PSP with OpenGL ES or with Vulkan, and on the TrimUI Smart
 * Pro S's Mali-G57 its stock firmware's standalone PPSSPP offers Vulkan, which
 * players there find the smoother for the heavy games. Diatom had OpenGL ES
 * alone (hw.c), and a core told Vulkan by its Backend option was refused the
 * context and drew in software on the CPU: Grand Theft Auto: Chinatown Wars
 * at 0.78x, Diatom at 225% of a core (2026-12-10).
 *
 * The Vulkan is the frontend's, as libretro has it: Diatom makes the instance
 * (headless: the panel is not Vulkan's, it stays the port's), the core makes
 * its device through the negotiation interface (create_device), adding the
 * extensions Diatom asks for, and hands each frame over as an image
 * (set_image). The panel is still drawn by the port with OpenGL ES, from the
 * same slots a GL core draws into (port/gles_gpu.h), so the screens, the bar,
 * the HUD and the shots are the same for both. Each slot's texture is an image
 * in a linear dma-buf the port allocates and imports with EGL
 * (diatom_port_gpu_buffer), which this file imports as a Vulkan image
 * (VK_EXT_external_memory_dma_buf); each frame is copied into its slot on the
 * core's queue, and the copy's end goes to the port as a sync file
 * (VK_KHR_external_semaphore_fd), which the presenting thread waits for on the
 * GPU as it waits for a GL core's fence. The frame before it must be done
 * before the next is handed over, as present_gpu's throttle holds a GL core.
 *
 * Nothing here exists until a game asks for Vulkan, and all of it goes when
 * that game ends: a Diatom that never runs one opens no Vulkan driver.
 *
 * Vulkan's calls go through the pointers the driver's vkGetInstanceProcAddr
 * gives (no loader, no Vulkan library linked); the headers are vendored
 * (vendor/vulkan). */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <vulkan/vk_icd.h>

#include "diatom.h"
#include "libretro_vulkan.h"

/* The DRM formats a slot's dma-buf is told to EGL as: the bytes in memory,
 * low address first (drm_fourcc.h, little-endian names) */
#define FOURCC(a, b, c, d) ((uint32_t)(a) | (uint32_t)(b) << 8 | (uint32_t)(c) << 16 | (uint32_t)(d) << 24)
#define DRM_ARGB8888 FOURCC('A', 'R', '2', '4')   /* B, G, R, A: VK_FORMAT_B8G8R8A8_UNORM */
#define DRM_ABGR8888 FOURCC('A', 'B', '2', '4')   /* R, G, B, A: VK_FORMAT_R8G8B8A8_UNORM */

/* The core's frames in flight: two images it draws into in turn
 * (get_sync_index), each free again once its last copy is done */
#define SYNC_FRAMES 2
#define SLOTS 3                 /* the port's mailbox slots (MAILBOX_FRAMES) */

#define VKFN(name) static PFN_##name name
VKFN(vkCreateInstance);
VKFN(vkDestroyInstance);
VKFN(vkEnumeratePhysicalDevices);
VKFN(vkGetPhysicalDeviceProperties);
VKFN(vkGetPhysicalDeviceFormatProperties);
VKFN(vkGetPhysicalDeviceExternalSemaphoreProperties);
VKFN(vkCreateHeadlessSurfaceEXT);
VKFN(vkDestroySurfaceKHR);
VKFN(vkGetDeviceProcAddr);
VKFN(vkDestroyDevice);
VKFN(vkDeviceWaitIdle);
VKFN(vkCreateImage);
VKFN(vkDestroyImage);
VKFN(vkGetImageMemoryRequirements);
VKFN(vkAllocateMemory);
VKFN(vkFreeMemory);
VKFN(vkBindImageMemory);
VKFN(vkGetMemoryFdPropertiesKHR);
VKFN(vkCreateCommandPool);
VKFN(vkDestroyCommandPool);
VKFN(vkAllocateCommandBuffers);
VKFN(vkBeginCommandBuffer);
VKFN(vkEndCommandBuffer);
VKFN(vkResetCommandBuffer);
VKFN(vkCmdPipelineBarrier);
VKFN(vkCmdCopyImage);
VKFN(vkCmdBlitImage);
VKFN(vkCreateFence);
VKFN(vkDestroyFence);
VKFN(vkWaitForFences);
VKFN(vkResetFences);
VKFN(vkCreateSemaphore);
VKFN(vkDestroySemaphore);
VKFN(vkGetSemaphoreFdKHR);
VKFN(vkQueueSubmit);
VKFN(vkQueueWaitIdle);

static PFN_vkGetInstanceProcAddr gipa;

static const struct retro_hw_render_context_negotiation_interface_vulkan *g_neg;

static struct {
	bool live;
	VkInstance instance;
	VkSurfaceKHR surface;
	VkIcdSurfaceHeadless own_surface;   /* the surface where the driver makes none */
	VkPhysicalDevice gpu;
	VkDevice device;
	VkQueue queue;
	uint32_t family;
	pthread_mutex_t queue_lock;

	/* The slots: images in dma-bufs, made at the first frame, in its format */
	VkFormat format;
	VkImage image[SLOTS];
	VkDeviceMemory memory[SLOTS];
	bool slots_made;
	int w, h;                   /* the slots' size: the port's frames' */

	/* Each frame's copy: its commands, its fence (the throttle and the
	 * core's image, free again) and its semaphore (the port's sync file) */
	VkCommandPool pool;
	VkCommandBuffer cmd[SYNC_FRAMES];
	VkFence fence[SYNC_FRAMES];
	bool fence_pending[SYNC_FRAMES];
	VkSemaphore done[SYNC_FRAMES];
	bool sync_files;            /* the semaphores export sync files */
	unsigned frame;             /* frames handed over; the sync index is frame % SYNC_FRAMES */

	/* What the core said for this frame */
	const struct retro_vulkan_image *image_in;
	uint32_t in_waits;
	VkSemaphore in_wait[8];
	VkPipelineStageFlags in_stage[8];
	uint32_t in_family;
	uint32_t in_cmds;
	VkCommandBuffer in_cmd[8];
	VkSemaphore signal;

	struct retro_hw_render_interface_vulkan iface;
} V;

static void vk_log(const char *what, VkResult r)
{
	fprintf(stderr, "diatom: Vulkan: %s (%d)\n", what, (int)r);
}

/* ---------- the interface the core calls ------------------------------------- */

static uint32_t if_get_sync_index(void *h) { (void)h; return V.frame % SYNC_FRAMES; }
static uint32_t if_get_sync_index_mask(void *h) { (void)h; return (1u << SYNC_FRAMES) - 1; }

/* The resources of this sync index are free: its last copy is done. The core
 * is about to draw into its image again. */
static void if_wait_sync_index(void *h)
{
	unsigned k = V.frame % SYNC_FRAMES;

	(void)h;
	if (V.fence_pending[k]) {
		vkWaitForFences(V.device, 1, &V.fence[k], VK_TRUE, UINT64_MAX);
	}
}

static void if_set_image(void *h, const struct retro_vulkan_image *image, uint32_t n,
                         const VkSemaphore *sems, uint32_t family)
{
	uint32_t i;

	(void)h;
	V.image_in = image;
	if (n > sizeof V.in_wait / sizeof V.in_wait[0]) n = sizeof V.in_wait / sizeof V.in_wait[0];
	for (i = 0; i < n; i++) {
		V.in_wait[i] = sems[i];
		V.in_stage[i] = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
	}
	V.in_waits = n;
	V.in_family = family;
}

static void if_set_command_buffers(void *h, uint32_t n, const VkCommandBuffer *cmd)
{
	(void)h;
	if (n > sizeof V.in_cmd / sizeof V.in_cmd[0]) n = sizeof V.in_cmd / sizeof V.in_cmd[0];
	memcpy(V.in_cmd, cmd, n * sizeof *cmd);
	V.in_cmds = n;
}

static void if_lock_queue(void *h) { (void)h; pthread_mutex_lock(&V.queue_lock); }
static void if_unlock_queue(void *h) { (void)h; pthread_mutex_unlock(&V.queue_lock); }
static void if_set_signal_semaphore(void *h, VkSemaphore s) { (void)h; V.signal = s; }

/* ---------- negotiation ------------------------------------------------------ */

bool diatom_hw_vk_negotiation(const void *data)
{
	const struct retro_hw_render_context_negotiation_interface_vulkan *n = data;

	g_neg = NULL;
	if (!n || n->interface_type != RETRO_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE_VULKAN)
		return false;
	g_neg = n;
	return true;
}

const void *diatom_hw_vk_interface(void)
{
	return V.live ? (const void *)&V.iface : NULL;
}

#define GIPA(inst, name) (name = (PFN_##name)gipa(inst, #name))
#define GDPA(name) (name = (PFN_##name)vkGetDeviceProcAddr(V.device, #name))

/* The device extensions Diatom's half needs, added by the core to its own */
static const char *const DEVICE_EXT[] = {
	"VK_KHR_external_memory",
	"VK_KHR_external_memory_fd",
	"VK_EXT_external_memory_dma_buf",
	"VK_KHR_external_semaphore",
	"VK_KHR_external_semaphore_fd",
	"VK_KHR_dedicated_allocation",
	"VK_KHR_get_memory_requirements2",
	"VK_KHR_image_format_list",
	"VK_EXT_image_drm_format_modifier",
};

bool diatom_hw_vk_start(int w, int h)
{
	static const char *const inst_ext[] = {
		"VK_KHR_surface", "VK_EXT_headless_surface",
		"VK_KHR_get_physical_device_properties2",
		"VK_KHR_external_memory_capabilities",
		"VK_KHR_external_semaphore_capabilities",
	};
	VkApplicationInfo app = { .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO };
	VkInstanceCreateInfo ici = { .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
	VkHeadlessSurfaceCreateInfoEXT hs = { .sType = VK_STRUCTURE_TYPE_HEADLESS_SURFACE_CREATE_INFO_EXT };
	VkPhysicalDeviceExternalSemaphoreInfo esi = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_EXTERNAL_SEMAPHORE_INFO };
	VkExternalSemaphoreProperties esp = { .sType = VK_STRUCTURE_TYPE_EXTERNAL_SEMAPHORE_PROPERTIES };
	struct retro_vulkan_context ctx;
	VkPhysicalDeviceProperties props;
	VkPhysicalDeviceFeatures features;
	uint32_t n = 1;
	VkResult r;

	if (!g_neg || !g_neg->create_device) {
		fprintf(stderr, "diatom: Vulkan: the core gave no negotiation interface to make its device\n");
		return false;
	}
	/* At every Vulkan game: the port readies the display for it each time */
	if (!(gipa = (PFN_vkGetInstanceProcAddr)diatom_port_vk_get_instance_proc_addr())) {
		fprintf(stderr, "diatom: Vulkan: none on this device\n");
		return false;
	}
	memset(&V, 0, sizeof V);
	pthread_mutex_init(&V.queue_lock, NULL);
	V.w = w;
	V.h = h;

	if (g_neg->get_application_info && g_neg->get_application_info())
		app = *g_neg->get_application_info();
	/* 1.1 at least: the external memory and semaphores are 1.1's own */
	if (app.apiVersion < VK_API_VERSION_1_1) app.apiVersion = VK_API_VERSION_1_1;
	ici.pApplicationInfo = &app;
	ici.enabledExtensionCount = sizeof inst_ext / sizeof inst_ext[0];
	ici.ppEnabledExtensionNames = inst_ext;
	GIPA(NULL, vkCreateInstance);
	if (!vkCreateInstance || (r = vkCreateInstance(&ici, NULL, &V.instance)) != VK_SUCCESS) {
		vk_log("no instance", vkCreateInstance ? r : VK_ERROR_INITIALIZATION_FAILED);
		return false;
	}
	GIPA(V.instance, vkDestroyInstance);
	GIPA(V.instance, vkEnumeratePhysicalDevices);
	GIPA(V.instance, vkGetPhysicalDeviceProperties);
	GIPA(V.instance, vkGetPhysicalDeviceFormatProperties);
	GIPA(V.instance, vkGetPhysicalDeviceExternalSemaphoreProperties);
	GIPA(V.instance, vkCreateHeadlessSurfaceEXT);
	GIPA(V.instance, vkDestroySurfaceKHR);
	GIPA(V.instance, vkGetDeviceProcAddr);
	if (!vkDestroyInstance || !vkEnumeratePhysicalDevices || !vkGetPhysicalDeviceProperties ||
	    !vkGetDeviceProcAddr) {
		fprintf(stderr, "diatom: Vulkan: the driver lacks the instance calls Diatom needs\n");
		goto fail;
	}
	if ((r = vkEnumeratePhysicalDevices(V.instance, &n, &V.gpu)) < 0 || !n) {
		vk_log("no GPU", r);
		goto fail;
	}
	/* The surface, as the Vulkan loader makes it: by the driver where its
	 * vk_icdGetInstanceProcAddr gives vkCreateHeadlessSurfaceEXT, else the
	 * loader's own VkIcdSurfaceHeadless, the handle the driver takes for a
	 * surface it did not make (vk_icd.h; the loader's wsi.c). The Mali-G57's
	 * libmali (interface version 5) has the extension but gives no call for
	 * it, which the loader takes as the driver leaving the surface to it. */
	if (vkCreateHeadlessSurfaceEXT) {
		if ((r = vkCreateHeadlessSurfaceEXT(V.instance, &hs, NULL, &V.surface)) != VK_SUCCESS) {
			vk_log("no surface", r);
			goto fail;
		}
	} else {
		V.own_surface.base.platform = VK_ICD_WSI_PLATFORM_HEADLESS;
		V.surface = (VkSurfaceKHR)(uintptr_t)&V.own_surface;
	}
	vkGetPhysicalDeviceProperties(V.gpu, &props);

	/* Features: none asked for, but a struct of them all off, as RetroArch
	 * gives it (vulkan_context_init_device), not NULL: PPSSPP reads it
	 * without a check (libretro_vulkan.cpp, vkCreateDevice_libretro) */
	memset(&ctx, 0, sizeof ctx);
	memset(&features, 0, sizeof features);
	if (!g_neg->create_device(&ctx, V.instance, V.gpu, V.surface, gipa,
	                          (const char **)DEVICE_EXT, sizeof DEVICE_EXT / sizeof DEVICE_EXT[0],
	                          NULL, 0, &features) || !ctx.device) {
		fprintf(stderr, "diatom: Vulkan: the core made no device\n");
		goto fail;
	}
	V.device = ctx.device;
	V.queue = ctx.queue;
	V.family = ctx.queue_family_index;
	if (ctx.gpu) V.gpu = ctx.gpu;

	GDPA(vkDestroyDevice);
	GDPA(vkDeviceWaitIdle);
	GDPA(vkCreateImage);
	GDPA(vkDestroyImage);
	GDPA(vkGetImageMemoryRequirements);
	GDPA(vkAllocateMemory);
	GDPA(vkFreeMemory);
	GDPA(vkBindImageMemory);
	GDPA(vkGetMemoryFdPropertiesKHR);
	GDPA(vkCreateCommandPool);
	GDPA(vkDestroyCommandPool);
	GDPA(vkAllocateCommandBuffers);
	GDPA(vkBeginCommandBuffer);
	GDPA(vkEndCommandBuffer);
	GDPA(vkResetCommandBuffer);
	GDPA(vkCmdPipelineBarrier);
	GDPA(vkCmdCopyImage);
	GDPA(vkCmdBlitImage);
	GDPA(vkCreateFence);
	GDPA(vkDestroyFence);
	GDPA(vkWaitForFences);
	GDPA(vkResetFences);
	GDPA(vkCreateSemaphore);
	GDPA(vkDestroySemaphore);
	GDPA(vkGetSemaphoreFdKHR);
	GDPA(vkQueueSubmit);
	GDPA(vkQueueWaitIdle);
	if (!vkGetMemoryFdPropertiesKHR || !vkCmdCopyImage || !vkQueueSubmit) {
		fprintf(stderr, "diatom: Vulkan: the device lacks the calls Diatom needs\n");
		goto fail;
	}

	{
		VkCommandPoolCreateInfo pci = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
		VkCommandBufferAllocateInfo cai = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
		VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
		VkExportSemaphoreCreateInfo xsi = { .sType = VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO };
		VkSemaphoreCreateInfo sci = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO };
		int k;

		pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
		pci.queueFamilyIndex = V.family;
		if ((r = vkCreateCommandPool(V.device, &pci, NULL, &V.pool)) != VK_SUCCESS) {
			vk_log("no command pool", r);
			goto fail;
		}
		cai.commandPool = V.pool;
		cai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
		cai.commandBufferCount = SYNC_FRAMES;
		if ((r = vkAllocateCommandBuffers(V.device, &cai, V.cmd)) != VK_SUCCESS) {
			vk_log("no command buffers", r);
			goto fail;
		}
		/* The copy's end as a sync file, where the driver exports one */
		esi.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT;
		if (vkGetPhysicalDeviceExternalSemaphoreProperties && vkGetSemaphoreFdKHR) {
			vkGetPhysicalDeviceExternalSemaphoreProperties(V.gpu, &esi, &esp);
			V.sync_files = esp.externalSemaphoreFeatures & VK_EXTERNAL_SEMAPHORE_FEATURE_EXPORTABLE_BIT;
		}
		xsi.handleTypes = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT;
		sci.pNext = &xsi;
		for (k = 0; k < SYNC_FRAMES; k++) {
			if ((r = vkCreateFence(V.device, &fci, NULL, &V.fence[k])) != VK_SUCCESS) {
				vk_log("no fence", r);
				goto fail;
			}
			if (V.sync_files && (r = vkCreateSemaphore(V.device, &sci, NULL, &V.done[k])) != VK_SUCCESS) {
				vk_log("no semaphore", r);
				goto fail;
			}
		}
	}

	V.iface.interface_type = RETRO_HW_RENDER_INTERFACE_VULKAN;
	V.iface.interface_version = RETRO_HW_RENDER_INTERFACE_VULKAN_VERSION;
	V.iface.handle = &V;
	V.iface.instance = V.instance;
	V.iface.gpu = V.gpu;
	V.iface.device = V.device;
	V.iface.queue = V.queue;
	V.iface.queue_index = V.family;
	V.iface.get_device_proc_addr = vkGetDeviceProcAddr;
	V.iface.get_instance_proc_addr = gipa;
	V.iface.set_image = if_set_image;
	V.iface.get_sync_index = if_get_sync_index;
	V.iface.get_sync_index_mask = if_get_sync_index_mask;
	V.iface.set_command_buffers = if_set_command_buffers;
	V.iface.wait_sync_index = if_wait_sync_index;
	V.iface.lock_queue = if_lock_queue;
	V.iface.unlock_queue = if_unlock_queue;
	V.iface.set_signal_semaphore = if_set_signal_semaphore;
	V.live = true;
	fprintf(stderr, "diatom: Vulkan on %s (%u.%u), frames %dx%d through dma-bufs, %s\n",
	        props.deviceName, VK_VERSION_MAJOR(props.apiVersion), VK_VERSION_MINOR(props.apiVersion),
	        w, h, V.sync_files ? "sync files to the panel" : "each copy waited for on the CPU");
	return true;
fail:
	diatom_hw_vk_end();
	return false;
}

/* The slots, at the first frame, in the core's format: copied, not blitted,
 * so no conversion either side, and the DRM format says the bytes to EGL */
static bool make_slots(VkFormat fmt)
{
	uint32_t fourcc;
	int s;

	if (fmt == VK_FORMAT_B8G8R8A8_UNORM) fourcc = DRM_ARGB8888;
	else if (fmt == VK_FORMAT_R8G8B8A8_UNORM) fourcc = DRM_ABGR8888;
	else {
		fprintf(stderr, "diatom: Vulkan: the core's frames are format %d, which no slot takes\n", (int)fmt);
		return false;
	}
	for (s = 0; s < SLOTS; s++) {
		VkSubresourceLayout plane = { 0 };
		VkImageDrmFormatModifierExplicitCreateInfoEXT me = { .sType = VK_STRUCTURE_TYPE_IMAGE_DRM_FORMAT_MODIFIER_EXPLICIT_CREATE_INFO_EXT };
		VkExternalMemoryImageCreateInfo xi = { .sType = VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO };
		VkImageCreateInfo ii = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
		VkMemoryFdPropertiesKHR fp = { .sType = VK_STRUCTURE_TYPE_MEMORY_FD_PROPERTIES_KHR };
		VkMemoryDedicatedAllocateInfo da = { .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO };
		VkImportMemoryFdInfoKHR im = { .sType = VK_STRUCTURE_TYPE_IMPORT_MEMORY_FD_INFO_KHR };
		VkMemoryAllocateInfo ai = { .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
		VkMemoryRequirements req;
		uint32_t offset, pitch, bits, t;
		VkResult r;
		int fd;

		/* The slot's storage is the port's, a linear dma-buf its texture
		 * already shows; Vulkan imports it (the Mali-G57's driver exports
		 * none, diatom_port_gpu_buffer) */
		if ((fd = diatom_port_gpu_buffer(s, fourcc, &offset, &pitch)) < 0) return false;
		/* Linear, as a DRM format modifier with the buffer's own offset and
		 * pitch: a dma-buf image's layout is a modifier's
		 * (VK_EXT_image_drm_format_modifier), and the Mali-G57's driver
		 * refuses one of VK_IMAGE_TILING_LINEAR
		 * (VK_ERROR_INVALID_DRM_FORMAT_MODIFIER_PLANE_LAYOUT_EXT) */
		plane.offset = offset;
		plane.rowPitch = pitch;
		me.drmFormatModifier = 0;           /* DRM_FORMAT_MOD_LINEAR */
		me.drmFormatModifierPlaneCount = 1;
		me.pPlaneLayouts = &plane;
		xi.pNext = &me;
		xi.handleTypes = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
		ii.pNext = &xi;
		ii.imageType = VK_IMAGE_TYPE_2D;
		ii.format = fmt;
		ii.extent.width = (uint32_t)V.w;
		ii.extent.height = (uint32_t)V.h;
		ii.extent.depth = 1;
		ii.mipLevels = 1;
		ii.arrayLayers = 1;
		ii.samples = VK_SAMPLE_COUNT_1_BIT;
		ii.tiling = VK_IMAGE_TILING_DRM_FORMAT_MODIFIER_EXT;
		ii.usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT;
		ii.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
		if ((r = vkCreateImage(V.device, &ii, NULL, &V.image[s])) != VK_SUCCESS) {
			vk_log("no slot image", r);
			close(fd);
			return false;
		}
		if ((r = vkGetMemoryFdPropertiesKHR(V.device, VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT,
		                                    fd, &fp)) != VK_SUCCESS) {
			vk_log("a slot's dma-buf is no memory here", r);
			close(fd);
			return false;
		}
		vkGetImageMemoryRequirements(V.device, V.image[s], &req);
		bits = req.memoryTypeBits & fp.memoryTypeBits;
		for (t = 0; t < 32 && !(bits & (1u << t)); t++) {}
		if (t == 32) {
			fprintf(stderr, "diatom: Vulkan: no memory type for a slot\n");
			close(fd);
			return false;
		}
		da.image = V.image[s];
		im.pNext = &da;
		im.handleType = VK_EXTERNAL_MEMORY_HANDLE_TYPE_DMA_BUF_BIT_EXT;
		im.fd = fd;
		ai.pNext = &im;
		ai.allocationSize = req.size;
		ai.memoryTypeIndex = t;
		/* The import takes the fd when it succeeds */
		if ((r = vkAllocateMemory(V.device, &ai, NULL, &V.memory[s])) != VK_SUCCESS) {
			vk_log("no slot memory", r);
			close(fd);
			return false;
		}
		if ((r = vkBindImageMemory(V.device, V.image[s], V.memory[s], 0)) != VK_SUCCESS) {
			vk_log("no slot memory", r);
			return false;
		}
	}
	V.format = fmt;
	V.slots_made = true;
	return true;
}

static void barrier(VkCommandBuffer c, VkImage img, VkImageLayout from, VkImageLayout to,
                    VkAccessFlags src, VkAccessFlags dst, uint32_t from_family, uint32_t to_family)
{
	VkImageMemoryBarrier b = { .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };

	b.srcAccessMask = src;
	b.dstAccessMask = dst;
	b.oldLayout = from;
	b.newLayout = to;
	b.srcQueueFamilyIndex = from_family;
	b.dstQueueFamilyIndex = to_family;
	b.image = img;
	b.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	b.subresourceRange.levelCount = 1;
	b.subresourceRange.layerCount = 1;
	vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
	                     0, 0, NULL, 0, NULL, 1, &b);
}

/* The frame the core handed over (set_image) to the panel: copied into this
 * frame's slot (the one gpu_target chose), then presented with the copy's end */
void diatom_hw_vk_present(int w, int h, diatom_rect dst, diatom_filter filter)
{
	const struct retro_vulkan_image *in = V.image_in;
	unsigned k = V.frame % SYNC_FRAMES, prev = (V.frame + SYNC_FRAMES - 1) % SYNC_FRAMES;
	VkCommandBufferBeginInfo bi = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
	VkSubmitInfo si = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO };
	VkCommandBuffer cmds[9];
	VkSemaphore signals[2];
	VkImageCopy region;
	VkImage src;
	uint32_t nsig = 0, i;
	int slot = diatom_port_gpu_slot(), fd = -1;
	VkResult r;

	if (!V.live || !in || slot < 0) return;
	if (!V.slots_made && !make_slots(in->create_info.format)) {
		/* Said once, and the game shows nothing: nothing to fall back to */
		V.image_in = NULL;
		V.live = false;
		return;
	}
	if (w > V.w) w = V.w;
	if (h > V.h) h = V.h;
	src = in->create_info.image;

	/* No further ahead of the GPU than one frame, as a GL core is held
	 * (present_gpu's throttle): the frame before this one must be done */
	if (V.fence_pending[prev]) {
		vkWaitForFences(V.device, 1, &V.fence[prev], VK_TRUE, UINT64_MAX);
	}
	if (V.fence_pending[k]) {
		vkWaitForFences(V.device, 1, &V.fence[k], VK_TRUE, UINT64_MAX);
		V.fence_pending[k] = false;
	}
	vkResetFences(V.device, 1, &V.fence[k]);

	vkResetCommandBuffer(V.cmd[k], 0);
	bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
	vkBeginCommandBuffer(V.cmd[k], &bi);
	/* The core's image, from where it left it to a copy's source, and from
	 * its queue family if it drew on another */
	barrier(V.cmd[k], src, in->image_layout, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
	        VK_ACCESS_MEMORY_WRITE_BIT, VK_ACCESS_TRANSFER_READ_BIT,
	        V.in_family == V.family ? VK_QUEUE_FAMILY_IGNORED : V.in_family,
	        V.in_family == V.family ? VK_QUEUE_FAMILY_IGNORED : V.family);
	/* The slot: whatever it held is the panel's past, so its contents go */
	barrier(V.cmd[k], V.image[slot], VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
	        0, VK_ACCESS_TRANSFER_WRITE_BIT, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED);
	memset(&region, 0, sizeof region);
	region.srcSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
	region.srcSubresource.layerCount = 1;
	region.dstSubresource = region.srcSubresource;
	region.extent.width = (uint32_t)w;
	region.extent.height = (uint32_t)h;
	region.extent.depth = 1;
	vkCmdCopyImage(V.cmd[k], src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
	               V.image[slot], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &region);
	/* The core's image back as it gave it; the slot to the panel's EGL */
	barrier(V.cmd[k], src, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, in->image_layout,
	        VK_ACCESS_TRANSFER_READ_BIT, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
	        VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED);
	barrier(V.cmd[k], V.image[slot], VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_GENERAL,
	        VK_ACCESS_TRANSFER_WRITE_BIT, VK_ACCESS_MEMORY_READ_BIT,
	        V.family, VK_QUEUE_FAMILY_EXTERNAL);
	vkEndCommandBuffer(V.cmd[k]);

	for (i = 0; i < V.in_cmds; i++) cmds[i] = V.in_cmd[i];
	cmds[i++] = V.cmd[k];
	si.waitSemaphoreCount = V.in_waits;
	si.pWaitSemaphores = V.in_wait;
	si.pWaitDstStageMask = V.in_stage;
	si.commandBufferCount = i;
	si.pCommandBuffers = cmds;
	if (V.sync_files) signals[nsig++] = V.done[k];
	if (V.signal != VK_NULL_HANDLE) signals[nsig++] = V.signal;
	si.signalSemaphoreCount = nsig;
	si.pSignalSemaphores = nsig ? signals : NULL;
	pthread_mutex_lock(&V.queue_lock);
	r = vkQueueSubmit(V.queue, 1, &si, V.fence[k]);
	pthread_mutex_unlock(&V.queue_lock);
	V.in_cmds = 0;
	V.in_waits = 0;
	V.signal = VK_NULL_HANDLE;
	if (r != VK_SUCCESS) {
		vk_log("the frame's copy was refused", r);
		return;
	}
	V.fence_pending[k] = true;
	if (V.sync_files) {
		VkSemaphoreGetFdInfoKHR gi = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_GET_FD_INFO_KHR };

		gi.semaphore = V.done[k];
		gi.handleType = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_SYNC_FD_BIT;
		if ((r = vkGetSemaphoreFdKHR(V.device, &gi, &fd)) != VK_SUCCESS) {
			vk_log("no sync file for the frame; its copy waited for here", r);
			fd = -1;
		}
	}
	if (fd < 0) {
		/* No sync file: the copy waited for here, and the port fences
		 * nothing more of its own than an empty GL stream */
		vkWaitForFences(V.device, 1, &V.fence[k], VK_TRUE, UINT64_MAX);
	}
	V.frame++;
	if (fd >= 0) diatom_port_present_gpu_fenced(w, h, dst, filter, fd);
	else diatom_port_present_gpu(w, h, dst, filter);
}

void diatom_hw_vk_end(void)
{
	int k, s;

	if (V.device) {
		vkDeviceWaitIdle(V.device);
		for (k = 0; k < SYNC_FRAMES; k++) {
			if (V.fence[k]) vkDestroyFence(V.device, V.fence[k], NULL);
			if (V.done[k]) vkDestroySemaphore(V.device, V.done[k], NULL);
		}
		if (V.pool) vkDestroyCommandPool(V.device, V.pool, NULL);
		for (s = 0; s < SLOTS; s++) {
			if (V.image[s]) vkDestroyImage(V.device, V.image[s], NULL);
			if (V.memory[s]) vkFreeMemory(V.device, V.memory[s], NULL);
		}
		/* The device is the core's making but the frontend's to end, as
		 * RetroArch does: the core's own part first, where it has one */
		if (g_neg && g_neg->destroy_device) g_neg->destroy_device();
		vkDestroyDevice(V.device, NULL);
	}
	if (V.surface && V.surface != (VkSurfaceKHR)(uintptr_t)&V.own_surface)
		vkDestroySurfaceKHR(V.instance, V.surface, NULL);
	if (V.instance) vkDestroyInstance(V.instance, NULL);
	if (V.instance) pthread_mutex_destroy(&V.queue_lock);
	memset(&V, 0, sizeof V);
	g_neg = NULL;
}
