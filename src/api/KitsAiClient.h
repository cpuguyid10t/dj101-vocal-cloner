#pragma once

#include "VoiceProvider.h"

namespace vocalcloner
{

/**
 * Kits AI (arpeggi.io/api/kits/v1) singing voice conversion client.
 * - Lists user's custom cloned voice models and public royalty-free singing models.
 * - Submits multipart POST /voice-conversions jobs, polls GET /voice-conversions/{id},
 *   and downloads & decodes outputFileUrl (falling back to lossyOutputFileUrl).
 */
class KitsAiClient final : public IVoiceProvider
{
public:
    juce::String getDisplayName() const override { return "Kits AI (Singing)"; }

    VoiceListResult fetchVoices (const juce::String& apiKey,
                                 const juce::String& baseUrl) override;

    ConversionResult convertVoice (const ConversionRequest& request) override;

    /** Exposed for unit testing JSON response parsing. */
    static std::vector<VoiceInfo> parseVoiceModelsJson (const juce::String& jsonText, bool markAsCustom);
    static bool parseJobStatusJson (const juce::String& jsonText,
                                    juce::String& outJobId,
                                    juce::String& outStatus,
                                    juce::String& outAudioUrl,
                                    juce::String& outError);
};

} // namespace vocalcloner
