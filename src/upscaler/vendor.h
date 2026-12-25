#pragma once
// One upscaler. Everything it needs comes in through here, so that the rest doesn't know which one it is.
#include "link.h"
#include "vk.h"

struct Pictures { // all but `result` ready for reading, `result` for writing (in the general layout)
    const vk::Image *colour, *depth, *motion, *exposure, *result, *screen, *between, *was, *bare;
};

struct Vendor {
    virtual ~Vendor() = default;
    // What Vulkan has to offer for it, before there is a device. `physical` is null for the instance's.
    virtual uint32_t extensions(const helper::Shared&, VkInstance, VkPhysicalDevice, const char* const** names) { return *names = nullptr, 0; }
    virtual bool start(vk::Device& d, helper::Shared& s) = 0; // false: s.message says why
    // Before the first job: makes what takes long. `job` holds only sizes, and `c` isn't waited for by anything else.
    virtual void prepare(VkCommandBuffer, const helper::Job&, const Pictures&, bool /*upscales*/, bool /*generates*/) {}
    virtual bool upscale(VkCommandBuffer c, const helper::Job& job, const Pictures& p) = 0;
    virtual bool generate(VkCommandBuffer, const helper::Job&, const Pictures&) { return false; }
    virtual void stop() = 0; // the graphics card is idle
};

void say(const char* format, ...); // to the log
Vendor* makeFsr();
Vendor* makeDlss();
