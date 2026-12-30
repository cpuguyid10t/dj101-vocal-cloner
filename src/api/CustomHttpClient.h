#pragma once

#include "VoiceProvider.h"

namespace vocalcloner
{

/**
 * Generic HTTP voice-conversion client for self-hosted RVC / Seed-VC / RunPod / Modal endpoints.
 * Sends multipart POST with fields: audio (WAV), voice_id, pitch_shift, strength, remove_background_noise.
 * Accepts either direct WAV/MP3 bytes in the response body or JSON { "outputUrl": "..." }.
 */
class CustomHttpClient final : public IVoiceProvider
{
public:
    juce::String getDisplayName() const override { return "Custom HTTP (RVC / Seed-VC)"; }

    VoiceListResult fetchVoices (const juce::String& apiKey,
                                 const juce::String& baseUrl) override;

    ConversionResult convertVoice (const ConversionRequest& request) override;
};

} // namespace vocalcloner
