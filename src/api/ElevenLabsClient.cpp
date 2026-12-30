#include "ElevenLabsClient.h"
#include "../util/AudioFileIO.h"

#include <algorithm>

namespace vocalcloner
{

namespace
{
juce::String normalizeBaseUrl (const juce::String& baseUrl)
{
    auto clean = baseUrl.trim();
    if (clean.isEmpty())
        clean = "https://api.elevenlabs.io";
    while (clean.endsWithChar ('/'))
        clean = clean.dropLastCharacters (1);
    return clean;
}
} // namespace

std::vector<VoiceInfo> ElevenLabsClient::parseVoicesJson (const juce::String& jsonText)
{
    std::vector<VoiceInfo> voices;
    const auto parsed = juce::JSON::parse (jsonText);
    auto* root = parsed.getDynamicObject();
    if (root == nullptr)
        return voices;

    auto* arr = root->getProperty ("voices").getArray();
    if (arr == nullptr)
        return voices;

    for (const auto& item : *arr)
    {
        auto* obj = item.getDynamicObject();
        if (obj == nullptr)
            continue;

        VoiceInfo info;
        info.id = obj->getProperty ("voice_id").toString();
        info.name = obj->getProperty ("name").toString();
        info.category = obj->getProperty ("category").toString();
        info.isCustomClone = info.category.equalsIgnoreCase ("cloned")
                             || info.category.equalsIgnoreCase ("generated")
                             || info.category.equalsIgnoreCase ("professional");

        if (info.id.isNotEmpty())
            voices.push_back (std::move (info));
    }

    // Put user's cloned voices first
    std::stable_sort (voices.begin(), voices.end(),
                      [] (const VoiceInfo& a, const VoiceInfo& b)
                      { return a.isCustomClone && ! b.isCustomClone; });

    return voices;
}

VoiceListResult ElevenLabsClient::fetchVoices (const juce::String& apiKey, const juce::String& baseUrl)
{
    VoiceListResult result;
    if (apiKey.trim().isEmpty())
    {
        result.errorMessage = "Enter your ElevenLabs API key first.";
        return result;
    }

    const auto fullUrl = normalizeBaseUrl (baseUrl) + "/v1/voices";
    const juce::String headers = "xi-api-key: " + apiKey.trim() + "\r\nAccept: application/json";

    int statusCode = 0;
    juce::StringPairArray respHeaders;
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withExtraHeaders (headers)
                    .withConnectionTimeoutMs (20000)
                    .withStatusCode (&statusCode)
                    .withResponseHeaders (&respHeaders);

    auto stream = juce::URL (fullUrl).createInputStream (opts);
    if (stream == nullptr)
    {
        result.errorMessage = "Network error connecting to ElevenLabs.";
        return result;
    }

    juce::MemoryBlock body;
    stream->readIntoMemoryBlock (body);
    result.httpStatus = statusCode;

    if (statusCode == 401 || statusCode == 403)
    {
        result.errorMessage = "ElevenLabs rejected the API key (HTTP " + juce::String (statusCode) + ").";
        return result;
    }
    if (statusCode < 200 || statusCode >= 300)
    {
        result.errorMessage = "ElevenLabs error (HTTP " + juce::String (statusCode) + "): " + body.toString().substring (0, 200);
        return result;
    }

    result.voices = parseVoicesJson (body.toString());
    result.success = true;
    return result;
}

ConversionResult ElevenLabsClient::convertVoice (const ConversionRequest& request)
{
    ConversionResult result;
    result.sampleRate = request.sampleRate;

    if (request.apiKey.trim().isEmpty())
    {
        result.errorMessage = "ElevenLabs API key is empty.";
        return result;
    }
    if (request.voiceId.trim().isEmpty())
    {
        result.errorMessage = "Select an ElevenLabs voice (or enter a Voice ID).";
        return result;
    }
    if (request.inputAudio == nullptr || request.inputAudio->getNumSamples() <= 0)
    {
        result.errorMessage = "No vocal audio to convert.";
        return result;
    }

    if (request.onProgress)
        request.onProgress ("Encoding WAV for ElevenLabs...");

    juce::MemoryBlock wavBytes;
    juce::String encodeErr;
    if (! AudioFileIO::encodeWavToMemory (wavBytes, *request.inputAudio, request.sampleRate, 16, &encodeErr))
    {
        result.errorMessage = encodeErr;
        return result;
    }

    const auto outFmt = request.outputFormat.trim().isNotEmpty() ? request.outputFormat.trim() : "mp3_44100_128";
    const auto base = normalizeBaseUrl (request.baseUrl);
    const auto endpoint = base + "/v1/voice-changer/" + juce::URL::addEscapeChars (request.voiceId.trim(), false)
                          + "?output_format=" + juce::URL::addEscapeChars (outFmt, true);

    MultipartFormBuilder form;
    form.addFile ("audio", "vocal_take.wav", "audio/wav", wavBytes);
    form.addField ("model_id", "eleven_multilingual_sts_v2");
    form.addField ("remove_background_noise", request.removeBackgroundNoise ? "true" : "false");

    if (request.expressiveSingingMode)
        form.addField ("voice_changer_mode", "expressive");
    if (request.pitchShiftSemitones != 0)
        form.addField ("pitch_shift_semitones", juce::String (juce::jlimit (-24, 24, request.pitchShiftSemitones)));

    // Map conversion strength into voice_settings JSON
    const float similarity = juce::jlimit (0.1f, 1.0f, 0.35f + 0.65f * request.conversionStrength);
    const juce::String voiceSettingsJson = "{\"stability\":0.45,\"similarity_boost\":" + juce::String (similarity, 2) + "}";
    form.addField ("voice_settings", voiceSettingsJson);

    if (request.onProgress)
        request.onProgress ("Converting with ElevenLabs Voice Changer...");

    const auto payload = form.finalize();
    const juce::String headers = "xi-api-key: " + request.apiKey.trim() + "\r\n"
                                 + form.getContentTypeHeader() + "\r\n"
                                 + "Accept: audio/mpeg, audio/wav, application/octet-stream";

    int statusCode = 0;
    juce::StringPairArray respHeaders;
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withHttpRequestCmd ("POST")
                    .withExtraHeaders (headers)
                    .withConnectionTimeoutMs (120000)
                    .withStatusCode (&statusCode)
                    .withResponseHeaders (&respHeaders)
                    .withNumRedirectsToFollow (3);

    auto stream = juce::URL (endpoint).withPOSTData (payload).createInputStream (opts);
    if (stream == nullptr)
    {
        result.errorMessage = "Network error communicating with ElevenLabs.";
        return result;
    }

    juce::MemoryBlock respData;
    stream->readIntoMemoryBlock (respData);
    result.httpStatus = statusCode;

    if (statusCode < 200 || statusCode >= 300)
    {
        result.errorMessage = "ElevenLabs conversion failed (HTTP " + juce::String (statusCode) + "): " + respData.toString().substring (0, 220);
        return result;
    }

    if (request.onProgress)
        request.onProgress ("Decoding converted vocal...");

    juce::String decodeErr;
    if (! AudioFileIO::decodeAudioFromMemory (respData, result.audio, request.sampleRate, nullptr, &decodeErr))
    {
        result.errorMessage = "Failed to decode ElevenLabs audio: " + decodeErr;
        return result;
    }

    result.success = true;
    return result;
}

} // namespace vocalcloner
