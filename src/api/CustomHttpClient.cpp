#include "CustomHttpClient.h"
#include "../util/AudioFileIO.h"

namespace vocalcloner
{

juce::String CustomHttpClient::deriveBaseUrl (const juce::String& endpointUrl)
{
    auto clean = endpointUrl.trim();
    while (clean.endsWithChar ('/'))
        clean = clean.dropLastCharacters (1);
    if (clean.endsWithIgnoreCase ("/convert"))
        clean = clean.dropLastCharacters (8);
    while (clean.endsWithChar ('/'))
        clean = clean.dropLastCharacters (1);
    return clean;
}

VoiceListResult CustomHttpClient::fetchVoices (const juce::String& apiKey, const juce::String& baseUrl)
{
    VoiceListResult result;
    const auto root = deriveBaseUrl (baseUrl);
    if (root.isEmpty())
    {
        result.errorMessage = "Enter your Modal or Custom Endpoint URL first.";
        return result;
    }

    const juce::String voicesUrl = root + "/voices";
    juce::String headers = "Accept: application/json";
    if (apiKey.trim().isNotEmpty())
        headers += "\r\nAuthorization: Bearer " + apiKey.trim();

    int statusCode = 0;
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withExtraHeaders (headers)
                    .withConnectionTimeoutMs (15000)
                    .withStatusCode (&statusCode);

    auto stream = juce::URL (voicesUrl).createInputStream (opts);
    if (stream == nullptr)
    {
        result.errorMessage = "Could not connect to " + voicesUrl;
        return result;
    }

    juce::MemoryBlock body;
    stream->readIntoMemoryBlock (body);
    result.httpStatus = statusCode;

    if (statusCode == 401 || statusCode == 403)
    {
        result.errorMessage = "Server rejected the API token (HTTP " + juce::String (statusCode) + ").";
        return result;
    }
    if (statusCode < 200 || statusCode >= 300)
    {
        // Graceful fallback for simple custom endpoints that only expose /convert
        result.voices.push_back ({ "default", "Default Custom Voice", "Custom", true });
        result.success = true;
        return result;
    }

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
                info.category = "RVC v2";
                info.isCustomClone = true;
                if (info.id.isNotEmpty())
                    result.voices.push_back (std::move (info));
            }
            else if (item.isString())
            {
                result.voices.push_back ({ item.toString(), item.toString(), "RVC v2", true });
            }
        }
    };

    if (auto* arr = parsed.getArray())
        parseArray (arr);
    else if (auto* obj = parsed.getDynamicObject())
        parseArray (obj->getProperty ("voices").getArray() != nullptr ? obj->getProperty ("voices").getArray()
                                                                      : obj->getProperty ("data").getArray());

    result.success = true;
    return result;
}

ConversionResult CustomHttpClient::convertVoice (const ConversionRequest& request)
{
    ConversionResult result;
    result.sampleRate = request.sampleRate;

    const auto root = deriveBaseUrl (request.baseUrl);
    if (root.isEmpty())
    {
        result.errorMessage = "Modal / Custom Endpoint URL is empty.";
        return result;
    }
    if (request.inputAudio == nullptr || request.inputAudio->getNumSamples() <= 0)
    {
        result.errorMessage = "No vocal audio to convert.";
        return result;
    }

    const auto endpoint = request.baseUrl.trim().endsWithIgnoreCase ("/convert")
                              ? request.baseUrl.trim()
                              : (root + "/convert");

    if (request.onProgress)
        request.onProgress ("Encoding WAV for Modal RVC v2...");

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
        request.onProgress ("Running RVC v2 inference on Modal GPU...");

    juce::String headers = form.getContentTypeHeader() + "\r\nAccept: audio/wav, audio/mpeg, application/json";
    if (request.apiKey.trim().isNotEmpty())
        headers += "\r\nAuthorization: Bearer " + request.apiKey.trim();

    int statusCode = 0;
    juce::StringPairArray respHeaders;
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withHttpRequestCmd ("POST")
                    .withExtraHeaders (headers)
                    .withConnectionTimeoutMs (180000)
                    .withStatusCode (&statusCode)
                    .withResponseHeaders (&respHeaders)
                    .withNumRedirectsToFollow (3);

    auto stream = juce::URL (endpoint).withPOSTData (form.finalize()).createInputStream (opts);
    if (stream == nullptr)
    {
        result.errorMessage = "Could not connect to endpoint: " + endpoint;
        return result;
    }

    juce::MemoryBlock respData;
    stream->readIntoMemoryBlock (respData);
    result.httpStatus = statusCode;

    if (statusCode < 200 || statusCode >= 300)
    {
        result.errorMessage = "Modal/Custom conversion failed (HTTP " + juce::String (statusCode) + "): " + respData.toString().substring (0, 220);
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

VoiceUploadResult CustomHttpClient::uploadOrTrainVoice (const juce::String& apiKey,
                                                        const juce::String& endpointUrl,
                                                        const juce::String& voiceName,
                                                        const juce::Array<juce::File>& sourceFiles,
                                                        int epochs,
                                                        bool startTraining,
                                                        std::atomic<bool>* cancelFlag,
                                                        std::function<void (const juce::String&)> onProgress)
{
    VoiceUploadResult result;
    const auto root = deriveBaseUrl (endpointUrl);
    if (root.isEmpty())
    {
        result.message = "Enter your Modal endpoint URL first.";
        return result;
    }
    if (sourceFiles.isEmpty())
    {
        result.message = "No files selected.";
        return result;
    }

    MultipartFormBuilder form;
    const juce::String resolvedName = voiceName.trim().isNotEmpty()
                                          ? voiceName.trim()
                                          : sourceFiles[0].getFileNameWithoutExtension();
    form.addField ("voice_name", resolvedName);
    form.addField ("epochs", juce::String (juce::jlimit (20, 600, epochs)));
    form.addField ("sample_rate", "40000");
    form.addField ("start_training", startTraining ? "true" : "false");

    int addedCount = 0;
    for (int i = 0; i < sourceFiles.size(); ++i)
    {
        const auto& f = sourceFiles.getReference (i);
        if (! f.existsAsFile())
            continue;

        if (onProgress)
            onProgress ("Packing file " + juce::String (i + 1) + "/" + juce::String (sourceFiles.size()) + ": " + f.getFileName() + "...");

        juce::MemoryBlock fileBytes;
        if (! f.loadFileAsData (fileBytes) || fileBytes.getSize() == 0)
            continue;

        const auto ext = f.getFileExtension().toLowerCase();
        juce::String mime = "application/octet-stream";
        if (ext == ".wav") mime = "audio/wav";
        else if (ext == ".mp3") mime = "audio/mpeg";
        else if (ext == ".flac") mime = "audio/flac";
        else if (ext == ".zip") mime = "application/zip";

        form.addFile ("files", f.getFileName(), mime, fileBytes);
        ++addedCount;
    }

    if (addedCount == 0)
    {
        result.message = "Failed to read selected file(s).";
        return result;
    }

    if (onProgress)
        onProgress ("Uploading " + juce::String (addedCount) + " file(s) to Modal RVC server...");

    juce::String headers = form.getContentTypeHeader() + "\r\nAccept: application/json";
    if (apiKey.trim().isNotEmpty())
        headers += "\r\nAuthorization: Bearer " + apiKey.trim();

    int statusCode = 0;
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withHttpRequestCmd ("POST")
                    .withExtraHeaders (headers)
                    .withConnectionTimeoutMs (300000)
                    .withStatusCode (&statusCode)
                    .withNumRedirectsToFollow (3);

    auto stream = juce::URL (root + "/voices/upload").withPOSTData (form.finalize()).createInputStream (opts);
    if (stream == nullptr)
    {
        result.message = "Could not connect to " + root + "/voices/upload";
        return result;
    }

    juce::MemoryBlock respBody;
    stream->readIntoMemoryBlock (respBody);
    result.httpStatus = statusCode;

    if (statusCode < 200 || statusCode >= 300)
    {
        result.message = "Upload failed (HTTP " + juce::String (statusCode) + "): " + respBody.toString().substring (0, 220);
        return result;
    }

    const auto parsed = juce::JSON::parse (respBody.toString());
    auto* obj = parsed.getDynamicObject();
    if (obj == nullptr)
    {
        result.message = "Invalid JSON response from Modal server.";
        return result;
    }

    const auto status = obj->getProperty ("status").toString().toLowerCase();
    result.voiceId = obj->getProperty ("voice_id").toString();
    result.voiceName = obj->getProperty ("name").toString();
    if (result.voiceName.isEmpty()) result.voiceName = result.voiceId;
    result.jobId = obj->getProperty ("job_id").toString();
    result.message = obj->getProperty ("message").toString();

    if (status == "ready" || status == "staged")
    {
        result.success = true;
        result.trainedOnGpu = false;
        return result;
    }

    if (status == "training" && result.jobId.isNotEmpty())
    {
        result.trainedOnGpu = true;
        juce::String pollHeaders = "Accept: application/json";
        if (apiKey.trim().isNotEmpty())
            pollHeaders += "\r\nAuthorization: Bearer " + apiKey.trim();

        // Poll async A10 GPU training job (up to 45 min, every 4 seconds)
        for (int poll = 0; poll < 675; ++poll)
        {
            if (cancelFlag != nullptr && cancelFlag->load (std::memory_order_acquire))
            {
                result.message = "Stopped watching training (job " + result.jobId + " continues on Modal; click Refresh Voices later).";
                return result;
            }

            int pStatus = 0;
            auto pStream = juce::URL (root + "/train/" + result.jobId).createInputStream (
                juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withExtraHeaders (pollHeaders)
                    .withConnectionTimeoutMs (20000)
                    .withStatusCode (&pStatus));

            if (pStream != nullptr && pStatus >= 200 && pStatus < 300)
            {
                juce::MemoryBlock pBody;
                pStream->readIntoMemoryBlock (pBody);
                if (auto* pObj = juce::JSON::parse (pBody.toString()).getDynamicObject())
                {
                    const auto jStatus = pObj->getProperty ("status").toString().toLowerCase();
                    const auto stage = pObj->getProperty ("stage").toString();
                    if (jStatus == "ready")
                    {
                        result.success = true;
                        result.message = "Trained RVC v2 voice '" + result.voiceName + "' on Modal GPU!";
                        return result;
                    }
                    if (jStatus == "failed")
                    {
                        const auto err = pObj->getProperty ("error").toString();
                        result.message = "Modal training failed: " + (err.isNotEmpty() ? err : stage);
                        return result;
                    }
                    if (onProgress && stage.isNotEmpty())
                        onProgress ("Modal RVC Train: " + stage);
                }
            }

            juce::Thread::sleep (4000);
        }

        result.message = "Training is still running on Modal (job " + result.jobId + "). Click Refresh Voices when ready.";
        return result;
    }

    result.message = result.message.isNotEmpty() ? result.message : "Unexpected upload response status: " + status;
    return result;
}

} // namespace vocalcloner
