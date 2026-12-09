#pragma once

#include <cstddef>
#include <cstdint>

// Debug views of FSR Ray Regeneration, picked with FsrRRDebugView. A view shows a step of the input conversion or of the
// denoiser in place of the image. The flags are the ones the conversion and composition shaders read, the matching
// FSRDPreprocessor_Dx12 flags are checked against them in FSRDPreprocessor_Dx12.cpp
namespace FsrRayRegenerationDebug
{
enum class Stage : uint8_t
{
    None,        // Off
    Conversion,  // A step of the input conversion, the denoiser is skipped
    Composition, // A step after the denoiser, the denoiser runs
};

struct View
{
    const char* name;
    Stage stage;
    uint32_t flag;
};

namespace detail
{
inline constexpr uint32_t kDebug = 1u << 16;

// The shaders keep the view in the bits above the debug bit
constexpr uint32_t Mode(uint32_t index) { return (index << 17) | kDebug; }
} // namespace detail

// Index 0 is off, the rest is what the overlay and FsrRRDebugView in the ini list
inline constexpr View kViews[] = {
    { "Off", Stage::None, 0 },

    // Input conversion
    { "Converted: lighting", Stage::Conversion, detail::kDebug },
    { "Converted: linear depth", Stage::Conversion, detail::Mode(8) },
    { "Converted: motion vectors", Stage::Conversion, detail::Mode(9) },
    { "Converted: depth delta", Stage::Conversion, detail::Mode(13) },
    { "Converted: normals", Stage::Conversion, detail::Mode(10) },
    { "Converted: specular albedo", Stage::Conversion, detail::Mode(11) },
    { "Converted: diffuse albedo", Stage::Conversion, detail::Mode(12) },
    { "Game input: normals", Stage::Conversion, detail::Mode(3) },
    { "Game input: roughness", Stage::Conversion, detail::Mode(4) },
    { "Game input: motion vectors", Stage::Conversion, detail::Mode(2) },
    { "Game input: specular hit distance", Stage::Conversion, detail::Mode(1) },
    { "Game input: diffuse albedo", Stage::Conversion, detail::Mode(5) },
    { "Game input: specular albedo", Stage::Conversion, detail::Mode(6) },
    { "Normalized depth", Stage::Conversion, detail::Mode(14) },
    { "Albedo overshoot", Stage::Conversion, detail::Mode(15) },
    { "Floor variance", Stage::Conversion, detail::Mode(16) },
    { "Floor color", Stage::Conversion, detail::Mode(17) },

    // Denoiser output
    { "Denoised: lighting", Stage::Composition, detail::Mode(3) },
    { "Denoised: specular color", Stage::Composition, detail::Mode(4) },
    { "Denoised: diffuse color", Stage::Composition, detail::Mode(5) },
    { "Denoised: skipped signal", Stage::Composition, detail::Mode(2) },
    { "Denoised: correlation with raw color", Stage::Composition, detail::Mode(1) },
};

inline constexpr size_t kViewCount = sizeof(kViews) / sizeof(kViews[0]);

// A value out of range, like a stale ini one, is off
inline const View& Get(int index)
{
    return (index > 0 && static_cast<size_t>(index) < kViewCount) ? kViews[index] : kViews[0];
}
} // namespace FsrRayRegenerationDebug
