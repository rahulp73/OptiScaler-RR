#pragma once

#include <shaders/fsrd_preprocess/FSRDPreprocessor_Dx12.h>
#include <upscalers/ffx/FsrRayRegenerationTuning.h>

#include <array>
#include <optional>
#include <string>

struct NVSDK_NGX_Parameter;
struct ffxDispatchDescUpscale;

class FsrRayRegenerationDx12
{
  public:
    enum class Status
    {
        Denoised, // The output holds the denoised color
        Skipped,  // Nothing was recorded, this frame goes on with the original color
        Failed,   // Unusable, or a dispatch broke part way. Time for the fallback backend
    };

  private:
    void* _context = nullptr;
    std::unique_ptr<FSRDPreprocessor_Dx12> _converter;
    DirectX::XMFLOAT4X4 _previousView {};
    DirectX::XMFLOAT3 _previousCamera {};
    uint32_t _maxWidth = 0;
    uint32_t _maxHeight = 0;
    uint32_t _frameIndex = 0;
    uint32_t _skippedFrames = 0; // In a row
    bool _resetHistory = false;  // The history doesn't line up with the game's motion vectors after a skipped frame
    std::string _loggedInputs;   // The inputs last written to the log, they're written again when they change

    // AMD tuning values this context runs with, and the ones the denoiser refused so they aren't sent every frame
    std::array<std::optional<float>, FsrRayRegenerationTuning::kCount> _appliedTuning {};
    std::array<bool, FsrRayRegenerationTuning::kCount> _tuningRefused {};

    // Sits this frame out. Turns into a failure once too many frames in a row were skipped
    Status Skip(const char* reason);

    // Reads AMD's default tuning values from the new context, for the menu and the log
    void ReadTuningDefaults();

    // Sends the tuning values that changed in the ini or the menu to the denoiser
    void ApplyTuning();

    // Writes which inputs the game sends to the log, with their formats and the game's parameter names, so a tester's
    // log shows what's missing or unexpected. Only when the inputs change
    void LogInputs(const NVSDK_NGX_Parameter& parameters, const FSRDPreprocessor_Dx12::InputResources& inputs,
                   uint32_t width, uint32_t height);

  public:
    ~FsrRayRegenerationDx12();
    bool Init(ID3D12Device* device, uint32_t maxWidth, uint32_t maxHeight);
    Status Fail(const char* reason);

    // Skipped is returned before anything is recorded on the command list, so a skipped frame leaves no state behind
    Status Denoise(ID3D12GraphicsCommandList* commandList, const NVSDK_NGX_Parameter& parameters,
                   const ffxDispatchDescUpscale& upscale, bool depthInverted, ID3D12Resource*& output);
};
