#pragma once

#include <juce_core/juce_core.h>

namespace vocalcloner
{

struct LocalUserConfig
{
    juce::String kitsApiKey;
    juce::String elevenLabsApiKey;
    juce::String customApiKey;
    juce::String customEndpointUrl;
    juce::String dj101AccountEmail;
    juce::String dj101SessionToken;
    juce::String kitsBaseUrl = "https://arpeggi.io/api/kits/v1";
    juce::String elevenLabsBaseUrl = "https://api.elevenlabs.io";
    juce::String elevenLabsOutputFormat = "mp3_44100_128";
};

/**
 * Persists API keys and endpoint settings strictly in the local user config folder
 * (never serialized into DAW project files).
 */
class SecureSettings
{
public:
    static juce::File getDefaultConfigFile();

    static LocalUserConfig load (const juce::File& file = getDefaultConfigFile());
    static bool save (const LocalUserConfig& config, const juce::File& file = getDefaultConfigFile());
};

} // namespace vocalcloner
