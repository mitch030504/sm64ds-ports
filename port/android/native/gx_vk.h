/* port/android/native/gx_vk.h -- the game's 3D picture on Vulkan 1.1 without any extension. */
#ifndef GX_VK_H
#define GX_VK_H
#include <stdint.h>
#include "driver.h"

typedef struct {
    VkInstance inst;
    VkPhysicalDevice phys;
    VkDevice dev;
    uint32_t family;
    VkQueue queue;
    int waits;                                      /* it says when a picture is on the screen (VK_KHR_present_wait) */
    int windows;                                    /* it can show pictures in a window (VK_KHR_swapchain) */
} GxDevice;
extern GxDevice g_vk;
void gx_vk_close(void);
int gx_vk_open(void);                               /* 1 or 0 */
void gx_vk_lock(void);                              /* the queue */
void gx_vk_unlock(void);
void gx_vk_submit(VkCommandBuffer cb, VkSemaphore wait, VkSemaphore signal, VkFence fence);

/* One picture's 3D: the triangles as the game made them, copied, so that it can be drawn again and again. */
typedef struct GxScene GxScene;
GxScene *gx_scene_new(void);
int gx_scene_load(GxScene *s, uint32_t frame);      /* from a PortGpuFrame in the game's memory; 0: can't be drawn */

/* small things the rest needs as well */
typedef struct { VkImage img; VkDeviceMemory mem; VkImageView view; } GxImage;
typedef struct { VkBuffer buf; VkDeviceMemory mem; void *at; VkDeviceSize size; } GxBuffer;
int gx_image(GxImage *i, uint32_t w, uint32_t h, uint32_t mips, VkFormat f, VkSampleCountFlagBits s, VkImageUsageFlags u, VkImageAspectFlags a);
void gx_image_free(GxImage *i);
int gx_buffer(GxBuffer *b, VkDeviceSize size, VkBufferUsageFlags u);
void gx_to_host(VkCommandBuffer cb);                 /* the last thing before the end: what was copied into a buffer is for the processor */
const void *gx_buffer_read(const GxBuffer *b);      /* and when the chip is through with it: where it is */
void gx_buffer_free(GxBuffer *b);
VkShaderModule gx_shader(const uint32_t *code, size_t size);
void gx_barrier(VkCommandBuffer cb, VkImage img, VkImageAspectFlags a, VkImageLayout from, VkImageLayout to);

/* What a scene is drawn into: `picture`, alpha 0 where the 3D drew nothing, ready to be read by a shader afterwards */
typedef struct { uint32_t w, h; VkSampleCountFlagBits samples; GxImage picture, soft, depth; VkFramebuffer fb; } GxTarget;
void gx_target(GxTarget *t, uint32_t w, uint32_t h, int soft);      /* makes it, or makes it anew if it is another one; nothing may use it then */
void gx_scene_draw(GxScene *s, VkCommandBuffer cb, const GxTarget *t);

/* the picture as the DS shows it, at the game's size: 0xAARRGGBB rows, alpha 0 where the 3D drew nothing */
const uint32_t *gx_scene_read(GxScene *s, int *w, int *h);
int gx_scene_stride(const GxScene *s);              /* of the game's framebuffer, in pixels */
void gx_scene_size(const GxScene *s, int *w, int *h);
uint32_t gx_scene_clear(const GxScene *s);          /* 0xRRGGBB: what shows where nothing is drawn */
void gx_read(VkImage img, VkImageLayout is, uint32_t w, uint32_t h, uint32_t *to);        /* a finished BGRA picture; waits */
#endif
