#pragma once
// The little of Vulkan that the helper and the fix share: function pointers, pictures both processes can use, barriers.
#ifndef VK_USE_PLATFORM_WIN32_KHR
#define VK_USE_PLATFORM_WIN32_KHR
#endif
#ifndef VK_NO_PROTOTYPES
#define VK_NO_PROTOTYPES
#endif
#include <stdint.h>
#include <windows.h>

#include <vulkan/vulkan.h>

#define TP_VK_INSTANCE(X) \
    X(vkGetPhysicalDeviceMemoryProperties) X(vkGetPhysicalDeviceProperties2) X(vkGetDeviceProcAddr)
#define TP_VK_DEVICE(X) \
    X(vkCreateImage) X(vkDestroyImage) X(vkGetImageMemoryRequirements) X(vkAllocateMemory) X(vkFreeMemory) X(vkBindImageMemory) \
    X(vkCreateImageView) X(vkDestroyImageView) X(vkGetMemoryWin32HandleKHR) X(vkCreateSemaphore) X(vkDestroySemaphore) \
    X(vkGetSemaphoreWin32HandleKHR) X(vkImportSemaphoreWin32HandleKHR) X(vkWaitSemaphores) X(vkSignalSemaphore) \
    X(vkGetSemaphoreCounterValue) X(vkCreateCommandPool) X(vkDestroyCommandPool) X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) \
    X(vkEndCommandBuffer) X(vkResetCommandBuffer) X(vkCmdPipelineBarrier) X(vkCmdCopyImage) X(vkCmdBlitImage) X(vkCmdClearColorImage) \
    X(vkCmdCopyBufferToImage) X(vkCmdCopyImageToBuffer) X(vkCreateBuffer) X(vkDestroyBuffer) X(vkGetBufferMemoryRequirements) \
    X(vkBindBufferMemory) X(vkMapMemory) X(vkQueueSubmit) X(vkQueueWaitIdle) X(vkDeviceWaitIdle) X(vkCreateQueryPool) X(vkDestroyQueryPool) \
    X(vkCmdResetQueryPool) X(vkCmdWriteTimestamp) X(vkGetQueryPoolResults)

namespace vk {

struct Image {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView view = VK_NULL_HANDLE;
    VkImageCreateInfo info = {};
    VkImageLayout layout = VK_IMAGE_LAYOUT_UNDEFINED; // as of the last recorded barrier
};

// Changes of layout to be made together.
struct Barriers {
    VkImageMemoryBarrier list[16];
    uint32_t count = 0;
    void add(VkImage i, VkImageLayout from, VkImageLayout to, uint32_t fromFamily = VK_QUEUE_FAMILY_IGNORED, uint32_t toFamily = VK_QUEUE_FAMILY_IGNORED);
    void add(Image& i, VkImageLayout to, uint32_t fromFamily = VK_QUEUE_FAMILY_IGNORED, uint32_t toFamily = VK_QUEUE_FAMILY_IGNORED);
};

enum class Share { No, Export, Import }; // Export: makes the handle. Import: uses it

struct Device {
    VkInstance instance = VK_NULL_HANDLE;
    VkPhysicalDevice physical = VK_NULL_HANDLE;
    VkDevice device = VK_NULL_HANDLE;
    VkQueue queue = VK_NULL_HANDLE;
    uint32_t family = 0;
    PFN_vkGetInstanceProcAddr get = nullptr;
#define X(n) PFN_##n n = nullptr;
    TP_VK_INSTANCE(X) TP_VK_DEVICE(X)
#undef X

    bool load(); // the functions, once the handles above are there. False if one is missing
    uint32_t memoryType(uint32_t allowed, VkMemoryPropertyFlags want) const; // ~0u: none

    VkResult make(Image& i, VkFormat format, uint32_t w, uint32_t h, VkImageUsageFlags usage, Share share = Share::No, HANDLE* handle = nullptr);
    void free(Image& i);
    VkResult timeline(VkSemaphore* s, Share share = Share::No, HANDLE* handle = nullptr);

    // `from`/`to`: queue families, for handing a picture to the other process (VK_QUEUE_FAMILY_EXTERNAL) and taking it back.
    void barrier(VkCommandBuffer c, Image& i, VkImageLayout to, uint32_t fromFamily = VK_QUEUE_FAMILY_IGNORED, uint32_t toFamily = VK_QUEUE_FAMILY_IGNORED) const;
    // Several at once: the card empties itself for every call, however many pictures are in it.
    void barriers(VkCommandBuffer c, const Barriers& b) const;
    // Runs after `wait` is reached and then signals `done`; either may be 0.
    VkResult submit(VkCommandBuffer c, VkSemaphore s, uint64_t wait, uint64_t done) const;
};

PFN_vkGetInstanceProcAddr loader(); // null without Vulkan

} // namespace vk
