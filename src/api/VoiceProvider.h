#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <atomic>
#include <functional>
#include <vector>

namespace vocalcloner
{

enum class ProviderType : int
{
    KitsAi = 0,
    ElevenLabs,
    CustomHttp
};

struct VoiceInfo
{
    juce::String id;
    juce::String name;
    juce::String category; // e.g., "My Clone", "Library", "Cloned"
    bool isCustomClone = false;
};

struct ConversionRequest
{
    juce::String apiKey;
    juce::String baseUrl;
    juce::String voiceId;
    juce::String outputFormat; // ElevenLabs output format (e.g., "mp3_44100_128")

    const juce::AudioBuffer<float>* inputAudio = nullptr;
    double sampleRate = 44100.0;

    int pitchShiftSemitones = 0;      // -24 .. +24
    float conversionStrength = 0.5f;  // 0.0 .. 1.0 (Kits conversionStrength / ElevenLabs style)
    float modelVolumeMix = 0.5f;      // 0.0 .. 1.0 (Kits modelVolumeMix)
    bool removeBackgroundNoise = false;
    bool expressiveSingingMode = true; // ElevenLabs Voice Changer v2 singing mode

    std::atomic<bool>* cancelFlag = nullptr;
    std::function<void (const juce::String&)> onProgress;
};

struct VoiceListResult
{
    bool success = false;
    std::vector<VoiceInfo> voices;
    juce::String errorMessage;
    int httpStatus = 0;
};

struct ConversionResult
{
    bool success = false;
    juce::AudioBuffer<float> audio;
    double sampleRate = 44100.0;
    juce::String errorMessage;
    int httpStatus = 0;
};

/**
 * Deterministic RFC 7578 multipart/form-data builder so query params stay in the URL
 * and binary WAV uploads behave identically on macOS, Windows, and Linux.
 */
class MultipartFormBuilder
{
public:
    MultipartFormBuilder()
        : boundary ("----DJ101VocalClonerBoundary" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()))
    {
    }

    void addField (const juce::String& name, const juce::String& value)
    {
        appendString ("--" + boundary + "\r\n");
        appendString ("Content-Disposition: form-data; name=\"" + name + "\"\r\n\r\n");
        appendString (value + "\r\n");
    }

    void addFile (const juce::String& fieldName,
                  const juce::String& fileName,
                  const juce::String& mimeType,
                  const juce::MemoryBlock& fileBytes)
    {
        appendString ("--" + boundary + "\r\n");
        appendString ("Content-Disposition: form-data; name=\"" + fieldName + "\"; filename=\"" + fileName + "\"\r\n");
        appendString ("Content-Type: " + mimeType + "\r\n\r\n");
        body.append (fileBytes.getData(), fileBytes.getSize());
        appendString ("\r\n");
    }

    juce::MemoryBlock finalize()
    {
        juce::MemoryBlock finished (body);
        const juce::String closing = "--" + boundary + "--\r\n";
        finished.append (closing.toRawUTF8(), closing.getNumBytesAsUTF8());
        return finished;
    }

    juce::String getContentTypeHeader() const
    {
        return "Content-Type: multipart/form-data; boundary=" + boundary;
    }

private:
    void appendString (const juce::String& s)
    {
        body.append (s.toRawUTF8(), s.getNumBytesAsUTF8());
    }

    juce::String boundary;
    juce::MemoryBlock body;
};

class IVoiceProvider
{
public:
    virtual ~IVoiceProvider() = default;
    virtual juce::String getDisplayName() const = 0;

    virtual VoiceListResult fetchVoices (const juce::String& apiKey,
                                         const juce::String& baseUrl) = 0;

    virtual ConversionResult convertVoice (const ConversionRequest& request) = 0;
};

} // namespace vocalcloner
