#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

// AMD's tuning values for the FSR Ray Regeneration denoiser, FfxApiConfigureDenoiserKey in ffx_denoiser.h. Unset ones
// stay at AMD's defaults, which are read from the denoiser once it runs
namespace FsrRayRegenerationTuning
{
struct Setting
{
    uint64_t key;        // FfxApiConfigureDenoiserKey
    const char* iniName; // Under [Upscalers]
    const char* label;
    const char* tooltip; // AMD's description
};

inline constexpr Setting kSettings[] = {
    { 1, "FsrRRNormalStrength", "Normal strength", "Strength of the cross bilateral normal term." },
    { 2, "FsrRRStabilityBias", "Stability bias",
      "Bias of the temporal accumulation, toward more stable but less responsive." },
    { 3, "FsrRRMaxRadiance", "Max radiance", "Maximum radiance value." },
    { 4, "FsrRRRadianceClip", "Radiance clip", "Standard deviation K value used for radiance clipping." },
    { 5, "FsrRRKernelRelaxation", "Kernel relaxation", "Gaussian kernel relaxation factor." },
    { 6, "FsrRRDisocclusionThreshold", "Disocclusion threshold",
      "Disocclusion threshold used for depth comparisons during temporal reprojection." },
};

inline constexpr size_t kCount = sizeof(kSettings) / sizeof(kSettings[0]);

// AMD's defaults for the menu, read once a denoiser context exists. Written before DefaultsKnown is set
inline std::array<float, kCount> Defaults {};
inline std::atomic<bool> DefaultsKnown = false;
} // namespace FsrRayRegenerationTuning
