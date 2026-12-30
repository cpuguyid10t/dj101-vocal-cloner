#pragma once

#include "VoiceProvider.h"

namespace vocalcloner
{

struct VoiceUploadResult
{
    bool success = false;
    bool trainedOnGpu = false;
    juce::String voiceId;
    juce::String voiceName;
    juce::String jobId;
    juce::String message;
    int httpStatus = 0;
};

/**
 * HTTP voice-conversion client for Modal RVC v2 (modal_server/app.py) and custom endpoints.
 * - GET  <base>/voices         : Lists installed & trained voices.
 * - POST <base>/convert        : Converts multipart WAV -> WAV.
 * - POST <base>/voices/upload  : Installs a .pth/.zip model or triggers async GPU training from a dry vocal WAV.
 * - GET  <base>/train/{job_id} : Polls async RVC v2 GPU training status.
 */
class CustomHttpClient final : public IVoiceProvider
{
public:
    juce::String getDisplayName() const override { return "Modal RVC v2 / Custom HTTP"; }

    static juce::String deriveBaseUrl (const juce::String& endpointUrl);

    VoiceListResult fetchVoices (const juce::String& apiKey,
                                 const juce::String& baseUrl) override;

    ConversionResult convertVoice (const ConversionRequest& request) override;

    VoiceUploadResult uploadOrTrainVoice (const juce::String& apiKey,
                                          const juce::String& endpointUrl,
                                          const juce::String& voiceName,
                                          const juce::Array<juce::File>& sourceFiles,
                                          int epochs,
                                          bool startTraining,
                                          std::atomic<bool>* cancelFlag,
                                          std::function<void (const juce::String&)> onProgress);
};

} // namespace vocalcloner
