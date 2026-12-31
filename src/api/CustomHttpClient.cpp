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

juce::String CustomHttpClient::extractErrorDetail (const juce::String& responseBody, int httpStatus)
{
    const auto parsed = juce::JSON::parse (responseBody);
    if (auto* obj = parsed.getDynamicObject())
    {
        const auto detail = obj->getProperty ("detail").toString().trim();
        if (detail.isNotEmpty())
            return detail;
        const auto msg = obj->getProperty ("message").toString().trim();
        if (msg.isNotEmpty())
            return msg;
    }

    if (httpStatus == 401)
        return "Please sign in to your DJ 101 account.";
    if (httpStatus == 403)
        return "Access denied. Check your invite code or account status.";
    if (httpStatus == 429)
        return "Beta usage limit reached. Contact DJ 101 for additional access.";

    const auto snippet = responseBody.trim().substring (0, 200);
    return snippet.isNotEmpty()
               ? ("Request failed (HTTP " + juce::String (httpStatus) + "): " + snippet)
               : ("Request failed (HTTP " + juce::String (httpStatus) + ").");
}

bool CustomHttpClient::parseAccountJson (const juce::String& jsonText, AccountSession& outSession)
{
    const auto parsed = juce::JSON::parse (jsonText);
    auto* root = parsed.getDynamicObject();
    if (root == nullptr)
        return false;

    const auto tok = root->getProperty ("token").toString().trim();
    if (tok.isNotEmpty())
        outSession.token = tok;

    auto* userObj = root->getProperty ("user").getDynamicObject();
    if (userObj == nullptr)
        userObj = root;

    const auto email = userObj->getProperty ("email").toString().trim();
    if (email.isEmpty())
        return false;

    outSession.signedIn = true;
    outSession.email = email;
    outSession.role = userObj->getProperty ("role").toString().trim();
    outSession.trainsUsed = static_cast<int> (userObj->getProperty ("trains_used"));
    outSession.maxTrains = static_cast<int> (userObj->getProperty ("max_trains"));
    outSession.conversionsUsed = static_cast<int> (userObj->getProperty ("conversions_used"));
    outSession.maxConversions = static_cast<int> (userObj->getProperty ("max_conversions"));
    return true;
}

namespace
{
bool postJsonAuthRequest (const juce::String& url,
                          const juce::String& jsonPayload,
                          AccountSession& outSession,
                          juce::String& outError)
{
    int statusCode = 0;
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withHttpRequestCmd ("POST")
                    .withExtraHeaders ("Content-Type: application/json\r\nAccept: application/json")
                    .withConnectionTimeoutMs (20000)
                    .withStatusCode (&statusCode)
                    .withNumRedirectsToFollow (3);

    auto stream = juce::URL (url).withPOSTData (jsonPayload).createInputStream (opts);
    if (stream == nullptr)
    {
        outError = "Could not reach DJ 101 Voice Service. Check your internet connection.";
        return false;
    }

    juce::MemoryBlock body;
    stream->readIntoMemoryBlock (body);
    const auto text = body.toString();

    if (statusCode < 200 || statusCode >= 300)
    {
        outError = CustomHttpClient::extractErrorDetail (text, statusCode);
        return false;
    }

    if (! CustomHttpClient::parseAccountJson (text, outSession) || outSession.token.isEmpty())
    {
        outError = "Unexpected response from DJ 101 Voice Service.";
        return false;
    }

    return true;
}
} // namespace

bool CustomHttpClient::registerAccount (const juce::String& endpointUrl,
                                        const juce::String& email,
                                        const juce::String& password,
                                        const juce::String& inviteCode,
                                        AccountSession& outSession,
                                        juce::String& outError)
{
    const auto root = deriveBaseUrl (endpointUrl);
    if (root.isEmpty())
    {
        outError = "101 Model service is not configured in this build.";
        return false;
    }

    auto obj = std::make_unique<juce::DynamicObject>();
    obj->setProperty ("email", email.trim());
    obj->setProperty ("password", password);
    obj->setProperty ("invite_code", inviteCode.trim());
    const auto payload = juce::JSON::toString (juce::var (obj.release()), true);

    return postJsonAuthRequest (root + "/auth/register", payload, outSession, outError);
}

bool CustomHttpClient::loginAccount (const juce::String& endpointUrl,
                                     const juce::String& email,
                                     const juce::String& password,
                                     AccountSession& outSession,
                                     juce::String& outError)
{
    const auto root = deriveBaseUrl (endpointUrl);
    if (root.isEmpty())
    {
        outError = "101 Model service is not configured in this build.";
        return false;
    }

    auto obj = std::make_unique<juce::DynamicObject>();
    obj->setProperty ("email", email.trim());
    obj->setProperty ("password", password);
    const auto payload = juce::JSON::toString (juce::var (obj.release()), true);

    return postJsonAuthRequest (root + "/auth/login", payload, outSession, outError);
}

bool CustomHttpClient::fetchAccountInfo (const juce::String& endpointUrl,
                                         const juce::String& sessionToken,
                                         AccountSession& outSession,
                                         juce::String& outError)
{
    const auto root = deriveBaseUrl (endpointUrl);
    if (root.isEmpty() || sessionToken.trim().isEmpty())
    {
        outError = "Please sign in to your DJ 101 account.";
        return false;
    }

    int statusCode = 0;
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withExtraHeaders ("Accept: application/json\r\nAuthorization: Bearer " + sessionToken.trim())
                    .withConnectionTimeoutMs (15000)
                    .withStatusCode (&statusCode);

    auto stream = juce::URL (root + "/auth/me").createInputStream (opts);
    if (stream == nullptr)
    {
        outError = "Could not reach DJ 101 Voice Service.";
        return false;
    }

    juce::MemoryBlock body;
    stream->readIntoMemoryBlock (body);
    if (statusCode < 200 || statusCode >= 300)
    {
        outError = extractErrorDetail (body.toString(), statusCode);
        return false;
    }

    outSession.token = sessionToken.trim();
    if (! parseAccountJson (body.toString(), outSession))
    {
        outError = "Invalid account response.";
        return false;
    }

    return true;
}

void CustomHttpClient::logoutAccount (const juce::String& endpointUrl,
                                      const juce::String& sessionToken)
{
    const auto root = deriveBaseUrl (endpointUrl);
    if (root.isEmpty() || sessionToken.trim().isEmpty())
        return;

    int statusCode = 0;
    auto opts = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                    .withHttpRequestCmd ("POST")
                    .withExtraHeaders ("Accept: application/json\r\nAuthorization: Bearer " + sessionToken.trim())
                    .withConnectionTimeoutMs (8000)
                    .withStatusCode (&statusCode);

    auto stream = juce::URL (root + "/auth/logout").withPOSTData ("{}").createInputStream (opts);
    juce::ignoreUnused (stream);
}

VoiceListResult CustomHttpClient::fetchVoices (const juce::String& apiKey, const juce::String& baseUrl)
{
    VoiceListResult result;
    const auto root = deriveBaseUrl (baseUrl);
    if (root.isEmpty())
    {
        result.errorMessage = "101 Model service is not configured in this build.";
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
        result.errorMessage = "Could not connect to DJ 101 Voice Service.";
        return result;
    }

    juce::MemoryBlock body;
    stream->readIntoMemoryBlock (body);
    result.httpStatus = statusCode;

    if (statusCode == 401 || statusCode == 403)
    {
        result.errorMessage = extractErrorDetail (body.toString(), statusCode);
        return result;
    }
    if (statusCode < 200 || statusCode >= 300)
    {
        result.errorMessage = extractErrorDetail (body.toString(), statusCode);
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
                const auto scope = obj->getProperty ("scope").toString().toLowerCase();
                info.category = (scope == "shared") ? "DJ 101 Library" : "My Voice";
                info.isCustomClone = (scope != "shared");
                if (info.id.isNotEmpty())
                    result.voices.push_back (std::move (info));
            }
            else if (item.isString())
            {
                result.voices.push_back ({ item.toString(), item.toString(), "101 Model", true });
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
        result.errorMessage = "101 Model service is not configured in this build.";
        return result;
    }
    if (request.apiKey.trim().isEmpty())
    {
        result.errorMessage = "Please sign in to your DJ 101 account before cloning.";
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
        request.onProgress ("Encoding vocal take for 101 Model...");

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
        request.onProgress ("Running 101 Model voice conversion...");

    juce::String headers = form.getContentTypeHeader() + "\r\nAccept: audio/wav, audio/mpeg, application/json";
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
        result.errorMessage = "Could not connect to DJ 101 Voice Service.";
        return result;
    }

    juce::MemoryBlock respData;
    stream->readIntoMemoryBlock (respData);
    result.httpStatus = statusCode;

    if (statusCode < 200 || statusCode >= 300)
    {
        result.errorMessage = extractErrorDetail (respData.toString(), statusCode);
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
                    result.errorMessage = "Failed to download converted vocal audio.";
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
        result.errorMessage = "Failed to decode converted audio: " + decodeErr;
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
        result.message = "101 Model service is not configured in this build.";
        return result;
    }
    if (apiKey.trim().isEmpty())
    {
        result.message = "Please sign in to your DJ 101 account before training a voice.";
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
        onProgress ("Uploading " + juce::String (addedCount) + " file(s) to 101 Model...");

    juce::String headers = form.getContentTypeHeader() + "\r\nAccept: application/json";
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
        result.message = "Could not connect to DJ 101 Voice Service.";
        return result;
    }

    juce::MemoryBlock respBody;
    stream->readIntoMemoryBlock (respBody);
    result.httpStatus = statusCode;

    if (statusCode < 200 || statusCode >= 300)
    {
        result.message = extractErrorDetail (respBody.toString(), statusCode);
        return result;
    }

    const auto parsed = juce::JSON::parse (respBody.toString());
    auto* obj = parsed.getDynamicObject();
    if (obj == nullptr)
    {
        result.message = "Invalid response from DJ 101 Voice Service.";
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
        const juce::String pollHeaders = "Accept: application/json\r\nAuthorization: Bearer " + apiKey.trim();

        for (int poll = 0; poll < 675; ++poll)
        {
            if (cancelFlag != nullptr && cancelFlag->load (std::memory_order_acquire))
            {
                result.message = "Stopped watching training (continues in cloud; click Refresh Voices later).";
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
                        result.message = "Trained 101 Model voice '" + result.voiceName + "'!";
                        return result;
                    }
                    if (jStatus == "failed")
                    {
                        const auto err = pObj->getProperty ("error").toString();
                        result.message = "101 Model training failed: " + (err.isNotEmpty() ? err : stage);
                        return result;
                    }
                    if (onProgress && stage.isNotEmpty())
                        onProgress ("101 Model Train: " + stage);
                }
            }

            juce::Thread::sleep (4000);
        }

        result.message = "Training is still running. Click Refresh Voices when ready.";
        return result;
    }

    result.message = result.message.isNotEmpty() ? result.message : "Unexpected upload response status: " + status;
    return result;
}

} // namespace vocalcloner
