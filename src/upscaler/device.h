#pragma once
#include "vendor.h"
#include "vk.h"

// Opens the graphics card named in `s` (all zeros: the first real one) with all it can do and what `v` and `also` ask for.
// On failure s.message says what is missing.
bool openDevice(vk::Device& d, Vendor* v, helper::Shared& s, Vendor* also = nullptr);
void closeDevice(vk::Device& d);
