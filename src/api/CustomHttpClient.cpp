#include "CustomHttpClient.h"
#include "../util/AudioFileIO.h"

namespace vocalcloner
{

VoiceListResult CustomHttpClient::fetchVoices (const juce::String& apiKey, const juce::String& baseUrl)
{
    VoiceListResult result;
    auto urlStr = baseUrl.trim();
    if (urlStr.isEmpty())
    {
        result.errorMessage = "Enter a Custom Endpoint URL first.";
        return result;
    }

    // Attempt optional GET <base>/voices if endpoint ends with /convert
    juce::String voicesUrl = urlStr;
    if (voicesUrl.endsWith ("/convert"))
        voicesUrl = voicesUrl.dropLastCharacters (8) + "/voices";
    else
    {
        while (voicesUrl.endsWithChar ('/'))
            voicesUrl = voicesUrl.dropLastCharacters (1);
        voicesUrl += "/voices";
    }

    juce::String headers = "Accept: application/json";
    if (apiKey.trim().isNotEmpty())
        headers += "\r\nAuthorization: Bearer " + apiKey.trim();

    int statusCode = 0;
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withExtraHeaders (headers)
                    .withConnectionTimeoutMs (10000)
                    .withStatusCode (&statusCode);

    auto stream = juce::URL (voicesUrl).createInputStream (opts);
    if (stream == nullptr || statusCode < 200 || statusCode >= 300)
    {
        // Graceful fallback: custom endpoints often just use a manual voice ID
        VoiceInfo defaultVoice;
        defaultVoice.id = "default";
        defaultVoice.name = "Default Custom Voice";
        defaultVoice.category = "Custom";
        result.voices.push_back (defaultVoice);
        result.success = true;
        return result;
    }

    juce::MemoryBlock body;
    stream->readIntoMemoryBlock (body);
    const auto parsed = juce::JSON::parse (body.toString());

    auto parseArray = [&] (const juce::Array<juce::var>* arr)
    {
        if (arr == nullptr)
            return;
        for (const auto& item : *arr)
        {
            if (auto* obj = item.getDynamicObject())
            {
                VoiceInfo info;
                info.id = obj->getProperty ("id").toString();
                if (info.id.isEmpty()) info.id = obj->getProperty ("voice_id").toString();
                info.name = obj->getProperty ("name").toString();
                if (info.name.isEmpty()) info.name = obj->getProperty ("title").toString();
                if (info.name.isEmpty()) info.name = info.id;
                info.category = "Custom";
                info.isCustomClone = true;
                if (info.id.isNotEmpty())
                    result.voices.push_back (std::move (info));
            }
            else if (item.isString())
            {
                result.voices.push_back ({ item.toString(), item.toString(), "Custom", true });
            }
        }
    };

    if (auto* arr = parsed.getArray())
        parseArray (arr);
    else if (auto* obj = parsed.getDynamicObject())
        parseArray (obj->getProperty ("voices").getArray() != nullptr ? obj->getProperty ("voices").getArray()
                                                                      : obj->getProperty ("data").getArray());

    if (result.voices.empty())
        result.voices.push_back ({ "default", "Default Custom Voice", "Custom", true });

    result.httpStatus = statusCode;
    result.success = true;
    return result;
}

ConversionResult CustomHttpClient::convertVoice (const ConversionRequest& request)
{
    ConversionResult result;
    result.sampleRate = request.sampleRate;

    const auto endpoint = request.baseUrl.trim();
    if (endpoint.isEmpty())
    {
        result.errorMessage = "Custom HTTP Endpoint URL is empty.";
        return result;
    }
    if (request.inputAudio == nullptr || request.inputAudio->getNumSamples() <= 0)
    {
        result.errorMessage = "No vocal audio to convert.";
        return result;
    }

    if (request.onProgress)
        request.onProgress ("Encoding WAV for Custom Endpoint...");

    juce::MemoryBlock wavBytes;
    juce::String encodeErr;
    if (! AudioFileIO::encodeWavToMemory (wavBytes, *request.inputAudio, request.sampleRate, 16, &encodeErr))
    {
        result.errorMessage = encodeErr;
        return result;
    }

    MultipartFormBuilder form;
    form.addFile ("audio", "vocal_take.wav", "audio/wav", wavBytes);
    form.addField ("voice_id", request.voiceId.trim().isNotEmpty() ? request.voiceId.trim() : "default");
    form.addField ("pitch_shift", juce::String (juce::jlimit (-24, 24, request.pitchShiftSemitones)));
    form.addField ("strength", juce::String (juce::jlimit (0.0f, 1.0f, request.conversionStrength), 2));
    form.addField ("remove_background_noise", request.removeBackgroundNoise ? "true" : "false");

    if (request.onProgress)
        request.onProgress ("Sending vocal to Custom Endpoint...");

    juce::String headers = form.getContentTypeHeader() + "\r\nAccept: audio/wav, audio/mpeg, application/json";
    if (request.apiKey.trim().isNotEmpty())
        headers += "\r\nAuthorization: Bearer " + request.apiKey.trim();

    int statusCode = 0;
    juce::StringPairArray respHeaders;
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withHttpRequestCmd ("POST")
                    .withExtraHeaders (headers)
                    .withConnectionTimeoutMs (120000)
                    .withStatusCode (&statusCode)
                    .withResponseHeaders (&respHeaders)
                    .withNumRedirectsToFollow (3);

    auto stream = juce::URL (endpoint).withPOSTData (form.finalize()).createInputStream (opts);
    if (stream == nullptr)
    {
        result.errorMessage = "Could not connect to Custom Endpoint: " + endpoint;
        return result;
    }

    juce::MemoryBlock respData;
    stream->readIntoMemoryBlock (respData);
    result.httpStatus = statusCode;

    if (statusCode < 200 || statusCode >= 300)
    {
        result.errorMessage = "Custom endpoint failed (HTTP " + juce::String (statusCode) + "): " + respData.toString().substring (0, 220);
        return result;
    }

    // Check if endpoint returned JSON with outputUrl instead of direct binary audio
    const auto contentType = respHeaders.getValue ("Content-Type", "").toLowerCase();
    if (contentType.contains ("json") || (respData.getSize() > 0 && static_cast<const char*> (respData.getData())[0] == '{'))
    {
        const auto parsed = juce::JSON::parse (respData.toString());
        if (auto* obj = parsed.getDynamicObject())
        {
            juce::String dlUrl = obj->getProperty ("outputUrl").toString();
            if (dlUrl.isEmpty()) dlUrl = obj->getProperty ("outputFileUrl").toString();
            if (dlUrl.isEmpty()) dlUrl = obj->getProperty ("url").toString();

            if (dlUrl.isNotEmpty())
            {
                int dlStatus = 0;
                auto dlStream = juce::URL (dlUrl).createInputStream (
                    juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                        .withConnectionTimeoutMs (60000)
                        .withStatusCode (&dlStatus));
                if (dlStream == nullptr || dlStatus < 200 || dlStatus >= 300)
                {
                    result.errorMessage = "Failed to download converted audio from " + dlUrl;
                    return result;
                }
                respData.reset();
                dlStream->readIntoMemoryBlock (respData);
            }
        }
    }

    juce::String decodeErr;
    if (! AudioFileIO::decodeAudioFromMemory (respData, result.audio, request.sampleRate, nullptr, &decodeErr))
    {
        result.errorMessage = "Failed to decode response audio: " + decodeErr;
        return result;
    }

    result.success = true;
    return result;
}

} // namespace vocalcloner
