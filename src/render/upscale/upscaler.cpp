// SPDX-License-Identifier: GPL-3.0-or-later
// render/upscale/upscaler.cpp - see upscaler.h
#include "render/upscale/upscaler.h"

#include "render/gpu.h"

namespace reborn::upscale {

const char* Name(Kind kind) {
    switch (kind) {
    case Kind::Fsr3: return "FSR 3";
    case Kind::Dlss: return "DLSS";
    case Kind::Xess: return "XeSS";
    default: return "TAA";
    }
}

bool Available(Kind kind) {
    if (gpu::ActiveApi() != gpu::Api::Vulkan) return false;
    switch (kind) {
    case Kind::Fsr3: return Fsr3Available();
    case Kind::Xess: return XessAvailable();
    case Kind::Dlss: return DlssAvailable();
    default: return false;
    }
}

std::unique_ptr<Upscaler> Create(Kind kind) {
    if (!Available(kind)) return nullptr;
    switch (kind) {
    case Kind::Fsr3: return CreateFsr3();
    case Kind::Xess: return CreateXess();
    case Kind::Dlss: return CreateDlss();
    default: return nullptr;
    }
}

}  // namespace reborn::upscale
