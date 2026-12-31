#pragma once

#include "api/CustomHttpClient.h"
#include "api/ElevenLabsClient.h"
#include "api/KitsAiClient.h"
#include "dsp/ClipEngine.h"
#include "dsp/PitchCorrector.h"
#include "dsp/TrackDeck.h"
#include "util/SecureSettings.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <atomic>
#include <functional>
#include <memory>
#include <vector>

class VocalClonerAudioProcessor final : public juce::AudioProcessor,
                                        private juce::Timer
{
public:
    VocalClonerAudioProcessor();
    ~VocalClonerAudioProcessor() override;

    // AudioProcessor overrides
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    using AudioProcessor::processBlock;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "DJ 101 VocalCloner"; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // Parameter Tree
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();
    juce::AudioProcessorValueTreeState apvts;

    // Parameter IDs
    struct ParamIDs
    {
        static constexpr const char* dryWet = "dryWet";
        static constexpr const char* outputGain = "outputGain";
        static constexpr const char* bypassClips = "bypassClips";
        static constexpr const char* pitchEnabled = "pitchEnabled";
        static constexpr const char* pitchLive = "pitchLive";
        static constexpr const char* pitchKey = "pitchKey";
        static constexpr const char* pitchScale = "pitchScale";
        static constexpr const char* pitchStrength = "pitchStrength";
        static constexpr const char* pitchRetuneMs = "pitchRetuneMs";
        static constexpr const char* provider = "provider";
        static constexpr const char* pitchShift = "pitchShift";
        static constexpr const char* conversionStrength = "conversionStrength";
        static constexpr const char* modelVolumeMix = "modelVolumeMix";
        static constexpr const char* removeNoise = "removeNoise";
        static constexpr const char* expressiveSinging = "expressiveSinging";
        static constexpr const char* punchFadeMs = "punchFadeMs";
    };

    // High-level actions invoked by the UI (message thread)
    void startRecordingOrArm (bool autoPunchWithDawTransport);
    int stopRecording();
    bool isRecording() const { return clipEngine.isRecording(); }
    bool isArmedWaitingForDaw() const { return armedWaitingForDaw.load (std::memory_order_acquire); }

    int importAudioFile (const juce::File& file, juce::String& outError);
    bool loadBackingTrackFile (const juce::File& file, juce::String& outError);
    bool exportClipToWav (int clipId, vocalcloner::AuditionSource source, const juce::File& targetFile, juce::String& outError);
    bool exportMixdownToWav (const juce::File& targetFile, juce::String& outError);
    bool isStandaloneMode() const { return wrapperType == wrapperType_Standalone; }

    void previewPitchCorrectionAsync (int clipId);
    void convertClipAsync (int clipId);
    void uploadOrTrainCustomVoiceAsync (const juce::String& voiceName,
                                        const juce::Array<juce::File>& files,
                                        int epochs = 200,
                                        bool startTraining = true);
    void cancelActiveJob();
    void refreshVoicesAsync();

    // In-app DJ 101 Account (for 101 Model — completely hides backend URL/details)
    void loginAccountAsync (const juce::String& email, const juce::String& password);
    void registerAccountAsync (const juce::String& email, const juce::String& password, const juce::String& inviteCode);
    void logoutAccountAsync();
    void refreshAccountAsync();
    bool isAccountSignedIn() const { return accountSession.signedIn && accountSession.token.isNotEmpty(); }
    const vocalcloner::AccountSession& getAccountSession() const { return accountSession; }
    juce::String get101ServiceBaseUrl() const;

    bool isBusy() const { return workerBusy.load (std::memory_order_acquire); }

    // Settings & voice selection
    vocalcloner::ProviderType getCurrentProvider() const;
    vocalcloner::PitchCorrectionSettings getCurrentPitchSettings() const;
    vocalcloner::LocalUserConfig& getUserConfig() { return userConfig; }
    const vocalcloner::LocalUserConfig& getUserConfig() const { return userConfig; }
    void saveUserConfig();

    juce::String getActiveApiKey() const;
    void setActiveApiKey (const juce::String& key);
    juce::String getActiveBaseUrl() const;

    const std::vector<vocalcloner::VoiceInfo>& getAvailableVoices() const { return availableVoices; }
    juce::String getSelectedVoiceId() const { return selectedVoiceId; }
    juce::String getSelectedVoiceName() const { return selectedVoiceName; }
    void setSelectedVoice (const juce::String& voiceId, const juce::String& voiceName);

    int getSelectedClipId() const { return selectedClipId; }
    void setSelectedClipId (int clipId);

    juce::String getGlobalStatusText() const { return globalStatusText; }
    bool isGlobalStatusError() const { return globalStatusIsError; }

    vocalcloner::ClipEngine& getClipEngine() { return clipEngine; }
    const vocalcloner::ClipEngine& getClipEngine() const { return clipEngine; }
    vocalcloner::TrackDeck& getTrackDeck() { return trackDeck; }
    const vocalcloner::TrackDeck& getTrackDeck() const { return trackDeck; }
    const vocalcloner::LivePitchTelemetry& getLiveTelemetry() const { return liveTelemetry; }
    double getHostSampleRate() const { return currentSampleRate; }

    // UI notification callback (called on message thread)
    std::function<void()> onStateChanged;

private:
    void timerCallback() override;
    void setStatus (const juce::String& text, bool isError = false);
    void notifyUI();
    std::unique_ptr<vocalcloner::IVoiceProvider> createProvider (vocalcloner::ProviderType type) const;

    double currentSampleRate = 44100.0;
    int currentBlockSize = 512;

    vocalcloner::ClipEngine clipEngine;
    vocalcloner::TrackDeck trackDeck;
    vocalcloner::RealtimePitchProcessor realtimePitch;
    vocalcloner::LivePitchTelemetry liveTelemetry;

    vocalcloner::LocalUserConfig userConfig;
    vocalcloner::AccountSession accountSession;
    std::vector<vocalcloner::VoiceInfo> availableVoices;
    juce::String selectedVoiceId;
    juce::String selectedVoiceName;
    int selectedClipId = 0;

    // Transport punch-in tracking
    std::atomic<bool> lastHostIsPlaying { false };
    std::atomic<int64_t> lastHostSamplePos { 0 };
    std::atomic<bool> armedWaitingForDaw { false };
    std::atomic<bool> autoPunchActive { false };
    bool wasHostPlayingOnTimer = false;

    // Background worker for network & offline TD-PSOLA jobs
    juce::ThreadPool workerPool { 1 };
    std::atomic<bool> workerBusy { false };
    std::atomic<bool> cancelFlag { false };

    juce::String globalStatusText { "Ready - Sign in to your DJ 101 account, load a track, train a 101 Model voice, or hit REC / PUNCH." };
    bool globalStatusIsError = false;

    // Lifetime guard for async UI callbacks
    std::shared_ptr<std::atomic<bool>> aliveFlag = std::make_shared<std::atomic<bool>> (true);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalClonerAudioProcessor)
};
