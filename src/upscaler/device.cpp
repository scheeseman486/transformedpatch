#include "device.h"
#include "trace.h"

#include <stdio.h>
#include <string.h>

#include <vector>

namespace {

bool has(const std::vector<VkExtensionProperties>& all, const char* name) {
    for (const auto& e : all)
        if (!strcmp(e.extensionName, name)) return true;
    return false;
}

bool fail(char* why, const char* what, int r = 0) {
    r ? snprintf(why, 256, "%s (%d)", what, r) : snprintf(why, 256, "%s", what);
    return false;
}

} // namespace

bool openDevice(vk::Device& d, Vendor* v, helper::Shared& s, Vendor* also) {
    char* const why = s.message;
    bool any = true; // no card named: take a proper one
    for (const uint8_t b : s.card) any = any && !b;
    d.get = vk::loader();
    if (!d.get) return fail(why, "Vulkan isn't installed");
    trace::system(s, d.get);
#define GLOBAL(n) const auto n = reinterpret_cast<PFN_##n>(d.get(nullptr, #n))
#define INSTANCE(n) const auto n = reinterpret_cast<PFN_##n>(d.get(d.instance, #n))
    GLOBAL(vkCreateInstance);
    GLOBAL(vkEnumerateInstanceExtensionProperties);

    uint32_t n = 0;
    vkEnumerateInstanceExtensionProperties(nullptr, &n, nullptr);
    std::vector<VkExtensionProperties> there(n);
    vkEnumerateInstanceExtensionProperties(nullptr, &n, there.data());
    const char* const* names = nullptr;
    std::vector<const char*> use;
    for (Vendor* const one : {v, also}) {
        n = one ? one->extensions(s, VK_NULL_HANDLE, VK_NULL_HANDLE, &names) : 0;
        for (uint32_t i = 0; i < n; i++)
            if (has(there, names[i])) use.push_back(names[i]);
    }
    const VkApplicationInfo app = {VK_STRUCTURE_TYPE_APPLICATION_INFO, nullptr, "Transformed Patch", 1, "Transformed Patch", 1, VK_API_VERSION_1_3};
    const VkInstanceCreateInfo ic = {VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, nullptr, 0, &app, 0, nullptr, uint32_t(use.size()), use.data()};
    if (const VkResult r = vkCreateInstance(&ic, nullptr, &d.instance)) return fail(why, "Vulkan doesn't start", r);

    INSTANCE(vkEnumeratePhysicalDevices);
    INSTANCE(vkGetPhysicalDeviceProperties2);
    INSTANCE(vkGetPhysicalDeviceFeatures2);
    INSTANCE(vkGetPhysicalDeviceQueueFamilyProperties);
    INSTANCE(vkEnumerateDeviceExtensionProperties);
    INSTANCE(vkCreateDevice);
    n = 0;
    vkEnumeratePhysicalDevices(d.instance, &n, nullptr);
    std::vector<VkPhysicalDevice> cards(n);
    vkEnumeratePhysicalDevices(d.instance, &n, cards.data());
    uint32_t version = 0;
    for (const VkPhysicalDevice c : cards) {
        VkPhysicalDeviceDriverProperties driver = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES};
        VkPhysicalDeviceIDProperties id = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ID_PROPERTIES, &driver};
        VkPhysicalDeviceProperties2 p = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &id};
        vkGetPhysicalDeviceProperties2(c, &p);
        const bool ours = !d.physical && (any ? p.properties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU : !memcmp(id.deviceUUID, s.card, sizeof id.deviceUUID));
        const uint32_t v = p.properties.driverVersion, api = p.properties.apiVersion;
        say("%s: %s, %04x:%04x, driver %s %s (%u.%u.%u), Vulkan %u.%u.%u", ours ? "card" : "another card", p.properties.deviceName, p.properties.vendorID, p.properties.deviceID,
            driver.driverName, driver.driverInfo, v >> 22, v >> 12 & 0x3ff, v & 0xfff, VK_API_VERSION_MAJOR(api), VK_API_VERSION_MINOR(api), VK_API_VERSION_PATCH(api));
        if (!ours) continue;
        d.physical = c;
        version = api;
    }
    if (!d.physical) return fail(why, "the game's graphics card isn't there");
    if (version < VK_API_VERSION_1_2) return fail(why, "the graphics driver is too old: it needs Vulkan 1.2");

    n = 0;
    vkGetPhysicalDeviceQueueFamilyProperties(d.physical, &n, nullptr);
    std::vector<VkQueueFamilyProperties> families(n);
    vkGetPhysicalDeviceQueueFamilyProperties(d.physical, &n, families.data());
    d.family = ~0u;
    for (uint32_t i = 0; i < n && d.family == ~0u; i++)
        if (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT && families[i].queueFlags & VK_QUEUE_COMPUTE_BIT) d.family = i;
    if (d.family == ~0u) return fail(why, "no suitable queue");

    n = 0;
    vkEnumerateDeviceExtensionProperties(d.physical, nullptr, &n, nullptr);
    there.resize(n);
    vkEnumerateDeviceExtensionProperties(d.physical, nullptr, &n, there.data());
    if (s.vendor == helper::Vendor::Fsr) trace::missing(d, there.data(), n);
    use = {VK_KHR_EXTERNAL_MEMORY_WIN32_EXTENSION_NAME, VK_KHR_EXTERNAL_SEMAPHORE_WIN32_EXTENSION_NAME};
    for (const char* e : use)
        if (!has(there, e)) return fail(why, "the graphics driver can't share pictures between programs");
    const auto add = [&](const char* e) {
        for (const char* u : use)
            if (!strcmp(u, e)) return;
        if (has(there, e)) use.push_back(e);
        else say("not there: %s", e);
    };
    for (Vendor* const one : {v, also}) {
        n = one ? one->extensions(s, d.instance, d.physical, &names) : 0;
        for (uint32_t i = 0; i < n; i++) add(names[i]);
    }

    // Everything the card can do, as the vendors don't say what they need of it. Checked access to buffers only costs time.
    VkPhysicalDeviceVulkan13Features f3 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceVulkan12Features f2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, version >= VK_API_VERSION_1_3 ? &f3 : nullptr};
    VkPhysicalDeviceVulkan11Features f1 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &f2};
    VkPhysicalDeviceFeatures2 f = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f1};
    vkGetPhysicalDeviceFeatures2(d.physical, &f);
    f.features.robustBufferAccess = f1.protectedMemory = f2.bufferDeviceAddressCaptureReplay = f2.bufferDeviceAddressMultiDevice = f3.robustImageAccess = 0;
    if (!f2.timelineSemaphore) return fail(why, "the graphics driver is too old: it has no timeline semaphores");
    const float priority = 1;
    const VkDeviceQueueCreateInfo q = {VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO, nullptr, 0, d.family, 1, &priority};
    const VkDeviceCreateInfo dc = {VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f, 0, 1, &q, 0, nullptr, uint32_t(use.size()), use.data(), nullptr};
    if (const VkResult r = vkCreateDevice(d.physical, &dc, nullptr, &d.device)) return fail(why, "the graphics card doesn't open", r);
    if (!d.load()) return fail(why, "the graphics driver lacks a function");
    reinterpret_cast<PFN_vkGetDeviceQueue>(d.vkGetDeviceProcAddr(d.device, "vkGetDeviceQueue"))(d.device, d.family, 0, &d.queue);
    return true;
}

void closeDevice(vk::Device& d) {
    if (d.device) reinterpret_cast<PFN_vkDestroyDevice>(d.vkGetDeviceProcAddr(d.device, "vkDestroyDevice"))(d.device, nullptr);
    if (d.instance) reinterpret_cast<PFN_vkDestroyInstance>(d.get(d.instance, "vkDestroyInstance"))(d.instance, nullptr);
    d = {};
}
