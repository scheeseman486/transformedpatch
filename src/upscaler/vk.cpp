#include "vk.h"

namespace vk {

PFN_vkGetInstanceProcAddr loader() {
    const HMODULE m = LoadLibraryW(L"vulkan-1.dll");
    return m ? reinterpret_cast<PFN_vkGetInstanceProcAddr>(reinterpret_cast<void*>(GetProcAddress(m, "vkGetInstanceProcAddr"))) : nullptr;
}

bool Device::load() {
    if (!get) get = loader();
    if (!get || !instance || !device) return false;
    bool ok = true;
#define X(n) ok = (n = reinterpret_cast<PFN_##n>(get(instance, #n))) && ok;
    TP_VK_INSTANCE(X)
#undef X
    if (!ok) return false;
#define X(n) ok = (n = reinterpret_cast<PFN_##n>(vkGetDeviceProcAddr(device, #n))) && ok;
    TP_VK_DEVICE(X)
#undef X
    return ok;
}

uint32_t Device::memoryType(uint32_t allowed, VkMemoryPropertyFlags want) const {
    VkPhysicalDeviceMemoryProperties m;
    vkGetPhysicalDeviceMemoryProperties(physical, &m);
    for (uint32_t i = 0; i < m.memoryTypeCount; i++)
        if (allowed >> i & 1 && (m.memoryTypes[i].propertyFlags & want) == want) return i;
    return ~0u;
}

VkResult Device::make(Image& i, VkFormat format, uint32_t w, uint32_t h, VkImageUsageFlags usage, Share share, HANDLE* handle) {
    free(i);
    constexpr auto kKind = VK_EXTERNAL_MEMORY_HANDLE_TYPE_OPAQUE_WIN32_BIT;
    const VkExternalMemoryImageCreateInfo external = {VK_STRUCTURE_TYPE_EXTERNAL_MEMORY_IMAGE_CREATE_INFO, nullptr, kKind};
    i.info = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, share == Share::No ? nullptr : &external, 0, VK_IMAGE_TYPE_2D, format, {w, h, 1}, 1, 1,
              VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_TILING_OPTIMAL, usage, VK_SHARING_MODE_EXCLUSIVE, 0, nullptr, VK_IMAGE_LAYOUT_UNDEFINED};
    VkResult r = vkCreateImage(device, &i.info, nullptr, &i.image);
    i.info.pNext = nullptr;
    if (r) return r;
    VkMemoryRequirements need;
    vkGetImageMemoryRequirements(device, i.image, &need);
    const VkMemoryDedicatedAllocateInfo own = {VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO, nullptr, i.image, VK_NULL_HANDLE};
    const VkExportMemoryAllocateInfo give = {VK_STRUCTURE_TYPE_EXPORT_MEMORY_ALLOCATE_INFO, &own, kKind};
    const VkImportMemoryWin32HandleInfoKHR take = {VK_STRUCTURE_TYPE_IMPORT_MEMORY_WIN32_HANDLE_INFO_KHR, &own, kKind, handle ? *handle : nullptr, nullptr};
    const void* const how = share == Share::Export ? static_cast<const void*>(&give) : share == Share::Import ? static_cast<const void*>(&take) : &own;
    const VkMemoryAllocateInfo a = {VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, how, need.size, memoryType(need.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT)};
    if (a.memoryTypeIndex == ~0u) r = VK_ERROR_FEATURE_NOT_PRESENT;
    if (!r) r = vkAllocateMemory(device, &a, nullptr, &i.memory);
    if (!r) r = vkBindImageMemory(device, i.image, i.memory, 0);
    if (!r && share == Share::Export) {
        const VkMemoryGetWin32HandleInfoKHR g = {VK_STRUCTURE_TYPE_MEMORY_GET_WIN32_HANDLE_INFO_KHR, nullptr, i.memory, kKind};
        r = vkGetMemoryWin32HandleKHR(device, &g, handle);
    }
    if (!r && usage & (VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_STORAGE_BIT)) {
        const VkImageViewCreateInfo v = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, nullptr, 0, i.image, VK_IMAGE_VIEW_TYPE_2D, format, {}, {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        r = vkCreateImageView(device, &v, nullptr, &i.view);
    }
    if (r) free(i);
    return r;
}

void Device::free(Image& i) {
    if (i.view) vkDestroyImageView(device, i.view, nullptr);
    if (i.image) vkDestroyImage(device, i.image, nullptr);
    if (i.memory) vkFreeMemory(device, i.memory, nullptr);
    i = {};
}

VkResult Device::timeline(VkSemaphore* s, Share share, HANDLE* handle) {
    constexpr auto kKind = VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_WIN32_BIT;
    const VkExportSemaphoreCreateInfo give = {VK_STRUCTURE_TYPE_EXPORT_SEMAPHORE_CREATE_INFO, nullptr, kKind};
    const VkSemaphoreTypeCreateInfo type = {VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, share == Share::Export ? &give : nullptr, VK_SEMAPHORE_TYPE_TIMELINE, 0};
    const VkSemaphoreCreateInfo c = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &type, 0};
    VkResult r = vkCreateSemaphore(device, &c, nullptr, s);
    if (!r && share == Share::Export) {
        const VkSemaphoreGetWin32HandleInfoKHR g = {VK_STRUCTURE_TYPE_SEMAPHORE_GET_WIN32_HANDLE_INFO_KHR, nullptr, *s, kKind};
        r = vkGetSemaphoreWin32HandleKHR(device, &g, handle);
    }
    if (!r && share == Share::Import) {
        const VkImportSemaphoreWin32HandleInfoKHR g = {VK_STRUCTURE_TYPE_IMPORT_SEMAPHORE_WIN32_HANDLE_INFO_KHR, nullptr, *s, 0, kKind, *handle, nullptr};
        r = vkImportSemaphoreWin32HandleKHR(device, &g);
    }
    if (r && *s) {
        vkDestroySemaphore(device, *s, nullptr);
        *s = VK_NULL_HANDLE;
    }
    return r;
}

void Barriers::add(VkImage i, VkImageLayout from, VkImageLayout to, uint32_t fromFamily, uint32_t toFamily) {
    list[count++] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER, nullptr, VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT,
                     VK_ACCESS_MEMORY_READ_BIT | VK_ACCESS_MEMORY_WRITE_BIT, from, to, fromFamily, toFamily, i,
                     {VK_IMAGE_ASPECT_COLOR_BIT, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS}};
}

void Barriers::add(Image& i, VkImageLayout to, uint32_t fromFamily, uint32_t toFamily) {
    add(i.image, i.layout, to, fromFamily, toFamily);
    i.layout = to;
}

void Device::barriers(VkCommandBuffer c, const Barriers& b) const {
    if (b.count) vkCmdPipelineBarrier(c, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, VK_PIPELINE_STAGE_ALL_COMMANDS_BIT, 0, 0, nullptr, 0, nullptr, b.count, b.list);
}

void Device::barrier(VkCommandBuffer c, Image& i, VkImageLayout to, uint32_t fromFamily, uint32_t toFamily) const {
    Barriers b;
    b.add(i, to, fromFamily, toFamily);
    barriers(c, b);
}

VkResult Device::submit(VkCommandBuffer c, VkSemaphore s, uint64_t wait, uint64_t done) const {
    const VkTimelineSemaphoreSubmitInfo t = {VK_STRUCTURE_TYPE_TIMELINE_SEMAPHORE_SUBMIT_INFO, nullptr, wait ? 1u : 0u, &wait, done ? 1u : 0u, &done};
    const VkPipelineStageFlags at = VK_PIPELINE_STAGE_ALL_COMMANDS_BIT;
    const VkSubmitInfo i = {VK_STRUCTURE_TYPE_SUBMIT_INFO, &t, wait ? 1u : 0u, &s, &at, c ? 1u : 0u, &c, done ? 1u : 0u, &s};
    return vkQueueSubmit(queue, 1, &i, VK_NULL_HANDLE);
}

} // namespace vk
