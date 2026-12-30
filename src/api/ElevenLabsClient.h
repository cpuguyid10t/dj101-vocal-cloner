#pragma once

#include "VoiceProvider.h"

namespace vocalcloner
{

/**
 * ElevenLabs Voice Changer (Speech-to-Speech v2) client.
 * - Lists available & cloned voices via GET /v1/voices.
 * - Converts vocal takes synchronously via POST /v1/voice-changer/{voice_id}?output_format=...
 */
class ElevenLabsClient final : public IVoiceProvider
{
public:
    juce::String getDisplayName() const override { return "ElevenLabs (Voice Changer)"; }

    VoiceListResult fetchVoices (const juce::String& apiKey,
                                 const juce::String& baseUrl) override;

    ConversionResult convertVoice (const ConversionRequest& request) override;

    /** Exposed for unit testing JSON response parsing. */
    static std::vector<VoiceInfo> parseVoicesJson (const juce::String& jsonText);
};

} // namespace vocalcloner
