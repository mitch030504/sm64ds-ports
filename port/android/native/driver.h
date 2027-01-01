/* port/android/native/driver.h -- Vulkan, whose functions are pointers here: they are the phone's own until driver_open() puts those of a driver the player chose in their place.
   A function that is missing in the list does not compile. */
#ifndef DRIVER_H
#define DRIVER_H
#ifndef DRIVER_C
#define VK_NO_PROTOTYPES
#endif
#include <vulkan/vulkan.h>
#ifdef __ANDROID__
#include <vulkan/vulkan_android.h>
#define VK_ANDROID(X) X(vkCreateAndroidSurfaceKHR)
#elif defined __APPLE__
#include <vulkan/vulkan_metal.h>
#define VK_ANDROID(X) X(vkCreateMetalSurfaceEXT)
#else
#define VK_ANDROID(X) X(vkEnumerateInstanceExtensionProperties) X(vkGetDeviceProcAddr) X(vkGetPhysicalDeviceFeatures2)
#endif
#define VK_ALL(X) VK_ANDROID(X) \
    X(vkAcquireNextImageKHR) X(vkAllocateCommandBuffers) X(vkAllocateDescriptorSets) X(vkAllocateMemory) X(vkBeginCommandBuffer) X(vkBindBufferMemory) X(vkBindImageMemory) \
    X(vkCmdBeginRenderPass) X(vkCmdBindDescriptorSets) X(vkCmdBindPipeline) X(vkCmdBindVertexBuffers) X(vkCmdBlitImage) X(vkCreateQueryPool) X(vkGetQueryPoolResults) X(vkCmdResetQueryPool) X(vkCmdWriteTimestamp) X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) X(vkCmdDraw) \
    X(vkCmdEndRenderPass) X(vkCmdPipelineBarrier) X(vkCmdPushConstants) X(vkCmdSetScissor) X(vkCmdSetStencilReference) X(vkCmdSetViewport) X(vkCreateBuffer) X(vkCreateCommandPool) \
    X(vkCreateDescriptorPool) X(vkCreateDescriptorSetLayout) X(vkCreateDevice) X(vkCreateFence) X(vkCreateFramebuffer) X(vkCreateGraphicsPipelines) X(vkCreateImage) X(vkCreateImageView) \
    X(vkCreateInstance) X(vkCreatePipelineCache) X(vkCreatePipelineLayout) X(vkCreateRenderPass) X(vkCreateSampler) X(vkCreateSemaphore) X(vkCreateShaderModule) X(vkCreateSwapchainKHR) \
    X(vkDestroyBuffer) X(vkDestroyCommandPool) X(vkDestroyDevice) X(vkDestroyInstance) X(vkDestroyPipelineCache) X(vkDestroyDescriptorPool) X(vkDestroyFramebuffer) X(vkDestroyImage) X(vkDestroyImageView) X(vkDestroyPipeline) X(vkDestroyRenderPass) X(vkDestroySemaphore) X(vkDestroySurfaceKHR) \
    X(vkDestroySwapchainKHR) X(vkDeviceWaitIdle) X(vkEndCommandBuffer) X(vkEnumerateDeviceExtensionProperties) X(vkEnumeratePhysicalDevices) X(vkFreeMemory) X(vkGetBufferMemoryRequirements) \
    X(vkGetDeviceQueue) X(vkGetFenceStatus) X(vkGetImageMemoryRequirements) X(vkGetPhysicalDeviceFeatures) X(vkGetPhysicalDeviceFormatProperties) X(vkGetPhysicalDeviceMemoryProperties) \
    X(vkGetPhysicalDeviceProperties) X(vkGetPhysicalDeviceProperties2) X(vkGetPhysicalDeviceQueueFamilyProperties) X(vkGetPhysicalDeviceSurfaceCapabilitiesKHR) X(vkGetPhysicalDeviceSurfaceFormatsKHR) \
    X(vkGetPhysicalDeviceSurfaceSupportKHR) X(vkGetPipelineCacheData) X(vkGetSwapchainImagesKHR) X(vkInvalidateMappedMemoryRanges) X(vkMapMemory) X(vkQueuePresentKHR) X(vkQueueSubmit) X(vkResetCommandBuffer) X(vkResetFences) \
    X(vkUpdateDescriptorSets) X(vkWaitForFences)
#ifndef DRIVER_C
#ifdef __APPLE__                    /* where C's names have a _ in front */
#define X(f) extern PFN_##f f __asm__("_p_" #f);
#else
#define X(f) extern PFN_##f f __asm__("p_" #f);
#endif
VK_ALL(X)
#undef X
#endif

void driver_open(void);             /* before anything of Vulkan is called */
const char *driver_is(void);        /* for the log, once the chip was asked for */
void driver_shown(void);            /* a picture is on the screen */
void driver_clean(void);            /* an orderly shutdown: even a short session has not crashed */
void driver_tell(void);             /* the player, if the chosen driver was switched off. From the game's thread: app.c holds its lock while it gives the first window */
#endif
