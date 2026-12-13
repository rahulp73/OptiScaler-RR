#include "pch.h"
#include "FsrRayRegeneration_Dx12.h"

#include <proxies/FfxApi_Proxy.h>
#include <shaders/fsrd_preprocess/FSRDenoiserApi.h>
#include <upscalers/ffx/FsrRayRegenerationDebug.h>
#include <NVNGX_Parameter.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <format>
#include <string_view>
#include <vector>

using namespace DirectX;

namespace
{
ID3D12Resource* GetTexture(const NVSDK_NGX_Parameter& parameters, const char* key)
{
    ID3D12Resource* resource = nullptr;
    if (parameters.Get(key, &resource) != NVSDK_NGX_Result_Success)
        parameters.Get(key, reinterpret_cast<void**>(&resource));
    return resource;
}

bool GetMatrix(const NVSDK_NGX_Parameter& parameters, const char* key, XMFLOAT4X4& matrix)
{
    void* data = nullptr;
    if (parameters.Get(key, &data) != NVSDK_NGX_Result_Success || data == nullptr)
        return false;

    // NGX's column-major, column-vector layout matches DirectXMath's row-major, row-vector layout.
    std::memcpy(&matrix, data, sizeof(matrix));
    return std::ranges::all_of(matrix.m, [](const auto& row)
                               { return std::ranges::all_of(row, [](float value) { return std::isfinite(value); }); });
}

bool HasDenoiserInputOffsets(const NVSDK_NGX_Parameter& parameters)
{
    for (const char* key : { "DLSS.Input.DiffuseAlbedo.Subrect.Base.X", "DLSS.Input.DiffuseAlbedo.Subrect.Base.Y",
                             "DLSS.Input.SpecularAlbedo.Subrect.Base.X", "DLSS.Input.SpecularAlbedo.Subrect.Base.Y",
                             "DLSS.Input.Normals.Subrect.Base.X", "DLSS.Input.Normals.Subrect.Base.Y",
                             "DLSS.Input.Roughness.Subrect.Base.X", "DLSS.Input.Roughness.Subrect.Base.Y" })
    {
        unsigned int offset = 0;
        if (parameters.Get(key, &offset) == NVSDK_NGX_Result_Success && offset != 0)
            return true;
    }
    return false;
}

float ViewDepth(const XMMATRIX& inverseProjection, float depth, float fallback)
{
    const auto view = XMVector4Transform(XMVectorSet(0.0f, 0.0f, depth, 1.0f), inverseProjection);
    const auto w = XMVectorGetW(view);
    if (std::abs(w) <= 1e-6f)
        return fallback;

    const auto distance = std::abs(XMVectorGetZ(view) / w);
    return std::isfinite(distance) ? distance : fallback;
}

// Diagnostics for the log

const char* FormatName(DXGI_FORMAT format)
{
    switch (format)
    {
#define FSRR_FORMAT(name)                                                                                              \
    case DXGI_FORMAT_##name:                                                                                           \
        return #name;
        FSRR_FORMAT(R32G32B32A32_TYPELESS)
        FSRR_FORMAT(R32G32B32A32_FLOAT)
        FSRR_FORMAT(R16G16B16A16_TYPELESS)
        FSRR_FORMAT(R16G16B16A16_FLOAT)
        FSRR_FORMAT(R16G16B16A16_UNORM)
        FSRR_FORMAT(R16G16B16A16_SNORM)
        FSRR_FORMAT(R32G32_TYPELESS)
        FSRR_FORMAT(R32G32_FLOAT)
        FSRR_FORMAT(R32G8X24_TYPELESS)
        FSRR_FORMAT(D32_FLOAT_S8X24_UINT)
        FSRR_FORMAT(R10G10B10A2_TYPELESS)
        FSRR_FORMAT(R10G10B10A2_UNORM)
        FSRR_FORMAT(R11G11B10_FLOAT)
        FSRR_FORMAT(R8G8B8A8_TYPELESS)
        FSRR_FORMAT(R8G8B8A8_UNORM)
        FSRR_FORMAT(R8G8B8A8_UNORM_SRGB)
        FSRR_FORMAT(R8G8B8A8_SNORM)
        FSRR_FORMAT(R8G8B8A8_UINT)
        FSRR_FORMAT(R16G16_TYPELESS)
        FSRR_FORMAT(R16G16_FLOAT)
        FSRR_FORMAT(R16G16_UNORM)
        FSRR_FORMAT(R16G16_SNORM)
        FSRR_FORMAT(R32_TYPELESS)
        FSRR_FORMAT(D32_FLOAT)
        FSRR_FORMAT(R32_FLOAT)
        FSRR_FORMAT(R24G8_TYPELESS)
        FSRR_FORMAT(D24_UNORM_S8_UINT)
        FSRR_FORMAT(R8G8_TYPELESS)
        FSRR_FORMAT(R8G8_UNORM)
        FSRR_FORMAT(R16_TYPELESS)
        FSRR_FORMAT(R16_FLOAT)
        FSRR_FORMAT(R16_UNORM)
        FSRR_FORMAT(R8_TYPELESS)
        FSRR_FORMAT(R8_UNORM)
        FSRR_FORMAT(R8_UINT)
        FSRR_FORMAT(B8G8R8A8_UNORM)
        FSRR_FORMAT(R9G9B9E5_SHAREDEXP)
#undef FSRR_FORMAT
    default:
        return "other";
    }
}

// A parameter that holds something other than a texture mustn't take the game down with it
bool TryGetDesc(ID3D12Resource* resource, D3D12_RESOURCE_DESC& desc)
{
    __try
    {
        desc = resource->GetDesc();
        return true;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        return false;
    }
}

std::string DescribeTexture(ID3D12Resource* resource)
{
    if (resource == nullptr)
        return "MISSING";

    D3D12_RESOURCE_DESC desc {};
    if (!TryGetDesc(resource, desc))
        return "set, but not a texture";

    auto text = std::format("{}x{} {} ({})", desc.Width, desc.Height, FormatName(desc.Format),
                            static_cast<int>(desc.Format));

    if (desc.MipLevels > 1)
        text += std::format(", {} mips", desc.MipLevels);

    return text;
}

// The game's parameter names holding hint, to find an input it sends under another name than the one read here
std::string KeyCandidates(const std::vector<std::string>& keys, std::string_view hint)
{
    std::string found;

    for (const auto& key : keys)
    {
        std::string lower = key;
        std::ranges::transform(lower, lower.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });

        if (lower.find(hint) == std::string::npos)
            continue;

        if (!found.empty())
            found += ", ";

        found += key;
    }

    return found.empty() ? "none" : found;
}

std::string MatrixText(const XMFLOAT4X4& m)
{
    return std::format("[{:.4f} {:.4f} {:.4f} {:.4f} | {:.4f} {:.4f} {:.4f} {:.4f} | {:.4f} {:.4f} {:.4f} {:.4f} | "
                       "{:.4f} {:.4f} {:.4f} {:.4f}]",
                       m._11, m._12, m._13, m._14, m._21, m._22, m._23, m._24, m._31, m._32, m._33, m._34, m._41,
                       m._42, m._43, m._44);
}
} // namespace

FsrRayRegenerationDx12::~FsrRayRegenerationDx12()
{
    if (_context != nullptr && !State::Instance().isShuttingDown)
        FfxApiProxy::D3D12_DestroyContext(&_context, nullptr);
}

bool FsrRayRegenerationDx12::Init(ID3D12Device* device, uint32_t maxWidth, uint32_t maxHeight)
{
    if (device == nullptr || maxWidth == 0 || maxHeight == 0 || !FfxApiProxy::IsDenoiserReady(false))
        return false;

    ScopedSkipSpoofingGlobal skipSpoofing {};
    ffxCreateBackendDX12Desc backend {};
    backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_DX12;
    backend.device = device;

    FsrDenoiserApi::Create desc {};
    desc.header = { FsrDenoiserApi::CreateType, &backend.header };
    desc.version = FsrDenoiserApi::Version;
    desc.maxRenderSize = { maxWidth, maxHeight };
    desc.signalFlags = FsrDenoiserApi::IndirectSignals;

    auto result = FfxApiProxy::D3D12_CreateContext(&_context, &desc.header, nullptr);
    if (result != FFX_API_RETURN_OK)
    {
        LOG_WARN("FSR Ray Regeneration context creation failed: {}", FfxApiProxy::ReturnCodeToString(result));
        return false;
    }

    ReadTuningDefaults();

    _converter = std::make_unique<FSRDPreprocessor_Dx12>(device);
    if (!_converter->IsInit() || !_converter->SetMaxRenderSize(maxWidth, maxHeight))
        return false;

    _maxWidth = maxWidth;
    _maxHeight = maxHeight;
    LOG_INFO("FSR Ray Regeneration initialized for {}x{}", maxWidth, maxHeight);
    return true;
}

void FsrRayRegenerationDx12::ReadTuningDefaults()
{
    using namespace FsrRayRegenerationTuning;

    std::array<float, kCount> defaults {};
    std::string text;

    for (size_t i = 0; i < kCount; i++)
    {
        FsrDenoiserApi::QueryDefaultKeyValue query {};
        query.header.type = FsrDenoiserApi::QueryDefaultKeyValueType;
        query.key = kSettings[i].key;
        query.count = 1;
        query.data = &defaults[i];

        if (const auto result = FfxApiProxy::D3D12_Query(&_context, &query.header); result != FFX_API_RETURN_OK)
        {
            LOG_WARN("FSR Ray Regeneration can't read AMD's default {}: {}", kSettings[i].label,
                     FfxApiProxy::ReturnCodeToString(result));
            return;
        }

        // The context starts out with them
        _appliedTuning[i] = defaults[i];
        text += std::format("{}{} {:.4f}", text.empty() ? "" : ", ", kSettings[i].label, defaults[i]);
    }

    Defaults = defaults;
    DefaultsKnown = true;
    LOG_INFO("FSR Ray Regeneration AMD defaults: {}", text);
}

void FsrRayRegenerationDx12::ApplyTuning()
{
    using namespace FsrRayRegenerationTuning;

    const auto& cfg = *Config::Instance();

    for (size_t i = 0; i < kCount; i++)
    {
        // Unset goes back to AMD's default, which is only known once it could be read
        const auto& setting = cfg.FsrRRTuning[i];
        std::optional<float> wanted;

        if (setting.has_value())
            wanted = setting.value();
        else if (DefaultsKnown)
            wanted = Defaults[i];

        if (!wanted.has_value() || _appliedTuning[i] == wanted || _tuningRefused[i])
            continue;

        float value = wanted.value();
        FsrDenoiserApi::ConfigureKeyValue configure {};
        configure.header.type = FsrDenoiserApi::ConfigureKeyValueType;
        configure.key = kSettings[i].key;
        configure.count = 1;
        configure.data = &value;

        if (const auto result = FfxApiProxy::D3D12_Configure(&_context, &configure.header); result != FFX_API_RETURN_OK)
        {
            LOG_WARN("FSR Ray Regeneration refused {} {:.4f}: {}", kSettings[i].label, value,
                     FfxApiProxy::ReturnCodeToString(result));
            _tuningRefused[i] = true;
            continue;
        }

        LOG_INFO("FSR Ray Regeneration {} set to {:.4f}", kSettings[i].label, value);
        _appliedTuning[i] = wanted;
    }
}

// A single odd frame (a camera cut, a loading screen, a resize) shouldn't end the denoiser for the whole session
constexpr uint32_t kMaxSkippedFrames = 60;

FsrRayRegenerationDx12::Status FsrRayRegenerationDx12::Skip(const char* reason)
{
    _resetHistory = true;

    if (++_skippedFrames == 1)
        LOG_WARN("FSR Ray Regeneration is skipping a frame, {}", reason);

    if (_skippedFrames >= kMaxSkippedFrames)
    {
        LOG_WARN("FSR Ray Regeneration skipped {} frames in a row, giving up", _skippedFrames);
        return Status::Failed;
    }

    return Status::Skipped;
}

FsrRayRegenerationDx12::Status FsrRayRegenerationDx12::Fail(const char* reason)
{
    LOG_WARN("FSR Ray Regeneration failed, {}", reason);
    return Status::Failed;
}

void FsrRayRegenerationDx12::LogInputs(const NVSDK_NGX_Parameter& parameters,
                                       const FSRDPreprocessor_Dx12::InputResources& inputs, uint32_t width,
                                       uint32_t height)
{
    struct Input
    {
        const char* name;
        ID3D12Resource* resource;
        std::string_view hint; // Part of the parameter names that could hold it, listed when it's missing
    };

    const Input entries[] = {
        { "color", inputs.InColor, {} },
        { "depth", inputs.InDepth, {} },
        { "motion vectors", inputs.InMotionVectors, {} },
        { "normals", inputs.InNormals, "normal" },
        { "roughness", inputs.InRoughness, "rough" },
        { "specular hit distance", inputs.InSpecHitDist, "hit" },
        { "diffuse albedo", inputs.InDiffAlbedo, "albedo" },
        { "specular albedo", inputs.InSpecAlbedo, "albedo" },
        { "bias mask", inputs.InBiasMask, {} },
    };

    void* matrix = nullptr;
    const bool hasView = parameters.Get("WorldToViewMatrix", &matrix) == NVSDK_NGX_Result_Success && matrix != nullptr;
    matrix = nullptr;
    const bool hasProjection =
        parameters.Get("ViewToClipMatrix", &matrix) == NVSDK_NGX_Result_Success && matrix != nullptr;

    // Other DLSS-RR inputs the game may fill. They aren't used, but show what the game hands over in this mode, like a
    // hit distance that isn't in DLSSD.SpecularHitDistance
    static constexpr const char* kOtherInputs[] = {
        "RayTracingHitDistance",
        "DLSSD.SpecularRayDirectionHitDistance",
        "DLSSD.SpecularRayDirection",
        "DLSSD.DiffuseHitDistance",
        "DLSSD.DiffuseRayDirectionHitDistance",
        "DLSSD.DiffuseRayDirection",
        "GBuffer.SpecularMvec",
        "MotionVectorsReflection",
        "Position.ViewSpace",
        "DLSSD.ReflectedAlbedo",
        "DLSS.DisocclusionMask",
        "DLSSD.ResponsivityMask",
        "IsParticleMask",
        "TransparencyMask",
        "AnimatedTextureMask",
        "DLSSD.ColorBeforeParticles",
        "DLSSD.ColorBeforeTransparency",
        "DLSSD.Alpha",
        "DepthHighRes",
    };

    int denoiseMode = -1;
    const bool hasDenoiseMode = parameters.Get("DLSS.Denoise.Mode", &denoiseMode) == NVSDK_NGX_Result_Success;

    std::string described = std::format("{}x{} {} {} {}", width, height, hasView, hasProjection, denoiseMode);
    for (const auto& entry : entries)
        described += std::format("|{}", DescribeTexture(entry.resource));
    for (const char* name : kOtherInputs)
        described += std::format("|{}", DescribeTexture(GetTexture(parameters, name)));

    if (described == _loggedInputs)
        return;

    _loggedInputs = described;

    LOG_INFO("FSR Ray Regeneration inputs, render {}x{} (max {}x{}), view matrix {}, projection matrix {}", width,
             height, _maxWidth, _maxHeight, hasView ? "found" : "MISSING", hasProjection ? "found" : "MISSING");

    for (const auto& entry : entries)
        LOG_INFO("FSR Ray Regeneration input {}: {}", entry.name, DescribeTexture(entry.resource));

    for (const char* name : kOtherInputs)
        LOG_INFO("FSR Ray Regeneration other input {}: {}", name, DescribeTexture(GetTexture(parameters, name)));

    if (hasDenoiseMode)
        LOG_INFO("FSR Ray Regeneration DLSS.Denoise.Mode: {}", denoiseMode);

    // The game's own names, to find an input it sends under a name that isn't the one read here
    const auto* table = dynamic_cast<const NVNGX_Parameters*>(&parameters);
    if (table == nullptr)
    {
        LOG_INFO("FSR Ray Regeneration can't list the parameter names, the table isn't OptiScaler's");
        return;
    }

    auto keys = table->enumerate();
    std::ranges::sort(keys);

    for (const auto& entry : entries)
    {
        if (entry.resource == nullptr && !entry.hint.empty())
        {
            LOG_INFO("FSR Ray Regeneration input {} is missing, parameter names with '{}': {}", entry.name, entry.hint,
                     KeyCandidates(keys, entry.hint));
        }
    }

    if (!hasView || !hasProjection)
    {
        LOG_INFO("FSR Ray Regeneration matrix is missing, parameter names with 'matrix': {}",
                 KeyCandidates(keys, "matrix"));
    }

    constexpr size_t kPerLine = 8;
    for (size_t i = 0; i < keys.size(); i += kPerLine)
    {
        const size_t end = std::min(i + kPerLine, keys.size());
        std::string line;

        for (size_t j = i; j < end; j++)
        {
            if (!line.empty())
                line += ", ";

            line += keys[j];
        }

        LOG_INFO("FSR Ray Regeneration parameter names {}-{} of {}: {}", i + 1, end, keys.size(), line);
    }
}

FsrRayRegenerationDx12::Status FsrRayRegenerationDx12::Denoise(ID3D12GraphicsCommandList* commandList,
                                                               const NVSDK_NGX_Parameter& parameters,
                                                               const ffxDispatchDescUpscale& upscale,
                                                               bool depthInverted, ID3D12Resource*& output)
{
    output = nullptr;

    const auto [width, height] = upscale.renderSize;
    if (width == 0 || height == 0 || width > _maxWidth || height > _maxHeight)
        return Skip("the render size is outside what the denoiser was created for");

    if (HasDenoiserInputOffsets(parameters))
        return Fail("it can't process offset DLSS denoiser inputs");

    FSRDPreprocessor_Dx12::ConversionDesc conversion {};
    auto& inputs = conversion.Resources;
    inputs.InColor = static_cast<ID3D12Resource*>(upscale.color.resource);
    inputs.InDepth = static_cast<ID3D12Resource*>(upscale.depth.resource);
    inputs.InMotionVectors = static_cast<ID3D12Resource*>(upscale.motionVectors.resource);
    inputs.InNormals = GetTexture(parameters, NVSDK_NGX_Parameter_GBuffer_Normals);
    inputs.InRoughness = GetTexture(parameters, NVSDK_NGX_Parameter_GBuffer_Roughness);
    inputs.InSpecHitDist = GetTexture(parameters, "DLSSD.SpecularHitDistance");
    inputs.InDiffAlbedo = GetTexture(parameters, "DLSS.Input.DiffuseAlbedo");
    inputs.InSpecAlbedo = GetTexture(parameters, "DLSS.Input.SpecularAlbedo");
    inputs.InBiasMask = GetTexture(parameters, NVSDK_NGX_Parameter_DLSS_Input_Bias_Current_Color_Mask);

    LogInputs(parameters, inputs, width, height);

    if (inputs.InColor == nullptr || inputs.InDepth == nullptr || inputs.InMotionVectors == nullptr ||
        inputs.InNormals == nullptr || inputs.InDiffAlbedo == nullptr || inputs.InSpecAlbedo == nullptr)
    {
        return Skip("it needs the DLSS depth, motion, normal and albedo textures");
    }

    XMFLOAT4X4 view {};
    XMFLOAT4X4 projection {};
    if (!GetMatrix(parameters, "WorldToViewMatrix", view) || !GetMatrix(parameters, "ViewToClipMatrix", projection))
    {
        return Skip("it needs the DLSS view and projection matrices");
    }

    XMVECTOR viewDeterminant {};
    XMVECTOR projectionDeterminant {};
    const auto inverseView = XMMatrixInverse(&viewDeterminant, XMLoadFloat4x4(&view));
    const auto inverseProjection = XMMatrixInverse(&projectionDeterminant, XMLoadFloat4x4(&projection));
    const auto invertible = [](XMVECTOR determinant)
    {
        const auto value = XMVectorGetX(determinant);
        return std::isfinite(value) && std::abs(value) > 1e-12f;
    };
    if (!invertible(viewDeterminant) || !invertible(projectionDeterminant))
        return Skip("the view or projection matrix can't be inverted");

    XMFLOAT3 camera {};
    XMStoreFloat3(&camera, inverseView.r[3]);
    const bool reset = upscale.reset || _frameIndex == 0 || _resetHistory;
    const auto& cfg = *Config::Instance();
    conversion.NearPlane =
        ViewDepth(inverseProjection, depthInverted ? 1.0f : 0.0f, cfg.FsrCameraNear.value_or_default());
    conversion.FarPlane =
        ViewDepth(inverseProjection, depthInverted ? 0.0f : 1.0f, cfg.FsrCameraFar.value_or_default());
    if (conversion.FarPlane <= conversion.NearPlane)
        conversion.FarPlane = std::max(conversion.NearPlane + 1.0f, cfg.FsrCameraFar.value_or_default());

    XMStoreFloat4x4(&conversion.InvViewMatrix, inverseView);
    XMStoreFloat4x4(&conversion.InvProjMatrix, inverseProjection);
    conversion.PrevViewMatrix = reset ? view : _previousView;
    conversion.RenderSize = { static_cast<float>(width), static_cast<float>(height), 1.0f / width, 1.0f / height };
    conversion.FloorIsolation = std::max(0.0f, cfg.FsrRRFloorIsolation.value_or_default());
    conversion.HitDistRoughness = std::clamp(cfg.FsrRRHitDistRoughness.value_or_default(), 0.0f, 1.0f);
    conversion.Flags = static_cast<uint32_t>(FSRDPreprocessor_Dx12::ConvFlags::NonGammaAlbedo);

    int hardwareDepth = 1;
    const bool hardwareDepthSet = parameters.Get("DLSS.Use.HW.Depth", &hardwareDepth) == NVSDK_NGX_Result_Success;
    if (hardwareDepth == 0)
        conversion.Flags |= static_cast<uint32_t>(FSRDPreprocessor_Dx12::ConvFlags::IsDepthLinear);

    int packedRoughness = inputs.InRoughness == nullptr ? 1 : 0;
    const bool roughnessModeSet =
        parameters.Get("DLSS.Roughness.Mode", &packedRoughness) == NVSDK_NGX_Result_Success;
    const bool roughnessPacked = packedRoughness != 0 || inputs.InRoughness == nullptr;
    if (roughnessPacked)
        conversion.Flags |= static_cast<uint32_t>(FSRDPreprocessor_Dx12::ConvFlags::IsRoughnessPacked);

    // A debug view of the conversion is shown in place of the image, the denoiser has nothing to do then
    const auto& debugView = FsrRayRegenerationDebug::Get(cfg.FsrRRDebugView.value_or_default());
    const bool debugConversion = debugView.stage == FsrRayRegenerationDebug::Stage::Conversion;
    if (debugConversion)
        conversion.Flags |= debugView.flag;

    // Tuning values changed in the ini or the menu reach the denoiser before this frame's dispatch
    ApplyTuning();

    // What the denoiser is told about the camera, on the first frame and again once things have settled. Wrong
    // matrices, planes or modes show up here
    if (_frameIndex == 0 || _frameIndex == 300)
    {
        LOG_INFO("FSR Ray Regeneration frame {}: near {:.4f}, far {:.4f}, depth inverted {}, hardware depth {} ({}), "
                 "roughness {} ({}), reset {}, debug view '{}'",
                 _frameIndex, conversion.NearPlane, conversion.FarPlane, depthInverted, hardwareDepth != 0,
                 hardwareDepthSet ? "set by the game" : "not set, assumed", roughnessPacked ? "packed" : "separate",
                 roughnessModeSet ? "mode set by the game" : "mode not set", reset, debugView.name);
        LOG_INFO("FSR Ray Regeneration motion vector scale ({}, {}), jitter ({:.4f}, {:.4f}), camera ({:.2f}, {:.2f}, "
                 "{:.2f})",
                 upscale.motionVectorScale.x, upscale.motionVectorScale.y, upscale.jitterOffset.x,
                 upscale.jitterOffset.y, camera.x, camera.y, camera.z);
        LOG_INFO("FSR Ray Regeneration view matrix: {}", MatrixText(view));
        LOG_INFO("FSR Ray Regeneration projection matrix: {}", MatrixText(projection));

        std::string tuning;
        for (size_t i = 0; i < FsrRayRegenerationTuning::kCount; i++)
        {
            tuning += std::format("{}{} {}", tuning.empty() ? "" : ", ", FsrRayRegenerationTuning::kSettings[i].label,
                                  _appliedTuning[i].has_value() ? std::format("{:.4f}", _appliedTuning[i].value())
                                                                : std::string("unknown"));
        }

        LOG_INFO("FSR Ray Regeneration floor isolation {:.2f}, hit distance roughness {:.2f}, tuning: {}",
                 conversion.FloorIsolation, conversion.HitDistRoughness, tuning);
    }

    // From here on commands are recorded, so a failure can't be skipped over
    if (!_converter->DispatchConversion(commandList, conversion))
        return Fail("the input conversion failed");

    if (!debugConversion)
    {
        FsrDenoiserApi::Signal diffuse {};
        FsrDenoiserApi::Signal specular {};
        FsrDenoiserApi::Dispatch denoise {};
        _converter->GetSignals(diffuse, specular, denoise);
        denoise.commandList = commandList;
        denoise.motionVectorScale[0] = upscale.motionVectorScale.x / width;
        denoise.motionVectorScale[1] = upscale.motionVectorScale.y / height;
        denoise.motionVectorScale[2] = 1.0f;
        denoise.jitterOffsets = upscale.jitterOffset;
        if (!reset)
        {
            denoise.cameraPositionDelta[0] = _previousCamera.x - camera.x;
            denoise.cameraPositionDelta[1] = _previousCamera.y - camera.y;
            denoise.cameraPositionDelta[2] = _previousCamera.z - camera.z;
        }
        std::memcpy(denoise.view, &view, sizeof(denoise.view));
        std::memcpy(denoise.projection, &projection, sizeof(denoise.projection));
        denoise.linearDepthBounds[0] = conversion.NearPlane;
        denoise.linearDepthBounds[1] = conversion.FarPlane;
        denoise.renderSize = upscale.renderSize;
        denoise.frameIndex = _frameIndex;
        denoise.flags = FsrDenoiserApi::NonEncodedAlbedo | (reset ? FsrDenoiserApi::ResetHistory : 0u);

        const auto result = FfxApiProxy::D3D12_Dispatch(&_context, &denoise.header);
        if (result != FFX_API_RETURN_OK)
        {
            LOG_WARN("FSR Ray Regeneration dispatch failed: {}", FfxApiProxy::ReturnCodeToString(result));
            return Status::Failed;
        }
    }

    FSRDPreprocessor_Dx12::CompositionDesc composition {};
    composition.DstTexSize = conversion.RenderSize;
    composition.CorrelationBias = 1.0f;
    composition.InRawColor = inputs.InColor;
    // DLSS-RR's ColorBeforeParticles is the scene color before particles, not a premultiplied particle layer. The
    // composition shader would replace the denoised image with it, so it stays unset until particles are handled
    composition.InColorBeforeParticles = nullptr;
    if (debugConversion)
        composition.Flags = static_cast<uint32_t>(FSRDPreprocessor_Dx12::CompFlags::RawSourceBlit);
    else if (debugView.stage == FsrRayRegenerationDebug::Stage::Composition)
        composition.Flags = debugView.flag;

    if (!_converter->DispatchComposition(commandList, composition))
        return Fail("the output composition failed");

    _previousView = view;
    _previousCamera = camera;
    ++_frameIndex;
    _skippedFrames = 0;
    _resetHistory = debugConversion; // The denoiser missed this frame
    output = _converter->GetCompositionOutput();
    return Status::Denoised;
}
