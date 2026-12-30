#include "KitsAiClient.h"
#include "../util/AudioFileIO.h"

#include <cmath>
#include <unordered_set>

namespace vocalcloner
{

namespace
{
juce::String normalizeBaseUrl (const juce::String& baseUrl)
{
    auto clean = baseUrl.trim();
    if (clean.isEmpty())
        clean = "https://arpeggi.io/api/kits/v1";
    while (clean.endsWithChar ('/'))
        clean = clean.dropLastCharacters (1);
    return clean;
}

bool httpGetToMemory (const juce::String& fullUrl,
                      const juce::String& extraHeaders,
                      int timeoutMs,
                      juce::MemoryBlock& outBody,
                      int& outStatusCode,
                      juce::String& outError)
{
    outBody.reset();
    outStatusCode = 0;

    juce::URL url (fullUrl);
    juce::StringPairArray respHeaders;
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withExtraHeaders (extraHeaders)
                    .withConnectionTimeoutMs (timeoutMs)
                    .withStatusCode (&outStatusCode)
                    .withResponseHeaders (&respHeaders)
                    .withNumRedirectsToFollow (5);

    auto stream = url.createInputStream (opts);
    if (stream == nullptr)
    {
        outError = "Network error connecting to " + fullUrl;
        return false;
    }

    stream->readIntoMemoryBlock (outBody);
    return true;
}

bool httpPostMultipart (const juce::String& fullUrl,
                        const juce::String& authHeader,
                        MultipartFormBuilder& form,
                        int timeoutMs,
                        juce::MemoryBlock& outBody,
                        int& outStatusCode,
                        juce::String& outError)
{
    outBody.reset();
    outStatusCode = 0;

    const auto payload = form.finalize();
    const juce::String headers = authHeader + "\r\n" + form.getContentTypeHeader() + "\r\nAccept: application/json";

    juce::URL url = juce::URL (fullUrl).withPOSTData (payload);
    juce::StringPairArray respHeaders;
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withHttpRequestCmd ("POST")
                    .withExtraHeaders (headers)
                    .withConnectionTimeoutMs (timeoutMs)
                    .withStatusCode (&outStatusCode)
                    .withResponseHeaders (&respHeaders)
                    .withNumRedirectsToFollow (3);

    auto stream = url.createInputStream (opts);
    if (stream == nullptr)
    {
        outError = "Network error uploading audio to " + fullUrl;
        return false;
    }

    stream->readIntoMemoryBlock (outBody);
    return true;
}
} // namespace

std::vector<VoiceInfo> KitsAiClient::parseVoiceModelsJson (const juce::String& jsonText, bool markAsCustom)
{
    std::vector<VoiceInfo> voices;
    const auto parsed = juce::JSON::parse (jsonText);
    auto* root = parsed.getDynamicObject();
    if (root == nullptr)
        return voices;

    const auto dataVar = root->getProperty ("data");
    auto* arr = dataVar.getArray();
    if (arr == nullptr)
        return voices;

    for (const auto& item : *arr)
    {
        auto* obj = item.getDynamicObject();
        if (obj == nullptr)
            continue;

        const bool usable = obj->hasProperty ("isUsable") ? static_cast<bool> (obj->getProperty ("isUsable")) : true;
        if (! usable)
            continue;

        VoiceInfo info;
        info.id = obj->getProperty ("id").toString();
        info.name = obj->getProperty ("title").toString();
        if (info.name.isEmpty())
            info.name = "Voice " + info.id;

        info.isCustomClone = markAsCustom;
        info.category = markAsCustom ? "My Clone" : "Kits Library";

        if (info.id.isNotEmpty())
            voices.push_back (std::move (info));
    }

    return voices;
}

bool KitsAiClient::parseJobStatusJson (const juce::String& jsonText,
                                       juce::String& outJobId,
                                       juce::String& outStatus,
                                       juce::String& outAudioUrl,
                                       juce::String& outError)
{
    const auto parsed = juce::JSON::parse (jsonText);
    auto* root = parsed.getDynamicObject();
    if (root == nullptr)
    {
        outError = "Invalid JSON response from Kits AI.";
        return false;
    }

    outJobId = root->getProperty ("id").toString();
    outStatus = root->getProperty ("status").toString().toLowerCase();

    if (root->hasProperty ("outputFileUrl") && ! root->getProperty ("outputFileUrl").isVoid())
        outAudioUrl = root->getProperty ("outputFileUrl").toString();

    if (outAudioUrl.isEmpty() && root->hasProperty ("lossyOutputFileUrl") && ! root->getProperty ("lossyOutputFileUrl").isVoid())
        outAudioUrl = root->getProperty ("lossyOutputFileUrl").toString();

    if (root->hasProperty ("error") && ! root->getProperty ("error").isVoid())
        outError = root->getProperty ("error").toString();
    else if (root->hasProperty ("message") && ! root->getProperty ("message").isVoid())
        outError = root->getProperty ("message").toString();

    return true;
}

VoiceListResult KitsAiClient::fetchVoices (const juce::String& apiKey, const juce::String& baseUrl)
{
    VoiceListResult result;
    if (apiKey.trim().isEmpty())
    {
        result.errorMessage = "Enter your Kits AI API key first.";
        return result;
    }

    const auto base = normalizeBaseUrl (baseUrl);
    const juce::String headers = "Authorization: Bearer " + apiKey.trim() + "\r\nAccept: application/json";
    std::unordered_set<std::string> seenIds;

    // 1. Fetch user's custom cloned voices first
    {
        juce::MemoryBlock body;
        juce::String err;
        int status = 0;
        if (httpGetToMemory (base + "/voice-models?perPage=50&myModels=true", headers, 20000, body, status, err))
        {
            result.httpStatus = status;
            if (status == 401 || status == 403)
            {
                result.errorMessage = "Kits AI rejected the API key (HTTP " + juce::String (status) + ").";
                return result;
            }
            if (status >= 200 && status < 300)
            {
                for (auto& v : parseVoiceModelsJson (body.toString(), true))
                {
                    if (seenIds.insert (v.id.toStdString()).second)
                        result.voices.push_back (std::move (v));
                }
            }
        }
    }

    // 2. Fetch public royalty-free singing models
    {
        juce::MemoryBlock body;
        juce::String err;
        int status = 0;
        if (! httpGetToMemory (base + "/voice-models?perPage=50", headers, 20000, body, status, err))
        {
            result.errorMessage = err;
            return result;
        }

        result.httpStatus = status;
        if (status == 401 || status == 403)
        {
            result.errorMessage = "Kits AI authentication failed (HTTP " + juce::String (status) + ").";
            return result;
        }
        if (status < 200 || status >= 300)
        {
            result.errorMessage = "Kits AI error (HTTP " + juce::String (status) + "): " + body.toString().substring (0, 200);
            return result;
        }

        for (auto& v : parseVoiceModelsJson (body.toString(), false))
        {
            if (seenIds.insert (v.id.toStdString()).second)
                result.voices.push_back (std::move (v));
        }
    }

    result.success = true;
    return result;
}

ConversionResult KitsAiClient::convertVoice (const ConversionRequest& request)
{
    ConversionResult result;
    result.sampleRate = request.sampleRate;

    if (request.apiKey.trim().isEmpty())
    {
        result.errorMessage = "Kits AI API key is empty.";
        return result;
    }
    if (request.voiceId.trim().isEmpty())
    {
        result.errorMessage = "Select a Kits AI voice model (or enter a Voice Model ID).";
        return result;
    }
    if (request.inputAudio == nullptr || request.inputAudio->getNumSamples() <= 0)
    {
        result.errorMessage = "No vocal audio to convert.";
        return result;
    }

    if (request.onProgress)
        request.onProgress ("Encoding WAV for Kits AI...");

    juce::MemoryBlock wavBytes;
    juce::String encodeErr;
    if (! AudioFileIO::encodeWavToMemory (wavBytes, *request.inputAudio, request.sampleRate, 16, &encodeErr))
    {
        result.errorMessage = encodeErr;
        return result;
    }

    const auto base = normalizeBaseUrl (request.baseUrl);
    const juce::String authHeader = "Authorization: Bearer " + request.apiKey.trim();

    MultipartFormBuilder form;
    form.addField ("voiceModelId", request.voiceId.trim());
    form.addField ("conversionStrength", juce::String (juce::jlimit (0.0f, 1.0f, request.conversionStrength), 2));
    form.addField ("modelVolumeMix", juce::String (juce::jlimit (0.0f, 1.0f, request.modelVolumeMix), 2));
    form.addField ("pitchShift", juce::String (juce::jlimit (-24, 24, request.pitchShiftSemitones)));
    form.addFile ("soundFile", "vocal_take.wav", "audio/wav", wavBytes);

    if (request.onProgress)
        request.onProgress ("Uploading take to Kits AI...");

    juce::MemoryBlock createBody;
    juce::String httpErr;
    int statusCode = 0;
    if (! httpPostMultipart (base + "/voice-conversions", authHeader, form, 90000, createBody, statusCode, httpErr))
    {
        result.errorMessage = httpErr;
        return result;
    }

    result.httpStatus = statusCode;
    if (statusCode == 429)
    {
        result.errorMessage = "Kits AI rate limit hit (HTTP 429). Kits defaults to 1 conversion/min on standard keys—wait a moment and retry.";
        return result;
    }
    if (statusCode < 200 || statusCode >= 300)
    {
        result.errorMessage = "Kits AI upload failed (HTTP " + juce::String (statusCode) + "): " + createBody.toString().substring (0, 220);
        return result;
    }

    juce::String jobId, jobStatus, audioUrl, jobErr;
    if (! parseJobStatusJson (createBody.toString(), jobId, jobStatus, audioUrl, jobErr) || jobId.isEmpty())
    {
        result.errorMessage = jobErr.isNotEmpty() ? jobErr : "Kits AI did not return a conversion job ID.";
        return result;
    }

    // Poll until complete (up to 4 minutes)
    const int maxPolls = 160;
    for (int poll = 0; poll < maxPolls; ++poll)
    {
        if (request.cancelFlag != nullptr && request.cancelFlag->load (std::memory_order_acquire))
        {
            result.errorMessage = "Conversion cancelled.";
            return result;
        }

        if (jobStatus == "success" && audioUrl.isNotEmpty())
            break;

        if (jobStatus == "error" || jobStatus == "failed" || jobStatus == "cancelled")
        {
            result.errorMessage = jobErr.isNotEmpty() ? ("Kits AI job failed: " + jobErr) : ("Kits AI job ended with status: " + jobStatus);
            return result;
        }

        if (request.onProgress)
            request.onProgress ("Kits AI converting (#" + jobId + ", " + (jobStatus.isNotEmpty() ? jobStatus : "queued") + ")...");

        juce::Thread::sleep (1500);

        juce::MemoryBlock pollBody;
        int pollStatus = 0;
        juce::String pollErr;
        if (! httpGetToMemory (base + "/voice-conversions/" + jobId,
                               authHeader + "\r\nAccept: application/json",
                               20000,
                               pollBody,
                               pollStatus,
                               pollErr))
        {
            result.errorMessage = pollErr;
            return result;
        }

        result.httpStatus = pollStatus;
        if (pollStatus < 200 || pollStatus >= 300)
        {
            result.errorMessage = "Kits AI polling error (HTTP " + juce::String (pollStatus) + ").";
            return result;
        }

        parseJobStatusJson (pollBody.toString(), jobId, jobStatus, audioUrl, jobErr);
    }

    if (audioUrl.isEmpty())
    {
        result.errorMessage = "Kits AI timed out waiting for output audio URL.";
        return result;
    }

    if (request.onProgress)
        request.onProgress ("Downloading cloned vocal...");

    juce::MemoryBlock downloadedAudio;
    int dlStatus = 0;
    juce::String dlErr;
    if (! httpGetToMemory (audioUrl, "", 60000, downloadedAudio, dlStatus, dlErr))
    {
        result.errorMessage = dlErr;
        return result;
    }

    if (dlStatus < 200 || dlStatus >= 300)
    {
        result.errorMessage = "Failed to download Kits AI output audio (HTTP " + juce::String (dlStatus) + ").";
        return result;
    }

    juce::String decodeErr;
    if (! AudioFileIO::decodeAudioFromMemory (downloadedAudio, result.audio, request.sampleRate, nullptr, &decodeErr))
    {
        result.errorMessage = "Kits AI audio decode failed: " + decodeErr;
        return result;
    }

    result.success = true;
    return result;
}

} // namespace vocalcloner
