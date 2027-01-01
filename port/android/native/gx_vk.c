/* port/android/native/gx_vk.c -- the game's 3D picture on Vulkan.
 *
 * The rules are ntr/gx.cpp gx_render's, the arrangement is host_ps3/rsx_gx.c's: an opaque pass, then the
 * translucent and shadow polygons in the order the game sent them. ALPHA of the target says where the 3D drew
 * anything. THE STENCIL: bit 7 the shadow mask; bits 0-6 0x40 | polygon ID where a translucent polygon drew last
 * (it may not draw there again), the bare ID of the opaque polygon otherwise. Depth is reversed (gx.vert).
 *
 * A scene is loaded by the game's thread and may be drawn by another. It holds on to its textures, so a texture
 * the game gives up lives until the last scene that shows it is loaded with something else. */
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "bleed.h"
#include "gx_vk.h"
#include "host.h"

static const uint32_t gx_vert[] =
#include "gx.vert.inc"
;
static const uint32_t gx_frag[] =
#include "gx.frag.inc"
;
static const uint32_t gx_frag_z[] =
#include "gx_z.frag.inc"
;
static const uint32_t full_vert[] =
#include "full.vert.inc"
;
#define VK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) host_fatal("Vulkan: %s: %d", #x, (int)r_); } while (0)
#define WDEPTH (1.0f / 256.0f)
#define TEX_MAX 2048               /* a power of two */

/* GxTriangle and GxVertex (host/gpu_host.cpp checks these) */
enum { VERTEX = 56, TRI = 204, T_TEX = 168, T_TW = 172, T_TH = 176, T_SCALE = 180, T_ID = 184, T_CULL = 188, T_ALPHA,
       T_WRAP, T_TL, T_MODE, T_POLYID, T_EQ, T_FOG, T_DTL };

typedef struct { float clip[4], uv[2]; uint8_t col[4]; } Vert;
typedef struct { float toon[32][4], fogp[4], fogc[4], fogt[36]; } Tables;
typedef struct {                   /* PortGpuFrame, word for word */
    uint32_t tris, count, fb, cover;
    int32_t stride, w, h, clip[4], wdepth;
    uint32_t clear;
    int32_t filter;
    uint32_t gen;
    int32_t toon;
    uint32_t toon_rgb, toon_blend;
    int32_t fog;
    float fog_wscale;
    int32_t fog_shift;
    uint32_t fog_offset;
    float fog_rgb[3];
    uint32_t fog_tab, retired;
    int32_t nretired, keep;
    uint32_t others, nothers;      /* draw_game.c's: a second list, a layer over the picture */
} Frame;
_Static_assert(sizeof(Frame) == 31 * 4, "update Frame from port_host.h");

typedef struct {
    uint32_t id, w, h;
    int refs;                      /* the table's own and one for each scene */
    struct Up *up;                 /* what it was sent to the chip with */
    GxImage img;
    VkDescriptorPool pool;
    VkDescriptorSet set[3][16];    /* by TextureFilter and wrap bits, each when it is first used */
} Tex;
enum { K_OPAQUE, K_TL, K_TLOP, K_MASK, K_SHADOW, K_CLEAR, K_LAYERZ, K_LAYER };   /* K_TL: no pixel can be opaque; K_TLOP: some can; K_LAYER: other players, K_LAYERZ: only their depth */
typedef struct { uint8_t kind, prog, fog, eq, dw, pid, wrap, cull; uint32_t first, count; Tex *t; VkDescriptorSet set; } Draw;

struct GxScene {
    GxBuffer vtx, tables;
    Draw *draw;
    uint32_t ndraw, cdraw;
    Tex **tex;
    uint32_t ntex, ctex;
    int w, h, stride, clip[4], filter;
    uint32_t clear;                /* what lies behind the 3D: translucent polygons blend with it */
    VkDescriptorPool pool;
    VkDescriptorSet set;
};

GxDevice g_vk;
#ifdef __APPLE__
#define PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP PTHREAD_RECURSIVE_MUTEX_INITIALIZER
#endif
static pthread_mutex_t g_queue_lock = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP, g_pipe_lock = PTHREAD_MUTEX_INITIALIZER;
static VkCommandPool g_pool;       /* the game thread's */
static VkCommandBuffer g_cb;
static VkFence g_fence;
static VkDescriptorSetLayout g_set_scene, g_set_tex;
static VkPipelineLayout g_layout;
static VkSampler g_sampler[3][9];
static VkShaderModule g_vert, g_frag, g_frag_z, g_full;
static VkFormat g_depth;
static VkRenderPass g_pass[2];      /* by soft edges */
static VkPipelineCache g_cache;
static Tex *g_tex[TEX_MAX], *g_white;
static uint32_t g_ntex, g_gen;
static float g_aniso;

static inline float f32at(uint32_t a) { float v; memcpy(&v, mem_at(a, 4), 4); return v; }

/* --------------------------------------------------------------------- small things */
static uint32_t mem_type_cached(uint32_t bits, VkMemoryPropertyFlags want, int *cached)
{
    if (cached) *cached = 0;
    VkPhysicalDeviceMemoryProperties m;
    vkGetPhysicalDeviceMemoryProperties(g_vk.phys, &m);
    for (uint32_t i = 0; i < m.memoryTypeCount; ++i)
        if (bits >> i & 1 && (m.memoryTypes[i].propertyFlags & want) == want) {
            if (cached) *cached = (m.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) != 0;
            return i;
        }
    if (want & VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT) return mem_type_cached(bits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, cached);
    /* Mali has memory that is cached or coherent, never both. To read from it has to be the cached one: without a cache the title ran at 8 pictures a second (Oppo Find X9 Pro) */
    if (want & VK_MEMORY_PROPERTY_HOST_CACHED_BIT) return mem_type_cached(bits, want & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT ? want & ~VK_MEMORY_PROPERTY_HOST_COHERENT_BIT : (want & ~VK_MEMORY_PROPERTY_HOST_CACHED_BIT) | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, cached);
    return 0;
}
static uint32_t mem_type(uint32_t bits, VkMemoryPropertyFlags want) { return mem_type_cached(bits, want, NULL); }

/* everything large that is there, for gx_vk_close: many places keep their own */
static struct Live { VkDeviceMemory mem; VkBuffer buf; VkImage img; VkImageView view; } *g_live; static size_t g_lives, g_live_room;
static pthread_mutex_t g_live_lock = PTHREAD_MUTEX_INITIALIZER;
static void live(struct Live l)
{
    pthread_mutex_lock(&g_live_lock);
    if (g_lives == g_live_room && !(g_live = realloc(g_live, (g_live_room = g_live_room * 2 + 64) * sizeof *g_live))) host_fatal("no memory");
    g_live[g_lives++] = l;
    pthread_mutex_unlock(&g_live_lock);
}
static void dead(VkDeviceMemory mem)
{
    pthread_mutex_lock(&g_live_lock);
    for (size_t k = 0; k < g_lives; ++k) if (g_live[k].mem == mem) { g_live[k] = g_live[--g_lives]; break; }
    pthread_mutex_unlock(&g_live_lock);
}

static int buffer_make(GxBuffer *b, VkDeviceSize size, VkBufferUsageFlags u, int *cached)
{
    VkBufferCreateInfo ci = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size, .usage = u};
    VkMemoryRequirements r;
    memset(b, 0, sizeof *b);
    VK(vkCreateBuffer(g_vk.dev, &ci, NULL, &b->buf));
    vkGetBufferMemoryRequirements(g_vk.dev, b->buf, &r);
    VkMemoryPropertyFlags p = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    if (u & VK_BUFFER_USAGE_TRANSFER_DST_BIT) p |= VK_MEMORY_PROPERTY_HOST_CACHED_BIT;   /* read back */
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = r.size, .memoryTypeIndex = mem_type_cached(r.memoryTypeBits, p, cached)};
    VK(vkAllocateMemory(g_vk.dev, &ai, NULL, &b->mem));
    VK(vkBindBufferMemory(g_vk.dev, b->buf, b->mem, 0));
    VK(vkMapMemory(g_vk.dev, b->mem, 0, VK_WHOLE_SIZE, 0, &b->at));
    b->size = size; live((struct Live){.mem = b->mem, .buf = b->buf});
    return 1;
}
int gx_buffer(GxBuffer *b, VkDeviceSize size, VkBufferUsageFlags u) { return buffer_make(b, size, u, NULL); }

void gx_to_host(VkCommandBuffer cb)
{
    const VkMemoryBarrier m = {VK_STRUCTURE_TYPE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT, .dstAccessMask = VK_ACCESS_HOST_READ_BIT};
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &m, 0, NULL, 0, NULL);
}
const void *gx_buffer_read(const GxBuffer *b)
{
    const VkMappedMemoryRange r = {VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, .memory = b->mem, .size = VK_WHOLE_SIZE};
    VK(vkInvalidateMappedMemoryRanges(g_vk.dev, 1, &r));    /* nothing to do for coherent memory */
    return b->at;
}

void gx_buffer_free(GxBuffer *b)
{
    if (!b->buf) return;
    dead(b->mem); vkDestroyBuffer(g_vk.dev, b->buf, NULL);
    vkFreeMemory(g_vk.dev, b->mem, NULL);
    memset(b, 0, sizeof *b);
}

static int try_image(GxImage *i, uint32_t w, uint32_t h, uint32_t mips, VkFormat f, VkSampleCountFlagBits s, VkImageUsageFlags u, VkImageAspectFlags a)
{
    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = f, .extent = {w, h, 1},
                            .mipLevels = mips, .arrayLayers = 1, .samples = s, .usage = u};
    VkMemoryRequirements r;
    memset(i, 0, sizeof *i);
    if (vkCreateImage(g_vk.dev, &ci, NULL, &i->img) != VK_SUCCESS) goto failed;
    vkGetImageMemoryRequirements(g_vk.dev, i->img, &r);
    /* a depth or multisample picture that never leaves the chip's own fast memory takes no other where that kind is there */
    const VkMemoryPropertyFlags kind = u & VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT ? VK_MEMORY_PROPERTY_LAZILY_ALLOCATED_BIT : VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
    VkMemoryAllocateInfo ai = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, .allocationSize = r.size, .memoryTypeIndex = mem_type(r.memoryTypeBits, kind)};
    if (vkAllocateMemory(g_vk.dev, &ai, NULL, &i->mem) != VK_SUCCESS) goto failed;
    if (vkBindImageMemory(g_vk.dev, i->img, i->mem, 0) != VK_SUCCESS) goto failed;
    VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = i->img, .format = f,
                                .viewType = VK_IMAGE_VIEW_TYPE_2D,
                                .subresourceRange = {a, 0, mips, 0, 1}};
    if (vkCreateImageView(g_vk.dev, &vi, NULL, &i->view) != VK_SUCCESS) goto failed;
    live((struct Live){i->mem, VK_NULL_HANDLE, i->img, i->view});
    return 1;
failed:
    if (i->img) vkDestroyImage(g_vk.dev, i->img, NULL);
    if (i->mem) vkFreeMemory(g_vk.dev, i->mem, NULL);
    memset(i, 0, sizeof *i);
    return 0;
}

int gx_image(GxImage *i, uint32_t w, uint32_t h, uint32_t mips, VkFormat f, VkSampleCountFlagBits s, VkImageUsageFlags u, VkImageAspectFlags a)
{
    if (!try_image(i, w, h, mips, f, s, u, a)) host_fatal("Cannot allocate %ux%u Vulkan image", w, h);
    return 1;
}

void gx_image_free(GxImage *i)
{
    if (!i->img) return;
    dead(i->mem); vkDestroyImageView(g_vk.dev, i->view, NULL);
    vkDestroyImage(g_vk.dev, i->img, NULL);
    vkFreeMemory(g_vk.dev, i->mem, NULL);
    memset(i, 0, sizeof *i);
}

VkShaderModule gx_shader(const uint32_t *code, size_t size)
{
    VkShaderModuleCreateInfo ci = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = size, .pCode = code};
    VkShaderModule m;
    VK(vkCreateShaderModule(g_vk.dev, &ci, NULL, &m));
    return m;
}

static void barrier_mips(VkCommandBuffer cb, VkImage img, VkImageAspectFlags a, uint32_t mip, uint32_t mips, VkImageLayout from, VkImageLayout to)
{
    VkImageMemoryBarrier b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, .srcAccessMask = VK_ACCESS_MEMORY_WRITE_BIT, .dstAccessMask = VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
        .oldLayout = from, .newLayout = to, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
        .image = img, .subresourceRange = {a, mip, mips, 0, 1}};      /* the real numbers: "all that remain" was wrong on older Mali drivers */
    vkCmdPipelineBarrier(cb, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, NULL, 0, NULL, 1, &b);
}

void gx_barrier(VkCommandBuffer cb, VkImage img, VkImageAspectFlags a, VkImageLayout from, VkImageLayout to)
{
    barrier_mips(cb, img, a, 0, 1, from, to);
}

void gx_vk_lock(void) { pthread_mutex_lock(&g_queue_lock); }
void gx_vk_unlock(void) { pthread_mutex_unlock(&g_queue_lock); }

void gx_vk_submit(VkCommandBuffer cb, VkSemaphore wait, VkSemaphore signal, VkFence fence)
{
    VkPipelineStageFlags at = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO, .commandBufferCount = 1, .pCommandBuffers = &cb,
                       .waitSemaphoreCount = wait ? 1 : 0, .pWaitSemaphores = &wait, .pWaitDstStageMask = &at,
                       .signalSemaphoreCount = signal ? 1 : 0, .pSignalSemaphores = &signal};
    pthread_mutex_lock(&g_queue_lock);
    VkResult r = vkQueueSubmit(g_vk.queue, 1, &si, fence);
    pthread_mutex_unlock(&g_queue_lock);
    if (r != VK_SUCCESS) host_fatal("vkQueueSubmit: %d", (int)r);
}

/* the game thread's own work, waited for */
typedef struct Up Up;
static void up_send(void);
static void up_wait(Up *u);
static void now_begin(void)
{
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VK(vkResetCommandBuffer(g_cb, 0));
    VK(vkBeginCommandBuffer(g_cb, &bi));
}
static void now_end(void)
{
    VK(vkEndCommandBuffer(g_cb));
    VK(vkResetFences(g_vk.dev, 1, &g_fence));
    gx_vk_submit(g_cb, VK_NULL_HANDLE, VK_NULL_HANDLE, g_fence);
    VK(vkWaitForFences(g_vk.dev, 1, &g_fence, VK_TRUE, 5000000000ull));
}

/* --------------------------------------------------------------------- start */
static void vk_start(void);
static int extension_has(const char *name)
{
    uint32_t n = 0;
    int has = 0;
    vkEnumerateDeviceExtensionProperties(g_vk.phys, NULL, &n, NULL);
    VkExtensionProperties *p = calloc(n + 1, sizeof *p);
    if (p && vkEnumerateDeviceExtensionProperties(g_vk.phys, NULL, &n, p) == VK_SUCCESS)
        for (uint32_t i = 0; i < n; ++i) has |= !strcmp(p[i].extensionName, name);
    free(p);
    return has;
}

int gx_vk_open(void)
{
    VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "SM64DS", .apiVersion = VK_API_VERSION_1_1};
    const char *surface[8] = {"VK_KHR_surface",
#ifdef __ANDROID__
        "VK_KHR_android_surface"
#elif defined __APPLE__
        "VK_EXT_metal_surface"
#endif
    };
    uint32_t n = 256, ns = 1;
#if defined __ANDROID__ || defined __APPLE__
    ns = 2;
#elif defined HOST_WINDOW                                 /* whichever kind of window SDL opened */
    static const char *const kinds[] = {"VK_KHR_wayland_surface", "VK_KHR_xlib_surface", "VK_KHR_xcb_surface"};
    static VkExtensionProperties there[256];
    if (vkEnumerateInstanceExtensionProperties(NULL, &n, there) < 0) n = 0;
    for (size_t k = 0; k < sizeof kinds / sizeof *kinds; ++k) for (uint32_t i = 0; i < n; ++i) if (!strcmp(there[i].extensionName, kinds[k])) { surface[ns++] = kinds[k]; break; }
#endif
    VkInstanceCreateInfo ii = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app, .enabledExtensionCount = ns, .ppEnabledExtensionNames = surface};
    n = 1;
    driver_open();
    if (vkCreateInstance(&ii, NULL, &g_vk.inst) != VK_SUCCESS || (vkEnumeratePhysicalDevices(g_vk.inst, &n, &g_vk.phys) < 0) || !n) { host_log("[gx] no Vulkan here\n"); return 0; }
    VkPhysicalDeviceProperties pr;
    vkGetPhysicalDeviceProperties(g_vk.phys, &pr);
    VkPhysicalDeviceDriverProperties dr = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES, .pNext = NULL};
    if (extension_has("VK_KHR_driver_properties")) vkGetPhysicalDeviceProperties2(g_vk.phys, &(VkPhysicalDeviceProperties2){VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &dr});
    host_log("[gx] %s, Vulkan %u.%u.%u, driver %x %s %s (%s)\n", pr.deviceName, VK_API_VERSION_MAJOR(pr.apiVersion), VK_API_VERSION_MINOR(pr.apiVersion), VK_API_VERSION_PATCH(pr.apiVersion), pr.driverVersion, dr.driverName, dr.driverInfo, driver_is());
    VkQueueFamilyProperties fam[16];
    n = 16;
    vkGetPhysicalDeviceQueueFamilyProperties(g_vk.phys, &n, fam);
    while (g_vk.family < n && !(fam[g_vk.family].queueFlags & VK_QUEUE_GRAPHICS_BIT)) ++g_vk.family;
    if (g_vk.family == n) return 0;
    const float one = 1;
    VkDeviceQueueCreateInfo q = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, .queueFamilyIndex = g_vk.family, .queueCount = 1, .pQueuePriorities = &one};
    VkPhysicalDeviceFeatures can;
    vkGetPhysicalDeviceFeatures(g_vk.phys, &can);
    VkPhysicalDeviceFeatures f = {.samplerAnisotropy = can.samplerAnisotropy};
    g_aniso = !can.samplerAnisotropy ? 0 : pr.limits.maxSamplerAnisotropy < 8 ? pr.limits.maxSamplerAnisotropy : 8;
    const char *const ext[] = {"VK_KHR_swapchain", "VK_KHR_present_id", "VK_KHR_present_wait"};
    g_vk.windows = extension_has(ext[0]);
    VkDeviceCreateInfo di = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, .queueCreateInfoCount = 1, .pQueueCreateInfos = &q, .pEnabledFeatures = &f,
                             .enabledExtensionCount = (uint32_t)g_vk.windows, .ppEnabledExtensionNames = ext};
#ifdef HOST_WINDOW
    VkPhysicalDevicePresentWaitFeaturesKHR pw = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_WAIT_FEATURES_KHR};
    VkPhysicalDevicePresentIdFeaturesKHR pn = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PRESENT_ID_FEATURES_KHR, .pNext = &pw};
    if (g_vk.windows && extension_has(ext[1]) && extension_has(ext[2])) {
        vkGetPhysicalDeviceFeatures2(g_vk.phys, &(VkPhysicalDeviceFeatures2){VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &pn});
        if ((g_vk.waits = pw.presentWait && pn.presentId)) { di.enabledExtensionCount = 3; di.pNext = &pn; }
    }
#endif
    if (vkCreateDevice(g_vk.phys, &di, NULL, &g_vk.dev) != VK_SUCCESS) { host_log("[gx] the graphics chip can't be used\n"); return 0; }
    vkGetDeviceQueue(g_vk.dev, g_vk.family, 0, &g_vk.queue);
    static const VkFormat depth[] = {VK_FORMAT_D32_SFLOAT_S8_UINT, VK_FORMAT_D24_UNORM_S8_UINT};      /* one of them is always there */
    for (int i = 0; i < 2 && !g_depth; ++i) {
        VkFormatProperties fp;
        vkGetPhysicalDeviceFormatProperties(g_vk.phys, depth[i], &fp);
        if (fp.optimalTilingFeatures & VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) g_depth = depth[i];
    }
    if (!g_depth) return 0;
    vk_start();
    return 1;
}

/* the picture, its depth, and with soft edges the picture with four points a pixel, which becomes the other one in the end */
static VkRenderPass pass_make(int soft)
{
    const VkSampleCountFlagBits n = soft ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT;
    const VkAttachmentDescription a[3] = {
        {.format = VK_FORMAT_B8G8R8A8_UNORM, .samples = VK_SAMPLE_COUNT_1_BIT, .loadOp = soft ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
         .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE, .finalLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
        {.format = g_depth, .samples = n, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
         .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE, .finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL},
        {.format = VK_FORMAT_B8G8R8A8_UNORM, .samples = n, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
         .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE, .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}};
    const VkAttachmentReference whole = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL}, z = {1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL}, many = {2, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    const VkSubpassDescription sub = {.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = soft ? &many : &whole,
        .pResolveAttachments = soft ? &whole : NULL, .pDepthStencilAttachment = &z};
    const VkPipelineStageFlags draws = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    const VkAccessFlags writes = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT;
    const VkSubpassDependency d[2] = {{VK_SUBPASS_EXTERNAL, 0, draws | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, draws, writes, writes, 0},
        {0, VK_SUBPASS_EXTERNAL, draws, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT, writes, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT, 0}};
    const VkRenderPassCreateInfo ci = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = soft ? 3 : 2, .pAttachments = a, .subpassCount = 1, .pSubpasses = &sub, .dependencyCount = 2, .pDependencies = d};
    VkRenderPass p;
    VK(vkCreateRenderPass(g_vk.dev, &ci, NULL, &p));
    return p;
}

static void release_target(GxTarget *t)
{
    if (t->fb) vkDestroyFramebuffer(g_vk.dev, t->fb, NULL);
    gx_image_free(&t->picture); gx_image_free(&t->soft); gx_image_free(&t->depth);
    t->fb = VK_NULL_HANDLE;
}

int gx_target(GxTarget *t, uint32_t w, uint32_t h, int soft)
{
    const VkSampleCountFlagBits n = soft ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT;
    if (t->fb && t->w == w && t->h == h && t->samples == n) return 1;
    release_target(t);
    t->w = w; t->h = h; t->samples = n;
    if (!try_image(&t->picture, w, h, 1, VK_FORMAT_B8G8R8A8_UNORM, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT) ||
        (soft && !try_image(&t->soft, w, h, 1, VK_FORMAT_B8G8R8A8_UNORM, n, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT, VK_IMAGE_ASPECT_COLOR_BIT)) ||
        !try_image(&t->depth, w, h, 1, g_depth, n, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSIENT_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)) {
        release_target(t);
        return 0;
    }
    const VkImageView v[3] = {t->picture.view, t->depth.view, t->soft.view};
    const VkFramebufferCreateInfo fi = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = g_pass[soft != 0], .attachmentCount = soft ? 3 : 2, .pAttachments = v, .width = w, .height = h, .layers = 1};
    if (vkCreateFramebuffer(g_vk.dev, &fi, NULL, &t->fb) == VK_SUCCESS) return 1;
    t->fb = VK_NULL_HANDLE;
    release_target(t);
    return 0;
}

static Tex *tex_make(uint32_t id, const uint32_t *px, uint32_t w, uint32_t h);

#ifdef __ANDROID__
static char *cache_file(char *p, const char *more) { const char *h = getenv("HOME"); snprintf(p, 600, "%s/pipelines%s", h ? h : ".", more); return p; }
#endif

static void vk_start(void)
{
    g_pass[0] = pass_make(0);
    g_pass[1] = pass_make(1);
    VkPipelineCacheCreateInfo pc = {VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
#ifdef __ANDROID__
    size_t n = 0; void *had = NULL; char p[600]; FILE *f = fopen(cache_file(p, ""), "rb");             /* what the last run made: a driver passes by what another one wrote */
    if (f) { fseek(f, 0, SEEK_END); const long l = ftell(f); rewind(f); if (l > 32 && (had = malloc((size_t)l))) n = fread(had, 1, (size_t)l, f); fclose(f); }
    pc.initialDataSize = n; pc.pInitialData = had;
    if (n && vkCreatePipelineCache(g_vk.dev, &pc, NULL, &g_cache)) g_cache = VK_NULL_HANDLE;
    free(had); pc.initialDataSize = 0; pc.pInitialData = NULL;
#endif
    if (!g_cache) VK(vkCreatePipelineCache(g_vk.dev, &pc, NULL, &g_cache));
    VkCommandPoolCreateInfo pi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = g_vk.family};
    VK(vkCreateCommandPool(g_vk.dev, &pi, NULL, &g_pool));
    VkCommandBufferAllocateInfo ca = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = g_pool, .commandBufferCount = 1};
    VK(vkAllocateCommandBuffers(g_vk.dev, &ca, &g_cb));
    VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    VK(vkCreateFence(g_vk.dev, &fi, NULL, &g_fence));

    VkDescriptorSetLayoutBinding sb = {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL};
    VkDescriptorSetLayoutBinding tb[2] = {{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL}, {1, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL}};
    VkDescriptorSetLayoutCreateInfo li = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 1, .pBindings = &sb};
    VK(vkCreateDescriptorSetLayout(g_vk.dev, &li, NULL, &g_set_scene));
    li.bindingCount = 2;
    li.pBindings = tb;
    VK(vkCreateDescriptorSetLayout(g_vk.dev, &li, NULL, &g_set_tex));
    VkDescriptorSetLayout sets[2] = {g_set_scene, g_set_tex};
    VkPipelineLayoutCreateInfo pl = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 2, .pSetLayouts = sets};
    VK(vkCreatePipelineLayout(g_vk.dev, &pl, NULL, &g_layout));

    static const VkSamplerAddressMode mode[3] = {VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT};
    for (int filter = 0; filter < 3; ++filter)       /* TextureFilter 0 points, 1 smooth, 2 the same and fine from the side (hal/gpu_raster.cpp, sampler) */
        for (int i = 0; i < 9; ++i) {
            const VkFilter f = filter ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
            VkSamplerCreateInfo si = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = f, .minFilter = f,
                .mipmapMode = filter ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST, .maxLod = filter ? VK_LOD_CLAMP_NONE : 0,
                .addressModeU = mode[i % 3], .addressModeV = mode[i / 3], .anisotropyEnable = filter == 2 && g_aniso > 0, .maxAnisotropy = g_aniso};
            VK(vkCreateSampler(g_vk.dev, &si, NULL, &g_sampler[filter][i]));
        }
    g_vert = gx_shader(gx_vert, sizeof gx_vert);
    g_frag = gx_shader(gx_frag, sizeof gx_frag);
    g_frag_z = gx_shader(gx_frag_z, sizeof gx_frag_z);
    g_full = gx_shader(full_vert, sizeof full_vert);
    static const uint32_t white = 0xFFFFFFFFu;
    g_white = tex_make(0, &white, 1, 1);
    up_send();
}

/* ------------------------------------------------------------------- pipelines */
/* the state that Vulkan 1.1 wants in the pipeline: which side is left out, the depth test, what happens to the stencil */
typedef struct { uint32_t cull, dw, cmp, read, write; VkCompareOp func; VkStencilOp fail, zfail, pass; } State;      /* no holes: it is compared as bytes */
typedef struct { uint32_t key; State st; VkPipeline p; } Pipe;
static Pipe g_pipe[1024];
static int g_npipe;
static uint64_t g_pipe_ns;

/* pass: gx.frag's, or 5 the stencil alone, everywhere; prog: 0 none, 1 toon, 2 smooth toon, 3 highlight, 4 smooth highlight */
static VkPipeline pipe_get(int pass, int prog, int fog, int filter, int soft, const State *is)
{
    const uint32_t key = (uint32_t)(pass | prog << 3 | fog << 6 | (filter != 0) << 7 | soft << 8);
    pthread_mutex_lock(&g_pipe_lock);
    for (int i = 0; i < g_npipe; ++i)
        if (g_pipe[i].key == key && !memcmp(&g_pipe[i].st, is, sizeof *is)) {
            VkPipeline p = g_pipe[i].p;
            pthread_mutex_unlock(&g_pipe_lock);
            return p;
        }
    int32_t spec[5] = {pass, prog ? prog <= 2 ? 1 : 2 : 0, prog == 2 || prog == 4, fog, filter != 0};
    static const VkSpecializationMapEntry me[5] = {{0, 0, 4}, {1, 4, 4}, {2, 8, 4}, {3, 12, 4}, {4, 16, 4}};
    VkSpecializationInfo sp = {5, me, sizeof spec, spec};
    VkPipelineShaderStageCreateInfo st[2] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = g_vert, .pName = "main"},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = g_frag, .pName = "main", .pSpecializationInfo = &sp}};
    if (pass == 5) st[0].module = g_full;
    /* Mali, PowerVR and newer Adreno drivers write the stencil even for a pixel the shader throws away, unless the depth is written or comes from the shader (PPSSPP, thin3d_vulkan.cpp) */
    if ((pass == 1 || pass == 2) && !is->dw && !soft) st[1].module = g_frag_z;       /* shortcut: not with edge smoothing, where it is the pixel's depth and not each sample's; if a phone shows it there, one draw for every sample */
    VkVertexInputBindingDescription vb = {0, sizeof(Vert), VK_VERTEX_INPUT_RATE_VERTEX};
    VkVertexInputAttributeDescription va[3] = {{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, offsetof(Vert, clip)}, {1, 0, VK_FORMAT_R32G32_SFLOAT, offsetof(Vert, uv)}, {2, 0, VK_FORMAT_R8G8B8A8_UINT, offsetof(Vert, col)}};
    VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &vb, .vertexAttributeDescriptionCount = pass == 5 ? 0 : 3, .pVertexAttributeDescriptions = va};
    VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1};
    VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .cullMode = is->cull, .frontFace = VK_FRONT_FACE_CLOCKWISE, .lineWidth = 1};
    VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = soft ? VK_SAMPLE_COUNT_4_BIT : VK_SAMPLE_COUNT_1_BIT};
    const VkStencilOpState so = {is->fail, is->pass, is->zfail, is->func, is->read, is->write, 0};
    VkPipelineDepthStencilStateCreateInfo ds = {VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO, .depthTestEnable = 1, .depthWriteEnable = is->dw, .depthCompareOp = is->cmp,
        .stencilTestEnable = 1, .front = so, .back = so};
    VkPipelineColorBlendAttachmentState at = {.blendEnable = pass == 1 || pass == 3, .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
        .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, .colorBlendOp = VK_BLEND_OP_ADD, .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
        .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE, .alphaBlendOp = VK_BLEND_OP_MAX, .colorWriteMask = pass >= 4 ? 0 : 15};
    VkPipelineColorBlendStateCreateInfo bl = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &at};
    static const VkDynamicState dy[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR, VK_DYNAMIC_STATE_STENCIL_REFERENCE};
    VkPipelineDynamicStateCreateInfo dyn = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = sizeof dy / sizeof *dy, .pDynamicStates = dy};
    VkGraphicsPipelineCreateInfo ci = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = pass == 5 ? 1 : 2, .pStages = st, .pVertexInputState = &vi,
        .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms, .pDepthStencilState = &ds,
        .pColorBlendState = &bl, .pDynamicState = &dyn, .layout = g_layout, .renderPass = g_pass[soft]};
    VkPipeline p;
    const uint64_t t0 = host_clock_ns(0);
    VK(vkCreateGraphicsPipelines(g_vk.dev, g_cache, 1, &ci, NULL, &p));
    g_pipe_ns += host_clock_ns(0) - t0; (void)g_pipe_ns;
    if (g_npipe == (int)(sizeof g_pipe / sizeof *g_pipe)) host_fatal("too many pipelines");
    g_pipe[g_npipe++] = (Pipe){key, *is, p};
    pthread_mutex_unlock(&g_pipe_lock);
    return p;
}

#ifdef __ANDROID__
typedef struct { size_t size; int pipes; uint64_t ns; uint8_t data[]; } CacheData;
static pthread_mutex_t g_cache_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t g_cache_idle = PTHREAD_COND_INITIALIZER;
static CacheData *g_cache_pending;
static int g_cache_busy, g_cache_closing, g_cache_kept;

static CacheData *cache_capture(void)                              /* g_pipe_lock and g_cache_lock held */
{
    size_t n = 0;
    if (!g_cache || g_npipe == g_cache_kept || vkGetPipelineCacheData(g_vk.dev, g_cache, &n, NULL) || !n) return NULL;
    CacheData *d = malloc(sizeof *d + n);
    if (!d) return NULL;
    d->size = n; d->pipes = g_npipe; d->ns = g_pipe_ns;
    if (vkGetPipelineCacheData(g_vk.dev, g_cache, &n, d->data)) { free(d); return NULL; }
    d->size = n;
    return d;
}
static void *cache_write(void *arg)
{
    CacheData *d = arg;
    for (;;) {
        char p[600], q[600];
        FILE *f = fopen(cache_file(p, ".part"), "wb");
        int kept = 0;
        if (f) { const int ok = fwrite(d->data, 1, d->size, f) == d->size; if (!fclose(f) && ok && !rename(p, cache_file(q, ""))) kept = 1; }
        if (kept) { pthread_mutex_lock(&g_cache_lock); g_cache_kept = d->pipes; pthread_mutex_unlock(&g_cache_lock); }
        host_log("[gx] %d pipelines made in %.0f ms, %zu bytes kept\n", d->pipes, d->ns / 1e6, kept ? d->size : 0);
        free(d);
        pthread_mutex_lock(&g_cache_lock);
        d = g_cache_pending;
        g_cache_pending = NULL;
        if (!d) { g_cache_busy = 0; pthread_cond_broadcast(&g_cache_idle); pthread_mutex_unlock(&g_cache_lock); return NULL; }
        pthread_mutex_unlock(&g_cache_lock);
    }
}
#endif

/* The game has ended and its process goes on (win_stays, x86/win.c). shortcut: the small things (layouts, passes, samplers, fences) are left to the driver */
void gx_vk_close(void)
{
    if (!g_vk.dev) return;
#ifdef __ANDROID__
    pthread_mutex_lock(&g_cache_lock);
    g_cache_closing = 1;
    while (g_cache_busy) pthread_cond_wait(&g_cache_idle, &g_cache_lock);
    pthread_mutex_unlock(&g_cache_lock);
#endif
    vkDeviceWaitIdle(g_vk.dev);
    for (int i = 0; i < g_npipe; ++i) vkDestroyPipeline(g_vk.dev, g_pipe[i].p, NULL);
    for (size_t k = 0; k < g_lives; ++k) {
        const struct Live l = g_live[k];
        vkDestroyImageView(g_vk.dev, l.view, NULL); vkDestroyImage(g_vk.dev, l.img, NULL); vkDestroyBuffer(g_vk.dev, l.buf, NULL); vkFreeMemory(g_vk.dev, l.mem, NULL);
    }
    free(g_live); g_live = NULL; g_lives = g_live_room = 0; g_npipe = 0;
    vkDestroyPipelineCache(g_vk.dev, g_cache, NULL); g_cache = VK_NULL_HANDLE; vkDestroyCommandPool(g_vk.dev, g_pool, NULL);
    vkDestroyDevice(g_vk.dev, NULL); vkDestroyInstance(g_vk.inst, NULL); g_vk.dev = VK_NULL_HANDLE;
#ifdef __ANDROID__
    pthread_mutex_lock(&g_cache_lock); g_cache_closing = g_cache_kept = 0; pthread_mutex_unlock(&g_cache_lock);
#endif
}

#ifdef __ANDROID__
/* when the game goes to the background or ends: the next start need not make the pipelines anew, which holds up the picture they are first in.
   Capture here, but let one short-lived writer do the file work; close waits for it and prevents new captures. */
void gx_vk_keep(int finish)
{
    pthread_mutex_lock(&g_cache_lock);
    if (g_cache_closing) { pthread_mutex_unlock(&g_cache_lock); return; }
    pthread_mutex_lock(&g_pipe_lock);
    CacheData *d = cache_capture();
    pthread_mutex_unlock(&g_pipe_lock);
    if (d) {
        if (g_cache_busy) { free(g_cache_pending); g_cache_pending = d; }       /* only the newest waiting capture is needed */
        else {
            pthread_t writer;
            g_cache_busy = 1;
            if (pthread_create(&writer, NULL, cache_write, d)) { g_cache_busy = 0; free(d); host_log("[gx] no pipeline cache writer\n"); }
            else pthread_detach(writer);
        }
    }
    while (finish && g_cache_busy) pthread_cond_wait(&g_cache_idle, &g_cache_lock);
    pthread_mutex_unlock(&g_cache_lock);
}
#endif

/* ------------------------------------------------------------------- textures */
static uint32_t tex_slot(uint32_t id)
{
    uint32_t i = id * 2654435761u >> 21;
    while (g_tex[i] && g_tex[i]->id != id) i = (i + 1) & (TEX_MAX - 1);
    return i;
}

static void tex_drop(Tex *t)
{
    if (--t->refs) return;
    up_wait(t->up);
    vkDestroyDescriptorPool(g_vk.dev, t->pool, NULL);
    gx_image_free(&t->img);
    free(t);
}

static void tex_forget(uint32_t id)
{
    uint32_t i = tex_slot(id);
    if (!g_tex[i]) return;
    tex_drop(g_tex[i]);
    g_tex[i] = NULL;
    --g_ntex;
    /* whoever was pushed past this place by it moves up */
    for (i = (i + 1) & (TEX_MAX - 1); g_tex[i]; i = (i + 1) & (TEX_MAX - 1)) {
        Tex *m = g_tex[i];
        g_tex[i] = NULL;
        g_tex[tex_slot(m->id)] = m;
    }
}

static void tex_forget_all(void)
{
    for (uint32_t i = 0; i < TEX_MAX; ++i)
        if (g_tex[i]) {
            tex_drop(g_tex[i]);
            g_tex[i] = NULL;
        }
    g_ntex = 0;
}

/* New textures go to the chip together, without a wait: what draws with them is sent to the same queue later. A level's new ones were 50 ms of waits. */
struct Up { VkCommandBuffer cb; VkFence fence; GxBuffer *from; uint32_t n, room; int sent; };
static Up g_up[4], *g_up_open;
static void up_done(Up *u)                       /* waits, if need be */
{
    if (!u->sent) return;
    VK(vkWaitForFences(g_vk.dev, 1, &u->fence, VK_TRUE, 5000000000ull));
    for (uint32_t i = 0; i < u->n; ++i) gx_buffer_free(&u->from[i]);
    u->n = 0;
    u->sent = 0;
}
static Up *up_begin(void)
{
    static uint32_t next;
    if (g_up_open) return g_up_open;
    Up *u = &g_up[next++ % (sizeof g_up / sizeof *g_up)];
    if (!u->cb) {
        VkCommandBufferAllocateInfo ca = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = g_pool, .commandBufferCount = 1};
        VK(vkAllocateCommandBuffers(g_vk.dev, &ca, &u->cb));
        VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        VK(vkCreateFence(g_vk.dev, &fi, NULL, &u->fence));
    }
    up_done(u);
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VK(vkResetCommandBuffer(u->cb, 0));
    VK(vkBeginCommandBuffer(u->cb, &bi));
    return g_up_open = u;
}
static void up_send(void)
{
    Up *u = g_up_open;
    if (!u) return;
    VK(vkEndCommandBuffer(u->cb));
    VK(vkResetFences(g_vk.dev, 1, &u->fence));
    gx_vk_submit(u->cb, VK_NULL_HANDLE, VK_NULL_HANDLE, u->fence);
    u->sent = 1;
    g_up_open = NULL;
}
static void up_wait(Up *u) { if (u == g_up_open) up_send(); up_done(u); }        /* before one of its textures may go */
static void up_tidy(void)
{
    for (size_t i = 0; i < sizeof g_up / sizeof *g_up; ++i) if (g_up[i].sent && vkGetFenceStatus(g_vk.dev, g_up[i].fence) == VK_SUCCESS) up_done(&g_up[i]);
}
static GxBuffer *up_from(Up *u, VkDeviceSize size, int *cached)
{
    if (u->n == u->room) { u->room = u->room ? 2 * u->room : 32; u->from = realloc(u->from, u->room * sizeof *u->from); if (!u->from) host_fatal("out of memory"); }
    GxBuffer *b = &u->from[u->n++];
    *b = (GxBuffer){0};
    buffer_make(b, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT, cached);
    return b;
}

static Tex *tex_make(uint32_t id, const uint32_t *px, uint32_t w, uint32_t h)
{
    Tex *t = calloc(1, sizeof *t);
    uint32_t mips = 1;
    while ((w | h) >> mips) ++mips;
    t->id = id; t->w = w; t->h = h; t->refs = 1;
    Up *u = t->up = up_begin();
    const VkCommandBuffer cb = u->cb;
    const size_t bytes = 4ull * w * h;
    int cached;
    const GxBuffer up = *up_from(u, bytes, &cached);
    /* Cached staging can be repaired in place; never read back write-combined memory. Opaque textures need no repair. */
    if (cached) {
        memcpy(up.at, px, bytes);
        bleed(up.at, w, h);
    } else {
        uint8_t clear = 0;
        for (size_t i = 0; i < (size_t)w * h; ++i) clear |= px[i] >> 24 == 0;
        if (!clear) memcpy(up.at, px, bytes);
        else {
            uint32_t *mine = malloc(bytes);
            if (!mine) host_fatal("out of memory");
            memcpy(mine, px, bytes);
            bleed(mine, w, h);
            memcpy(up.at, mine, bytes);
            free(mine);
        }
    }
    gx_image(&t->img, w, h, mips, VK_FORMAT_B8G8R8A8_UNORM, VK_SAMPLE_COUNT_1_BIT,
             VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
    barrier_mips(cb, t->img.img, VK_IMAGE_ASPECT_COLOR_BIT, 0, mips, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL);
    VkBufferImageCopy c = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {w, h, 1}};
    vkCmdCopyBufferToImage(cb, up.buf, t->img.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &c);
    for (uint32_t m = 1; m < mips; ++m) {
        barrier_mips(cb, t->img.img, VK_IMAGE_ASPECT_COLOR_BIT, m - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
#define SIDE(s, k) ((int32_t)((s) >> (k) ? (s) >> (k) : 1))
        VkImageBlit b = {.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m - 1, 0, 1}, .srcOffsets = {{0}, {SIDE(w, m - 1), SIDE(h, m - 1), 1}},
                         .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, m, 0, 1}, .dstOffsets = {{0}, {SIDE(w, m), SIDE(h, m), 1}}};
        vkCmdBlitImage(cb, t->img.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t->img.img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &b, VK_FILTER_LINEAR);
    }
    if (mips > 1) barrier_mips(cb, t->img.img, VK_IMAGE_ASPECT_COLOR_BIT, 0, mips - 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    barrier_mips(cb, t->img.img, VK_IMAGE_ASPECT_COLOR_BIT, mips - 1, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

    VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 96};
    VkDescriptorPoolCreateInfo pi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 48, .poolSizeCount = 1, .pPoolSizes = &ps};
    VK(vkCreateDescriptorPool(g_vk.dev, &pi, NULL, &t->pool));
    return t;
}
/* by the game's thread, while it makes a scene's list */
static VkDescriptorSet tex_set(Tex *t, int filter, int wrap)
{
    VkDescriptorSet *to = &t->set[filter][wrap];
    if (*to) return *to;
    VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = t->pool, .descriptorSetCount = 1, .pSetLayouts = &g_set_tex};
    VK(vkAllocateDescriptorSets(g_vk.dev, &ai, to));
    const int u = wrap & 1 ? wrap & 4 ? 2 : 1 : 0, v = wrap & 2 ? wrap & 8 ? 2 : 1 : 0;
    VkDescriptorImageInfo ii[2] = {{g_sampler[filter][v * 3 + u], t->img.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}, {g_sampler[0][v * 3 + u], t->img.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL}};
    VkWriteDescriptorSet wr[2];                             /* one for each binding: a count of 2 that goes on into the next one left it empty on an Adreno 618, and all of the 3D was gone */
    for (uint32_t i = 0; i < 2; ++i) wr[i] = (VkWriteDescriptorSet){VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = *to, .dstBinding = i, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii[i]};
    vkUpdateDescriptorSets(g_vk.dev, 2, wr, 0, NULL);
    return *to;
}

static Tex *tex_get(uint32_t id, uint32_t at, uint32_t w, uint32_t h)
{
    uint32_t i = tex_slot(id);
    if (g_tex[i]) return g_tex[i];
    if (g_ntex > TEX_MAX * 3 / 4 || w > 4096 || h > 4096 || !mem_ok(at, 4ull * w * h)) return NULL;
    ++g_ntex;
    return g_tex[i] = tex_make(id, (const uint32_t *)(const void *)mem_at(at, 4), w, h);
}

/* ---------------------------------------------------------------------- scenes */
GxScene *gx_scene_new(void)
{
    GxScene *s = calloc(1, sizeof *s);
    VkDescriptorPoolSize ps = {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1};
    VkDescriptorPoolCreateInfo pi = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = 1, .poolSizeCount = 1, .pPoolSizes = &ps};
    VK(vkCreateDescriptorPool(g_vk.dev, &pi, NULL, &s->pool));
    gx_buffer(&s->tables, sizeof(Tables), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT);
    VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = s->pool, .descriptorSetCount = 1, .pSetLayouts = &g_set_scene};
    VK(vkAllocateDescriptorSets(g_vk.dev, &ai, &s->set));
    VkDescriptorBufferInfo bi = {s->tables.buf, 0, VK_WHOLE_SIZE};
    VkWriteDescriptorSet wr = {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = s->set, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, .pBufferInfo = &bi};
    vkUpdateDescriptorSets(g_vk.dev, 1, &wr, 0, NULL);
    return s;
}

/* the tolerance of the "equal" depth test: hal/gpu_raster.cpp, eq_w_step */
static float w_step(uint32_t t)
{
    float m = 0;
    for (uint32_t k = 0; k < 3; ++k) m = fmaxf(m, fabsf(f32at(t + VERTEX * k + 12)));
    float raw = m * 4096.0f;
    uint32_t r = raw >= 4294967040.0f ? 0xFFFFFFFFu : (uint32_t)raw, size = 0;
    while (size < 32 && r >> size) size += 4;
    return (float)(1u << (size > 16 ? size - 16 : 0)) * (1.0f / 4096.0f);
}

static void tri_put(const Frame *f, uint32_t t, Vert *o, const Tex *x, int eq)
{
    float tu = 0, tv = 0, q = eq && f->wdepth ? 255.0f * w_step(t) : 0;
    uint8_t pa = ld8(t + T_ALPHA), s = ld8(t + T_SCALE);
    if (pa == 0 || pa > 31) pa = 31;
    if (x) {
        tu = (float)(s ? s : 1) / (float)x->w;
        tv = (float)(s ? s : 1) / (float)x->h;
    }
    for (int k = 0; k < 3; ++k, ++o, t += VERTEX) {
        float p[14];
        uint32_t col = ld32(t + 24);
        memcpy(p, mem_at(t, VERTEX), VERTEX);
        const float w = p[3];
        o->clip[0] = (p[0] * 2.0f / (float)f->w - 1.0f) * w;
        o->clip[1] = (p[1] * 2.0f / (float)f->h - 1.0f) * w;
        o->clip[2] = f->wdepth ? WDEPTH * (1.0f + (eq ? q / w : 0)) : (1.0f - p[2] + (eq ? 1024.0f / 16777216.0f : 0)) * w;
        o->clip[3] = w;
        o->uv[0] = p[4] * tu;
        o->uv[1] = p[5] * tv;
        o->col[0] = (uint8_t)(col >> 16);
        o->col[1] = (uint8_t)(col >> 8);
        o->col[2] = (uint8_t)col;
        o->col[3] = pa;
    }
}

static Draw *draw_new(GxScene *s)
{
    if (s->ndraw == s->cdraw) s->draw = realloc(s->draw, (s->cdraw = s->cdraw ? s->cdraw * 2 : 1024) * sizeof *s->draw);
    if (!s->draw) host_fatal("out of memory");
    Draw *d = &s->draw[s->ndraw++];
    memset(d, 0, sizeof *d);
    return d;
}

static void scene_hold(GxScene *s, Tex *t)
{
    for (uint32_t i = s->ntex; i-- > 0;) if (s->tex[i] == t) return;
    if (s->ntex == s->ctex) s->tex = realloc(s->tex, (s->ctex = s->ctex ? s->ctex * 2 : 256) * sizeof *s->tex);
    if (!s->tex) host_fatal("out of memory");
    s->tex[s->ntex++] = t;
    ++t->refs;
}

/* The list as vertices and runs of triangles that are drawn alike; 0 if it can't be drawn here. */
static int list_make(GxScene *s, const Frame *f)
{
    Vert *vtx = s->vtx.at;
    uint32_t n = 0;
    int was_mask = 0, groups = 0, later = 0;
    s->ndraw = 0;
    for (int pass = 0; pass < 3; ++pass) {
        Draw *d = NULL;
        const int layer = pass == 2;
        if (pass == 1 && !later) continue;
        if (layer && f->nothers) draw_new(s)->kind = K_CLEAR;
        const uint32_t first = s->ndraw, count = layer ? f->nothers : f->count;
        for (uint32_t i = 0, t = layer ? f->others : f->tris; i < count; ++i, t += TRI) {
            const int tl = ld8(t + T_TL) != 0, mode = ld8(t + T_MODE), pid = ld8(t + T_POLYID) & 63;
            if (!layer && tl != pass) {
                later |= tl;
                continue;
            }
            if (pass != 1 && mode == 3) continue;
            const int mask = mode == 3 && !pid;
            if (pass == 1) {
                if (mask && !was_mask && groups++) {
                    draw_new(s)->kind = K_CLEAR;
                    d = NULL;
                }
                was_mask = mask;
            }
            const uint8_t cull = ld8(t + T_CULL) & 3;
            const float ax = f32at(t), ay = f32at(t + 4), bx = f32at(t + VERTEX), by = f32at(t + VERTEX + 4), cx = f32at(t + 2 * VERTEX), cy = f32at(t + 2 * VERTEX + 4);
            const float area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
            if (fabsf(area) < 1e-6f || !(cull & (area > 0 ? 1 : 2))) continue;
            Tex *x = NULL;
            const uint32_t tex = mask ? 0 : ld32(t + T_TEX);
            if (tex) {
                const uint32_t w = ld32(t + T_TW), h = ld32(t + T_TH), id = ld32(t + T_ID);
                if ((int32_t)w > 0 && (int32_t)h > 0) {
                    x = id ? tex_get(id, tex, w, h) : NULL;
                    if (!x) return 0;
                }
            }
            const uint8_t alpha = ld8(t + T_ALPHA);
            const uint8_t kind = layer ? K_LAYERZ : !pass ? K_OPAQUE : mode == 3 ? mask ? K_MASK : K_SHADOW : alpha == 0 || alpha >= 31 ? K_TLOP : K_TL;
            uint8_t toon = mode == 2 && f->toon ? f->toon == 1 ? 1 : 3 : 0;
            if (toon && f->toon_blend && f32at(f->toon_blend + 31 * 4) > 0.5f) ++toon;
            const uint8_t fog = f->fog && (layer || kind <= K_TLOP) && ld8(t + T_FOG);
            const uint8_t eq = mode != 3 && ld8(t + T_EQ), dw = kind <= K_TLOP && ld8(t + T_DTL), wrap = x ? ld8(t + T_WRAP) & 15 : 0;
            if (!d || d->kind != kind || d->prog != toon || d->fog != fog || d->eq != eq || d->dw != dw || d->pid != pid ||
                d->wrap != wrap || d->t != x || d->cull != cull) {
                d = draw_new(s);
                d->kind = kind; d->prog = toon; d->fog = fog; d->eq = eq; d->dw = dw; d->pid = (uint8_t)pid; d->wrap = wrap; d->cull = cull;
                d->t = x;
                d->first = n;
                if (x) scene_hold(s, x);
                d->set = tex_set(x ? x : g_white, s->filter, wrap);
            }
            tri_put(f, t, &vtx[n], x, eq);
            n += 3;
            d->count += 3;
        }
        for (uint32_t i = first, end = s->ndraw; layer && i < end; ++i) {     /* once more, now that it is known which pixels are in front */
            Draw *o = draw_new(s);
            *o = s->draw[i];
            o->kind = K_LAYER;
        }
    }
    return 1;
}

static int scene_load(GxScene *s, uint32_t at);
int gx_scene_load(GxScene *s, uint32_t at)
{
    const int ok = scene_load(s, at);
    up_send();
    up_tidy();
    return ok;
}
static int scene_load(GxScene *s, uint32_t at)
{
    Frame f;
    if (!mem_ok(at, sizeof f)) return 0;
    memcpy(&f, mem_at(at, sizeof f), sizeof f);
    if (f.w <= 0 || f.h <= 0 || f.w > 8192 || f.h > 8192 || !mem_ok(f.tris, (uint64_t)f.count * TRI) || (f.nothers && !mem_ok(f.others, (uint64_t)f.nothers * TRI))) return 0;
    for (uint32_t i = 0; i < s->ntex; ++i) tex_drop(s->tex[i]);
    s->ntex = 0;
    if (f.gen != g_gen) {
        tex_forget_all();
        g_gen = f.gen;
    }
    for (int32_t i = 0; i < f.nretired; ++i) tex_forget(ld32(f.retired + 4 * (uint32_t)i));
    s->filter = f.filter < 0 || f.filter > 2 ? 0 : f.filter;
    const VkDeviceSize need = ((VkDeviceSize)f.count + f.nothers + 1) * 3 * sizeof(Vert);
    if (s->vtx.size < need) {
        gx_buffer_free(&s->vtx);
        gx_buffer(&s->vtx, need + need / 2, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT);
    }
    if (!list_make(s, &f)) {
        /* too many textures at once: start over with none kept */
        for (uint32_t i = 0; i < s->ntex; ++i) tex_drop(s->tex[i]);
        s->ntex = 0;
        tex_forget_all();
        if (!list_make(s, &f)) return 0;
    }
    s->w = f.w;
    s->h = f.h;
    s->stride = f.stride;
    s->clear = f.clear;
    memcpy(s->clip, f.clip, sizeof s->clip);
    Tables *t = s->tables.at;
    if (f.toon)
        for (uint32_t i = 0; i < 32; ++i) {
            for (uint32_t k = 0; k < 3; ++k) t->toon[i][k] = f32at(f.toon_rgb + 12 * i + 4 * k);
            t->toon[i][3] = f.toon_blend ? f32at(f.toon_blend + 4 * i) : 0;
        }
    if (f.fog) {
        t->fogp[0] = (float)(1u << f.fog_shift);
        t->fogp[1] = (float)f.fog_offset;
        t->fogp[2] = f.wdepth ? f.fog_wscale : 0;
        for (int i = 0; i < 3; ++i) t->fogc[i] = f.fog_rgb[i];
        for (uint32_t i = 0; i < 34; ++i) t->fogt[i] = (float)(int32_t)ld32(f.fog_tab + 4 * i);
    }
    return 1;
}

/* --------------------------------------------------------------------- drawing */
#define KEEP VK_STENCIL_OP_KEEP
#define ZERO VK_STENCIL_OP_ZERO
#define REPL VK_STENCIL_OP_REPLACE

static void draw_run(const GxScene *s, VkCommandBuffer c, int soft, const Draw *d, VkPipeline *bound)
{
    const uint8_t nearer = d->eq ? VK_COMPARE_OP_GREATER_OR_EQUAL : VK_COMPARE_OP_GREATER, all = VK_COMPARE_OP_ALWAYS;
    const uint8_t cull = (uint8_t)((d->cull & 1 ? 0 : VK_CULL_MODE_FRONT_BIT) | (d->cull & 2 ? 0 : VK_CULL_MODE_BACK_BIT));
    /* pass, how it is coloured, depth, stencil: the test, what the test reads and writes, what happens if it fails, if the depth does, if neither does */
#define SET(pass_, prog_, fog_, cull_, dw_, cmp_, ref_, ...) do { \
        const State st_ = {cull_, dw_, cmp_, __VA_ARGS__}; \
        const VkPipeline p_ = pipe_get(pass_, prog_, fog_, s->filter, soft, &st_); \
        if (p_ != *bound) vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, *bound = p_); \
        vkCmdSetStencilReference(c, VK_STENCIL_FACE_FRONT_AND_BACK, ref_); } while (0)
#define DRAW() vkCmdDraw(c, d->count, 1, d->first, 0)
    if (d->kind == K_CLEAR) {      /* the shadow mask, everywhere; the polygon IDs beside it stay */
        SET(5, 0, 0, 0, 0, all, 0, 0xFF, 0x80, VK_COMPARE_OP_ALWAYS, ZERO, ZERO, ZERO);
        vkCmdDraw(c, 3, 1, 0, 0);
        return;
    }
    vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 1, 1, &d->set, 0, NULL);
    switch (d->kind) {
    case K_OPAQUE:
        /* a variant without gx.frag's "discard", for textures without holes: tried, and Arm's driver on a Mali-G1 then draws tiles with wrong colours */
        SET(0, d->prog, d->fog, cull, 1, nearer, d->pid, 0xFF, 0x7F, VK_COMPARE_OP_ALWAYS, KEEP, KEEP, REPL);
        DRAW();
        break;
    case K_TL:
    case K_TLOP:
        SET(1, d->prog, d->fog, cull, d->dw, nearer, 0x40u | d->pid, 0x7F, 0x7F, VK_COMPARE_OP_NOT_EQUAL, KEEP, KEEP, REPL);
        DRAW();
        if (d->kind == K_TLOP) {
            SET(2, d->prog, d->fog, cull, 1, nearer, d->pid, 0xFF, 0x7F, VK_COMPARE_OP_ALWAYS, KEEP, KEEP, REPL);
            DRAW();
        }
        break;
    /* Another player is solid in itself and see-through as a whole: the nearest pixel of all of them, once. */
    case K_LAYERZ:
        SET(4, 0, 0, cull, 1, nearer, 0, 0, 0, all, KEEP, KEEP, KEEP);
        DRAW();
        break;
    case K_LAYER:
        SET(1, d->prog, d->fog, cull, 0, VK_COMPARE_OP_GREATER_OR_EQUAL, 0x80, 0x80, 0x80, VK_COMPARE_OP_NOT_EQUAL, KEEP, KEEP, REPL);
        DRAW();
        SET(2, d->prog, d->fog, cull, 0, VK_COMPARE_OP_GREATER_OR_EQUAL, 0x80, 0x80, 0x80, VK_COMPARE_OP_NOT_EQUAL, KEEP, KEEP, REPL);
        DRAW();
        break;
    case K_MASK:
        SET(4, 0, 0, cull, 0, nearer, 0x80, 0xFF, 0x80, VK_COMPARE_OP_ALWAYS, KEEP, REPL, KEEP);
        DRAW();
        break;
    case K_SHADOW:                 /* take the mask off the caster itself, then draw where it is left and take it off there */
        SET(4, 0, 0, cull, 0, all, d->pid, 0x7F, 0x80, VK_COMPARE_OP_EQUAL, KEEP, ZERO, ZERO);
        DRAW();
        SET(3, 0, 0, cull, 0, nearer, 0x80, 0x80, 0x80, VK_COMPARE_OP_EQUAL, KEEP, ZERO, ZERO);
        DRAW();
        break;
    }
}

void gx_scene_draw(GxScene *s, VkCommandBuffer cb, const GxTarget *t)
{
    const int soft = t->samples != VK_SAMPLE_COUNT_1_BIT;
    VkClearValue v[3];
    memset(v, 0, sizeof v);
    for (int i = 0; i < 3; ++i) v[0].color.float32[i] = (float)(s->clear >> (16 - 8 * i) & 255) / 255.0f;
    v[2] = v[0];
    const VkRenderPassBeginInfo bi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = g_pass[soft], .framebuffer = t->fb, .renderArea = {{0, 0}, {t->w, t->h}}, .clearValueCount = soft ? 3 : 2, .pClearValues = v};
    vkCmdBeginRenderPass(cb, &bi, VK_SUBPASS_CONTENTS_INLINE);
    VkViewport vp = {0, 0, (float)t->w, (float)t->h, 0, 1};
    /* the game's own cut, scaled with the picture */
    const int32_t x0 = (int32_t)((int64_t)s->clip[0] * t->w / s->w), y0 = (int32_t)((int64_t)s->clip[1] * t->h / s->h);
    const int32_t x1 = (int32_t)((int64_t)s->clip[2] * t->w / s->w), y1 = (int32_t)((int64_t)s->clip[3] * t->h / s->h);
    VkRect2D sc = {{x0 > 0 ? x0 : 0, y0 > 0 ? y0 : 0}, {x1 > x0 ? (uint32_t)(x1 - x0) : 0, y1 > y0 ? (uint32_t)(y1 - y0) : 0}};
    vkCmdSetViewport(cb, 0, 1, &vp);
    vkCmdSetScissor(cb, 0, 1, &sc);
    vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 1, &s->set, 0, NULL);
    const VkDeviceSize zero = 0;
    vkCmdBindVertexBuffers(cb, 0, 1, &s->vtx.buf, &zero);
    VkPipeline bound = VK_NULL_HANDLE;
    for (uint32_t i = 0; i < s->ndraw; ++i) draw_run(s, cb, soft, &s->draw[i], &bound);
    vkCmdEndRenderPass(cb);
}

static GxBuffer g_back;
static void back_copy(VkImage img, VkImageLayout is, uint32_t w, uint32_t h)
{
    if (g_back.size < 4ull * w * h) { gx_buffer_free(&g_back); gx_buffer(&g_back, 4ull * w * h, VK_BUFFER_USAGE_TRANSFER_DST_BIT); }
    gx_barrier(g_cb, img, VK_IMAGE_ASPECT_COLOR_BIT, is, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkBufferImageCopy c = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {w, h, 1}};
    vkCmdCopyImageToBuffer(g_cb, img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, g_back.buf, 1, &c);
    gx_barrier(g_cb, img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, is);
    gx_to_host(g_cb);
}
void gx_read(VkImage img, VkImageLayout is, uint32_t w, uint32_t h, uint32_t *to)
{
    now_begin();
    back_copy(img, is, w, h);
    now_end();
    memcpy(to, gx_buffer_read(&g_back), 4ull * w * h);
}
const uint32_t *gx_scene_read(GxScene *s, int *w, int *h)
{
    static GxTarget t;
    *w = s->w;
    *h = s->h;
    if (!gx_target(&t, (uint32_t)s->w, (uint32_t)s->h, 0)) host_fatal("Cannot allocate GPU readback target");
    now_begin();
    gx_scene_draw(s, g_cb, &t);
    back_copy(t.picture.img, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, t.w, t.h);
    now_end();
    return gx_buffer_read(&g_back);
}

int gx_scene_stride(const GxScene *s) { return s->stride; }
void gx_scene_size(const GxScene *s, int *w, int *h) { *w = s->w; *h = s->h; }
uint32_t gx_scene_clear(const GxScene *s) { return s->clear & 0xFFFFFFu; }
