#pragma once
// For the log: what AMD's library asks of Vulkan, and how far a job has come on the graphics card when it doesn't end.
// The card notes the time after every step of a job. A thread of its own looks at a job that takes long, and says which
// steps are done, as the fix ends a stuck helper after four seconds.
#include "link.h"
#include "vk.h"

namespace trace {

constexpr int kJobs = 4; // at a time, like the helper's own

void system(const helper::Shared& s, PFN_vkGetInstanceProcAddr get); // Windows, compatibility settings, Vulkan's layers
void others(const wchar_t* folder); // programs' files in this process that are neither Windows' nor ours, such as overlays
void missing(vk::Device& d, const VkExtensionProperties* there, uint32_t count); // extensions AMD's sample uses that this doesn't

void start(vk::Device& d, VkSemaphore order);
PFN_vkGetDeviceProcAddr calls(vk::Device& d); // the way to Vulkan for the vendor, with what it does noted
void made(const char* what);                  // says what it did since the last time

// Around one job's commands. `step` is called by itself after each of the vendor's.
void begin(uint64_t job, VkCommandBuffer c); // the slot's last job is known to be done
void step(VkCommandBuffer c, const char* name);
void handed(uint64_t job);

} // namespace trace
