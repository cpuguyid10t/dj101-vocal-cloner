#pragma once

#include "VoiceProvider.h"

namespace vocalcloner
{

struct AccountSession
{
    bool signedIn = false;
    juce::String email;
    juce::String token;
    juce::String role;
    int trainsUsed = 0;
    int maxTrains = 0;
    int conversionsUsed = 0;
    int maxConversions = 0;
};

struct VoiceUploadResult
{
    bool success = false;
    bool trainedOnGpu = false;
    juce::String voiceId;
    juce::String voiceName;
    juce::String jobId;
    juce::String message;
    int httpStatus = 0;
};

/**
 * Built-in HTTP client for DJ 101 VocalCloner's 101 Model cloud voice service.
 * Handles in-app account sign-in/registration, private voice listing, vocal conversion,
 * and multi-stem voice training without exposing backend details to users.
 */
class CustomHttpClient final : public IVoiceProvider
{
public:
    juce::String getDisplayName() const override { return "101 Model"; }

    static juce::String deriveBaseUrl (const juce::String& endpointUrl);
    static juce::String extractErrorDetail (const juce::String& responseBody, int httpStatus);
    static bool parseAccountJson (const juce::String& jsonText, AccountSession& outSession);

    static bool registerAccount (const juce::String& endpointUrl,
                                 const juce::String& email,
                                 const juce::String& password,
                                 const juce::String& inviteCode,
                                 AccountSession& outSession,
                                 juce::String& outError);

    static bool loginAccount (const juce::String& endpointUrl,
                              const juce::String& email,
                              const juce::String& password,
                              AccountSession& outSession,
                              juce::String& outError);

    static bool fetchAccountInfo (const juce::String& endpointUrl,
                                  const juce::String& sessionToken,
                                  AccountSession& outSession,
                                  juce::String& outError);

    static void logoutAccount (const juce::String& endpointUrl,
                               const juce::String& sessionToken);

    VoiceListResult fetchVoices (const juce::String& apiKey,
                                 const juce::String& baseUrl) override;

    ConversionResult convertVoice (const ConversionRequest& request) override;

    VoiceUploadResult uploadOrTrainVoice (const juce::String& apiKey,
                                          const juce::String& endpointUrl,
                                          const juce::String& voiceName,
                                          const juce::Array<juce::File>& sourceFiles,
                                          int epochs,
                                          bool startTraining,
                                          std::atomic<bool>* cancelFlag,
                                          std::function<void (const juce::String&)> onProgress);
};

} // namespace vocalcloner
