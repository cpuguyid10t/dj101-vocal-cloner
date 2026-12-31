#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "util/AudioFileIO.h"
#include "DJ101BuildConfig.h"

#include <cmath>

#ifndef DJ101_DEFAULT_SERVER_URL
 #define DJ101_DEFAULT_SERVER_URL ""
#endif

VocalClonerAudioProcessor::VocalClonerAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    userConfig = vocalcloner::SecureSettings::load();
    if (userConfig.dj101SessionToken.isNotEmpty())
    {
        accountSession.signedIn = true;
        accountSession.email = userConfig.dj101AccountEmail;
        accountSession.token = userConfig.dj101SessionToken;
        if (get101ServiceBaseUrl().isNotEmpty())
            refreshAccountAsync();
    }
    startTimer (25);
}

VocalClonerAudioProcessor::~VocalClonerAudioProcessor()
{
    aliveFlag->store (false, std::memory_order_release);
    cancelFlag.store (true, std::memory_order_release);
    stopTimer();
    workerPool.removeAllJobs (true, 4000);
}

juce::AudioProcessorValueTreeState::ParameterLayout VocalClonerAudioProcessor::createParameterLayout()
{
    std::vector<std::unique_ptr<juce::RangedAudioParameter>> params;

    auto pctAttrs = juce::AudioParameterFloatAttributes()
                        .withStringFromValueFunction ([] (float v, int) { return juce::String (static_cast<int> (std::round (v * 100.0f))) + "%"; });

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ParamIDs::dryWet, 1 }, "Dry / Wet",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 1.0f, pctAttrs));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ParamIDs::outputGain, 1 }, "Output Gain",
        juce::NormalisableRange<float> (-24.0f, 12.0f, 0.1f), 0.0f));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { ParamIDs::bypassClips, 1 }, "Bypass Clones", false));

    // Optional Pitch Correction
    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { ParamIDs::pitchEnabled, 1 }, "Pitch Correction", false));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { ParamIDs::pitchLive, 1 }, "Live Monitor Tune", false));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { ParamIDs::pitchKey, 1 }, "Key",
        vocalcloner::PitchCorrector::getKeyNames(), 0));

    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { ParamIDs::pitchScale, 1 }, "Scale",
        vocalcloner::PitchCorrector::getScaleNames(), 1)); // Major

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ParamIDs::pitchStrength, 1 }, "Pitch Strength",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.85f, pctAttrs));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ParamIDs::pitchRetuneMs, 1 }, "Retune Speed",
        juce::NormalisableRange<float> (5.0f, 150.0f, 1.0f, 0.6f), 25.0f));

    // Voice Conversion (defaults to 101 Model so beta testers land directly on built-in DJ 101 sign-in)
    params.push_back (std::make_unique<juce::AudioParameterChoice> (
        juce::ParameterID { ParamIDs::provider, 1 }, "Provider",
        juce::StringArray { "Kits AI (Singing)", "ElevenLabs", "101 Model" }, 2));

    params.push_back (std::make_unique<juce::AudioParameterInt> (
        juce::ParameterID { ParamIDs::pitchShift, 1 }, "Pitch Shift", -12, 12, 0));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ParamIDs::conversionStrength, 1 }, "Clone Strength",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.60f, pctAttrs));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ParamIDs::modelVolumeMix, 1 }, "Model Mix",
        juce::NormalisableRange<float> (0.0f, 1.0f, 0.01f), 0.50f, pctAttrs));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { ParamIDs::removeNoise, 1 }, "Remove Noise", false));

    params.push_back (std::make_unique<juce::AudioParameterBool> (
        juce::ParameterID { ParamIDs::expressiveSinging, 1 }, "Expressive Singing", true));

    params.push_back (std::make_unique<juce::AudioParameterFloat> (
        juce::ParameterID { ParamIDs::punchFadeMs, 1 }, "Punch Crossfade",
        juce::NormalisableRange<float> (5.0f, 150.0f, 1.0f), 25.0f));

    return { params.begin(), params.end() };
}

void VocalClonerAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    currentSampleRate = (sampleRate > 0.0) ? sampleRate : 44100.0;
    currentBlockSize = std::max (64, samplesPerBlock);

    const int channels = std::max (1, std::max (getTotalNumInputChannels(), getTotalNumOutputChannels()));
    clipEngine.prepare (currentSampleRate, currentBlockSize, channels);
    trackDeck.prepare (currentSampleRate);
    realtimePitch.prepare (currentSampleRate, currentBlockSize, channels);
}

void VocalClonerAudioProcessor::releaseResources()
{
    clipEngine.reset();
    trackDeck.reset();
    realtimePitch.reset();
}

bool VocalClonerAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto outSet = layouts.getMainOutputChannelSet();
    if (outSet != juce::AudioChannelSet::mono() && outSet != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.getMainInputChannelSet() != outSet)
        return false;

    return true;
}

vocalcloner::ProviderType VocalClonerAudioProcessor::getCurrentProvider() const
{
    return vocalcloner::ProviderType::CustomHttp;
}

vocalcloner::PitchCorrectionSettings VocalClonerAudioProcessor::getCurrentPitchSettings() const
{
    vocalcloner::PitchCorrectionSettings s;
    s.enabled = apvts.getRawParameterValue (ParamIDs::pitchEnabled)->load() > 0.5f;
    s.liveMonitorCorrection = apvts.getRawParameterValue (ParamIDs::pitchLive)->load() > 0.5f;
    s.keyRoot = static_cast<int> (apvts.getRawParameterValue (ParamIDs::pitchKey)->load());
    s.scale = static_cast<vocalcloner::ScaleType> (static_cast<int> (apvts.getRawParameterValue (ParamIDs::pitchScale)->load()));
    s.strength = apvts.getRawParameterValue (ParamIDs::pitchStrength)->load();
    s.retuneSpeedMs = apvts.getRawParameterValue (ParamIDs::pitchRetuneMs)->load();
    return s;
}

void VocalClonerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midiMessages)
{
    juce::ignoreUnused (midiMessages);
    juce::ScopedNoDenormals noDenormals;

    const int totalNumInputChannels = getTotalNumInputChannels();
    const int totalNumOutputChannels = getTotalNumOutputChannels();
    for (int i = totalNumInputChannels; i < totalNumOutputChannels; ++i)
        buffer.clear (i, 0, buffer.getNumSamples());

    bool hostIsPlaying = false;
    int64_t hostSamplePos = 0;

    if (auto* hostPlayHead = getPlayHead())
    {
        if (const auto pos = hostPlayHead->getPosition())
        {
            hostIsPlaying = pos->getIsPlaying();
            if (const auto s = pos->getTimeInSamples())
                hostSamplePos = *s;
        }
    }

    lastHostIsPlaying.store (hostIsPlaying, std::memory_order_relaxed);
    lastHostSamplePos.store (hostSamplePos, std::memory_order_relaxed);

    // Real-time pitch detection (always feeds live tuner) + optional live monitor pitch correction
    const auto pitchSettings = getCurrentPitchSettings();
    realtimePitch.processBlock (buffer, pitchSettings, liveTelemetry);

    const float dryWet = apvts.getRawParameterValue (ParamIDs::dryWet)->load();
    const float gainDb = apvts.getRawParameterValue (ParamIDs::outputGain)->load();
    const float gainLin = juce::Decibels::decibelsToGain (gainDb);
    const bool bypass = apvts.getRawParameterValue (ParamIDs::bypassClips)->load() > 0.5f;

    // Standalone Studio Track Deck mode (when DAW host transport is not running)
    if (! hostIsPlaying && trackDeck.isPlaying())
    {
        if (clipEngine.isRecording())
        {
            // Capture clean dry mic input FIRST so the backing track never bleeds into the vocal punch-in
            const int64_t recPos = trackDeck.getPlayheadSample();
            clipEngine.captureInputOnly (buffer, true, recPos);

            // Mix loaded backing track onto the output so the singer hears the track while recording
            trackDeck.renderBlock (buffer, true);
            if (std::abs (gainLin - 1.0f) > 1e-4f)
                buffer.applyGain (gainLin);
        }
        else
        {
            // Play loaded track + all enabled cloned punch-ins locked to the TrackDeck timeline
            const int64_t deckPos = trackDeck.renderBlock (buffer, false);
            clipEngine.processAudio (buffer,
                                     true,
                                     deckPos,
                                     dryWet,
                                     gainLin,
                                     bypass,
                                     ! trackDeck.isReplaceMode(),
                                     true);
        }
        return;
    }

    clipEngine.processAudio (buffer, hostIsPlaying, hostSamplePos, dryWet, gainLin, bypass, false, false);
}

void VocalClonerAudioProcessor::timerCallback()
{
    clipEngine.drainRecordFifo();

    const bool hostPlayingNow = lastHostIsPlaying.load (std::memory_order_relaxed);
    const int64_t hostSample = lastHostSamplePos.load (std::memory_order_relaxed);

    // Auto-punch on DAW transport start/stop when armed
    if (armedWaitingForDaw.load (std::memory_order_acquire) && hostPlayingNow)
    {
        armedWaitingForDaw.store (false, std::memory_order_release);
        autoPunchActive.store (true, std::memory_order_release);
        clipEngine.startRecording (hostSample);
        setStatus ("Punch-in recording at " + juce::String (static_cast<double> (hostSample) / currentSampleRate, 2) + "s...");
    }
    else if (autoPunchActive.load (std::memory_order_acquire) && wasHostPlayingOnTimer && ! hostPlayingNow && clipEngine.isRecording())
    {
        autoPunchActive.store (false, std::memory_order_release);
        stopRecording();
    }

    wasHostPlayingOnTimer = hostPlayingNow;
}

void VocalClonerAudioProcessor::startRecordingOrArm (bool autoPunchWithDawTransport)
{
    if (clipEngine.isRecording())
        return;

    const bool hostPlaying = lastHostIsPlaying.load (std::memory_order_relaxed);
    const int64_t hostSample = lastHostSamplePos.load (std::memory_order_relaxed);

    // Standalone Studio Deck overdub punch-in: roll the loaded track automatically from current playhead!
    if (! hostPlaying && trackDeck.hasTrack())
    {
        armedWaitingForDaw.store (false, std::memory_order_release);
        autoPunchActive.store (false, std::memory_order_release);
        const int64_t anchor = trackDeck.getPlayheadSample();
        clipEngine.startRecording (anchor);
        trackDeck.play();
        setStatus ("Punch-in recording over \"" + trackDeck.getTrackName() + "\" at "
                   + juce::String (static_cast<double> (anchor) / currentSampleRate, 2) + "s...");
        notifyUI();
        return;
    }

    if (autoPunchWithDawTransport && wrapperType != wrapperType_Standalone && ! hostPlaying)
    {
        armedWaitingForDaw.store (true, std::memory_order_release);
        setStatus ("Armed for punch-in - press Play in your DAW to capture vocal...");
        notifyUI();
        return;
    }

    armedWaitingForDaw.store (false, std::memory_order_release);
    autoPunchActive.store (autoPunchWithDawTransport && hostPlaying, std::memory_order_release);
    clipEngine.startRecording (hostPlaying ? hostSample : 0);
    setStatus ("Recording vocal take...");
    notifyUI();
}

int VocalClonerAudioProcessor::stopRecording()
{
    armedWaitingForDaw.store (false, std::memory_order_release);
    autoPunchActive.store (false, std::memory_order_release);

    if (trackDeck.isPlaying())
        trackDeck.pause();

    if (! clipEngine.isRecording())
    {
        setStatus ("Disarmed.");
        notifyUI();
        return 0;
    }

    const int newId = clipEngine.stopRecordingAndCommitClip();
    if (newId > 0)
    {
        const float fadeMs = apvts.getRawParameterValue (ParamIDs::punchFadeMs)->load();
        clipEngine.setClipFadeMs (newId, fadeMs, fadeMs);
        selectedClipId = newId;
        setStatus ("Captured take #" + juce::String (newId) + ". Ready to tune or clone.");
    }
    else
    {
        setStatus ("Recording was too short (< 0.1s) - discarded.", true);
    }

    notifyUI();
    return newId;
}

int VocalClonerAudioProcessor::importAudioFile (const juce::File& file, juce::String& outError)
{
    juce::AudioBuffer<float> loaded;
    if (! vocalcloner::AudioFileIO::readAudioFile (file, loaded, currentSampleRate, nullptr, &outError))
    {
        setStatus ("Import failed: " + outError, true);
        notifyUI();
        return 0;
    }

    const int64_t anchor = lastHostIsPlaying.load (std::memory_order_relaxed)
                               ? lastHostSamplePos.load (std::memory_order_relaxed)
                               : (trackDeck.hasTrack() ? trackDeck.getPlayheadSample() : 0);
    const int newId = clipEngine.addImportedClip (file.getFileNameWithoutExtension(), loaded, currentSampleRate, anchor);
    if (newId > 0)
    {
        const float fadeMs = apvts.getRawParameterValue (ParamIDs::punchFadeMs)->load();
        clipEngine.setClipFadeMs (newId, fadeMs, fadeMs);
        selectedClipId = newId;
        setStatus ("Imported \"" + file.getFileName() + "\" (" + juce::String (static_cast<double> (loaded.getNumSamples()) / currentSampleRate, 2) + "s).");
    }

    notifyUI();
    return newId;
}

bool VocalClonerAudioProcessor::loadBackingTrackFile (const juce::File& file, juce::String& outError)
{
    juce::AudioBuffer<float> loaded;
    if (! vocalcloner::AudioFileIO::readAudioFile (file, loaded, currentSampleRate, nullptr, &outError))
    {
        setStatus ("Track load failed: " + outError, true);
        notifyUI();
        return false;
    }

    trackDeck.loadTrack (file.getFileNameWithoutExtension(), loaded, currentSampleRate);
    const double secs = static_cast<double> (loaded.getNumSamples()) / currentSampleRate;
    setStatus ("Loaded track \"" + file.getFileName() + "\" (" + juce::String (secs, 1) + "s) - click waveform to set punch-in point.");
    notifyUI();
    return true;
}

bool VocalClonerAudioProcessor::exportClipToWav (int clipId,
                                                 vocalcloner::AuditionSource source,
                                                 const juce::File& targetFile,
                                                 juce::String& outError)
{
    const auto* clip = clipEngine.findClip (clipId);
    if (clip == nullptr)
    {
        outError = "No clip selected to export.";
        return false;
    }

    auto audio = clip->getAudioForSource (source);
    if (audio == nullptr)
    {
        outError = "Selected clip has no audio.";
        return false;
    }

    const bool ok = vocalcloner::AudioFileIO::writeWavFile (targetFile, *audio, currentSampleRate, 24, &outError);
    setStatus (ok ? ("Exported WAV: " + targetFile.getFileName()) : ("Export failed: " + outError), ! ok);
    notifyUI();
    return ok;
}

bool VocalClonerAudioProcessor::exportMixdownToWav (const juce::File& targetFile, juce::String& outError)
{
    const float dryWet = apvts.getRawParameterValue (ParamIDs::dryWet)->load();
    const float gainLin = juce::Decibels::decibelsToGain (apvts.getRawParameterValue (ParamIDs::outputGain)->load());

    auto mix = vocalcloner::TrackDeck::renderMixdown (trackDeck, clipEngine, dryWet, gainLin);
    if (mix.getNumSamples() <= 0)
    {
        outError = "Load a backing track or clone a vocal clip before exporting mixdown.";
        setStatus (outError, true);
        notifyUI();
        return false;
    }

    const bool ok = vocalcloner::AudioFileIO::writeWavFile (targetFile, mix, currentSampleRate, 24, &outError);
    setStatus (ok ? ("Exported Master Mixdown: " + targetFile.getFileName()) : ("Mixdown export failed: " + outError), ! ok);
    notifyUI();
    return ok;
}

std::unique_ptr<vocalcloner::IVoiceProvider> VocalClonerAudioProcessor::createProvider (vocalcloner::ProviderType type) const
{
    switch (type)
    {
        case vocalcloner::ProviderType::KitsAi:     return std::make_unique<vocalcloner::KitsAiClient>();
        case vocalcloner::ProviderType::ElevenLabs: return std::make_unique<vocalcloner::ElevenLabsClient>();
        case vocalcloner::ProviderType::CustomHttp: return std::make_unique<vocalcloner::CustomHttpClient>();
    }
    return std::make_unique<vocalcloner::KitsAiClient>();
}

void VocalClonerAudioProcessor::saveUserConfig()
{
    vocalcloner::SecureSettings::save (userConfig);
}

juce::String VocalClonerAudioProcessor::get101ServiceBaseUrl() const
{
    if (userConfig.customEndpointUrl.trim().isNotEmpty())
        return userConfig.customEndpointUrl.trim();

    const auto envUrl = juce::SystemStats::getEnvironmentVariable ("DJ101_SERVER_URL", {}).trim();
    if (envUrl.isNotEmpty())
        return envUrl;

    return juce::String (DJ101_DEFAULT_SERVER_URL).trim();
}

juce::String VocalClonerAudioProcessor::getActiveApiKey() const
{
    switch (getCurrentProvider())
    {
        case vocalcloner::ProviderType::KitsAi:     return userConfig.kitsApiKey;
        case vocalcloner::ProviderType::ElevenLabs: return userConfig.elevenLabsApiKey;
        case vocalcloner::ProviderType::CustomHttp:
            return userConfig.dj101SessionToken.isNotEmpty() ? userConfig.dj101SessionToken : userConfig.customApiKey;
    }
    return {};
}

void VocalClonerAudioProcessor::setActiveApiKey (const juce::String& key)
{
    switch (getCurrentProvider())
    {
        case vocalcloner::ProviderType::KitsAi:     userConfig.kitsApiKey = key.trim(); break;
        case vocalcloner::ProviderType::ElevenLabs: userConfig.elevenLabsApiKey = key.trim(); break;
        case vocalcloner::ProviderType::CustomHttp: userConfig.customApiKey = key.trim(); break;
    }
    saveUserConfig();
}

juce::String VocalClonerAudioProcessor::getActiveBaseUrl() const
{
    switch (getCurrentProvider())
    {
        case vocalcloner::ProviderType::KitsAi:     return userConfig.kitsBaseUrl;
        case vocalcloner::ProviderType::ElevenLabs: return userConfig.elevenLabsBaseUrl;
        case vocalcloner::ProviderType::CustomHttp: return get101ServiceBaseUrl();
    }
    return {};
}

void VocalClonerAudioProcessor::setSelectedVoice (const juce::String& voiceId, const juce::String& voiceName)
{
    selectedVoiceId = voiceId.trim();
    selectedVoiceName = voiceName.trim().isNotEmpty() ? voiceName.trim() : selectedVoiceId;
    notifyUI();
}

void VocalClonerAudioProcessor::setSelectedClipId (int clipId)
{
    selectedClipId = clipId;
    notifyUI();
}

void VocalClonerAudioProcessor::refreshVoicesAsync()
{
    if (workerBusy.exchange (true, std::memory_order_acq_rel))
        return;

    const auto providerType = getCurrentProvider();
    const auto apiKey = getActiveApiKey();
    const auto baseUrl = getActiveBaseUrl();
    auto alive = aliveFlag;

    setStatus ("Fetching voices from " + createProvider (providerType)->getDisplayName() + "...");
    notifyUI();

    workerPool.addJob ([this, alive, providerType, apiKey, baseUrl]()
    {
        auto client = createProvider (providerType);
        auto res = client->fetchVoices (apiKey, baseUrl);

        juce::MessageManager::callAsync ([this, alive, res = std::move (res)]() mutable
        {
            if (! alive->load (std::memory_order_acquire))
                return;

            workerBusy.store (false, std::memory_order_release);

            if (res.success)
            {
                availableVoices = std::move (res.voices);
                if (selectedVoiceId.isEmpty() && ! availableVoices.empty())
                {
                    selectedVoiceId = availableVoices.front().id;
                    selectedVoiceName = availableVoices.front().name;
                }
                setStatus ("Loaded " + juce::String (availableVoices.size()) + " voices.");
            }
            else
            {
                setStatus (res.errorMessage, true);
            }
            notifyUI();
        });
    });
}

void VocalClonerAudioProcessor::previewPitchCorrectionAsync (int clipId)
{
    if (workerBusy.exchange (true, std::memory_order_acq_rel))
        return;

    const auto* clip = clipEngine.findClip (clipId);
    if (clip == nullptr || clip->rawAudio == nullptr)
    {
        workerBusy.store (false, std::memory_order_release);
        setStatus ("Select or record a vocal clip first.", true);
        notifyUI();
        return;
    }

    auto rawCopy = std::make_shared<juce::AudioBuffer<float>> (*clip->rawAudio);
    auto settings = getCurrentPitchSettings();
    settings.enabled = true; // explicitly previewing pitch fix
    const double sr = currentSampleRate;
    auto alive = aliveFlag;

    setStatus ("Applying TD-PSOLA pitch correction...");
    notifyUI();

    workerPool.addJob ([this, alive, clipId, rawCopy, settings, sr]()
    {
        vocalcloner::PitchAnalysisReport report;
        vocalcloner::PitchCorrector::processOffline (*rawCopy, sr, settings, &report);

        const juce::String summary = report.voicedFrames > 0
            ? ("Pitch fixed: avg " + juce::String (report.averageCorrectionCents, 1) + "c (max "
               + juce::String (report.maxCorrectionCents, 0) + "c) in "
               + vocalcloner::PitchCorrector::getKeyNames()[settings.keyRoot] + " "
               + vocalcloner::PitchCorrector::getScaleNames()[static_cast<int> (settings.scale)])
            : "No voiced pitch detected";

        juce::MessageManager::callAsync ([this, alive, clipId, rawCopy, summary]()
        {
            if (! alive->load (std::memory_order_acquire))
                return;

            workerBusy.store (false, std::memory_order_release);
            clipEngine.setClipTunedAudio (clipId, rawCopy, summary);
            setStatus (summary + " - click Audition (Tuned Dry) to listen.");
            notifyUI();
        });
    });
}

void VocalClonerAudioProcessor::convertClipAsync (int clipId)
{
    if (workerBusy.exchange (true, std::memory_order_acq_rel))
        return;

    const auto* clip = clipEngine.findClip (clipId);
    if (clip == nullptr || clip->rawAudio == nullptr)
    {
        workerBusy.store (false, std::memory_order_release);
        setStatus ("Record or load a vocal take before cloning.", true);
        notifyUI();
        return;
    }

    cancelFlag.store (false, std::memory_order_release);

    const auto providerType = getCurrentProvider();
    const auto pitchSettings = getCurrentPitchSettings();
    const auto apiKey = getActiveApiKey();
    const auto baseUrl = getActiveBaseUrl();
    const auto voiceId = selectedVoiceId;
    const auto voiceLabel = selectedVoiceName.isNotEmpty() ? selectedVoiceName : voiceId;
    const auto outFormat = userConfig.elevenLabsOutputFormat;
    const int pitchShift = static_cast<int> (apvts.getRawParameterValue (ParamIDs::pitchShift)->load());
    const float convStrength = apvts.getRawParameterValue (ParamIDs::conversionStrength)->load();
    const float modelMix = apvts.getRawParameterValue (ParamIDs::modelVolumeMix)->load();
    const bool removeNoise = apvts.getRawParameterValue (ParamIDs::removeNoise)->load() > 0.5f;
    const bool expressive = apvts.getRawParameterValue (ParamIDs::expressiveSinging)->load() > 0.5f;
    const double sr = currentSampleRate;

    auto inputCopy = std::make_shared<juce::AudioBuffer<float>> (*clip->rawAudio);
    auto alive = aliveFlag;

    clipEngine.setClipConverting (clipId, "Starting conversion...");
    setStatus ("Preparing vocal for " + createProvider (providerType)->getDisplayName() + "...");
    notifyUI();

    workerPool.addJob ([this, alive, clipId, inputCopy, pitchSettings, providerType, apiKey, baseUrl,
                        voiceId, voiceLabel, outFormat, pitchShift, convStrength, modelMix, removeNoise, expressive, sr]()
    {
        auto postProgress = [this, alive, clipId] (const juce::String& msg)
        {
            juce::MessageManager::callAsync ([this, alive, clipId, msg]()
            {
                if (! alive->load (std::memory_order_acquire))
                    return;
                clipEngine.setClipConverting (clipId, msg);
                setStatus (msg);
                notifyUI();
            });
        };

        // Optional pre-upload TD-PSOLA pitch correction
        std::shared_ptr<const juce::AudioBuffer<float>> tunedResult;
        juce::String pitchSummary;
        if (pitchSettings.enabled && pitchSettings.strength > 0.001f)
        {
            postProgress ("Auto-tuning off-key notes before upload...");
            vocalcloner::PitchAnalysisReport report;
            vocalcloner::PitchCorrector::processOffline (*inputCopy, sr, pitchSettings, &report);
            tunedResult = std::make_shared<juce::AudioBuffer<float>> (*inputCopy);
            pitchSummary = report.voicedFrames > 0
                ? ("Pre-tuned: avg " + juce::String (report.averageCorrectionCents, 1) + "c")
                : "Pre-tuned (unvoiced)";
        }

        vocalcloner::ConversionRequest req;
        req.apiKey = apiKey;
        req.baseUrl = baseUrl;
        req.voiceId = voiceId;
        req.outputFormat = outFormat;
        req.inputAudio = inputCopy.get();
        req.sampleRate = sr;
        req.pitchShiftSemitones = pitchShift;
        req.conversionStrength = convStrength;
        req.modelVolumeMix = modelMix;
        req.removeBackgroundNoise = removeNoise;
        req.expressiveSingingMode = expressive;
        req.cancelFlag = &cancelFlag;
        req.onProgress = postProgress;

        auto client = createProvider (providerType);
        auto res = client->convertVoice (req);

        juce::MessageManager::callAsync ([this, alive, clipId, providerType, tunedResult, pitchSummary, voiceLabel, res = std::move (res)]() mutable
        {
            if (! alive->load (std::memory_order_acquire))
                return;

            workerBusy.store (false, std::memory_order_release);

            if (tunedResult != nullptr)
                clipEngine.setClipTunedAudio (clipId, tunedResult, pitchSummary);

            if (res.success)
            {
                auto convertedPtr = std::make_shared<juce::AudioBuffer<float>> (std::move (res.audio));
                clipEngine.setClipConvertedAudio (clipId, convertedPtr, voiceLabel);
                setStatus ("Cloned take #" + juce::String (clipId) + " with " + voiceLabel + " - ready in timeline!");
                if (providerType == vocalcloner::ProviderType::CustomHttp && isAccountSignedIn())
                    accountSession.conversionsUsed += 1;
            }
            else
            {
                clipEngine.setClipFailed (clipId, res.errorMessage);
                setStatus (res.errorMessage, true);
            }

            notifyUI();
        });
    });
}

void VocalClonerAudioProcessor::uploadOrTrainCustomVoiceAsync (const juce::String& voiceName,
                                                               const juce::Array<juce::File>& files,
                                                               int epochs,
                                                               bool startTraining)
{
    if (files.isEmpty() || workerBusy.exchange (true, std::memory_order_acq_rel))
        return;

    cancelFlag.store (false, std::memory_order_release);
    const auto apiKey = userConfig.dj101SessionToken.isNotEmpty() ? userConfig.dj101SessionToken : userConfig.customApiKey;
    const auto endpointUrl = get101ServiceBaseUrl();
    auto alive = aliveFlag;

    setStatus ("Uploading " + juce::String (files.size()) + " file(s) to 101 Model...");
    notifyUI();

    workerPool.addJob ([this, alive, apiKey, endpointUrl, voiceName, files, epochs, startTraining]()
    {
        auto postProgress = [this, alive] (const juce::String& msg)
        {
            juce::MessageManager::callAsync ([this, alive, msg]()
            {
                if (! alive->load (std::memory_order_acquire))
                    return;
                setStatus (msg);
                notifyUI();
            });
        };

        vocalcloner::CustomHttpClient client;
        auto res = client.uploadOrTrainVoice (apiKey, endpointUrl, voiceName, files, epochs, startTraining, &cancelFlag, postProgress);

        juce::MessageManager::callAsync ([this, alive, startTraining, res = std::move (res)]()
        {
            if (! alive->load (std::memory_order_acquire))
                return;

            workerBusy.store (false, std::memory_order_release);

            if (res.success)
            {
                if (startTraining && res.voiceId.isNotEmpty())
                {
                    selectedVoiceId = res.voiceId;
                    selectedVoiceName = res.voiceName.isNotEmpty() ? res.voiceName : res.voiceId;
                }
                if (res.trainedOnGpu && isAccountSignedIn())
                    accountSession.trainsUsed += 1;
                setStatus (res.message.isNotEmpty() ? res.message : "Voice upload complete!");
                notifyUI();
                if (startTraining)
                    refreshVoicesAsync();
            }
            else
            {
                setStatus (res.message, true);
                notifyUI();
            }
        });
    });
}

void VocalClonerAudioProcessor::loginAccountAsync (const juce::String& email, const juce::String& password)
{
    if (workerBusy.exchange (true, std::memory_order_acq_rel))
        return;

    const auto baseUrl = get101ServiceBaseUrl();
    auto alive = aliveFlag;
    setStatus ("Signing in to DJ 101 account...");
    notifyUI();

    workerPool.addJob ([this, alive, baseUrl, email, password]()
    {
        vocalcloner::AccountSession session;
        juce::String err;
        const bool ok = vocalcloner::CustomHttpClient::loginAccount (baseUrl, email, password, session, err);

        juce::MessageManager::callAsync ([this, alive, ok, session, err]()
        {
            if (! alive->load (std::memory_order_acquire))
                return;

            workerBusy.store (false, std::memory_order_release);
            if (ok)
            {
                accountSession = session;
                userConfig.dj101AccountEmail = session.email;
                userConfig.dj101SessionToken = session.token;
                saveUserConfig();
                setStatus ("Signed in as " + session.email + ".");
                notifyUI();
                refreshVoicesAsync();
            }
            else
            {
                setStatus (err, true);
                notifyUI();
            }
        });
    });
}

void VocalClonerAudioProcessor::registerAccountAsync (const juce::String& email,
                                                      const juce::String& password,
                                                      const juce::String& inviteCode)
{
    if (workerBusy.exchange (true, std::memory_order_acq_rel))
        return;

    const auto baseUrl = get101ServiceBaseUrl();
    auto alive = aliveFlag;
    setStatus ("Creating DJ 101 beta account...");
    notifyUI();

    workerPool.addJob ([this, alive, baseUrl, email, password, inviteCode]()
    {
        vocalcloner::AccountSession session;
        juce::String err;
        const bool ok = vocalcloner::CustomHttpClient::registerAccount (baseUrl, email, password, inviteCode, session, err);

        juce::MessageManager::callAsync ([this, alive, ok, session, err]()
        {
            if (! alive->load (std::memory_order_acquire))
                return;

            workerBusy.store (false, std::memory_order_release);
            if (ok)
            {
                accountSession = session;
                userConfig.dj101AccountEmail = session.email;
                userConfig.dj101SessionToken = session.token;
                saveUserConfig();
                setStatus ("Welcome " + session.email + "! Beta account created and signed in.");
                notifyUI();
                refreshVoicesAsync();
            }
            else
            {
                setStatus (err, true);
                notifyUI();
            }
        });
    });
}

void VocalClonerAudioProcessor::logoutAccountAsync()
{
    const auto baseUrl = get101ServiceBaseUrl();
    const auto tok = userConfig.dj101SessionToken;

    accountSession = {};
    userConfig.dj101AccountEmail.clear();
    userConfig.dj101SessionToken.clear();
    saveUserConfig();

    if (getCurrentProvider() == vocalcloner::ProviderType::CustomHttp)
    {
        availableVoices.clear();
        selectedVoiceId.clear();
        selectedVoiceName.clear();
    }

    setStatus ("Signed out of DJ 101 account.");
    notifyUI();

    if (baseUrl.isNotEmpty() && tok.isNotEmpty())
    {
        workerPool.addJob ([baseUrl, tok]()
        {
            vocalcloner::CustomHttpClient::logoutAccount (baseUrl, tok);
        });
    }
}

void VocalClonerAudioProcessor::refreshAccountAsync()
{
    const auto baseUrl = get101ServiceBaseUrl();
    const auto tok = userConfig.dj101SessionToken;
    if (baseUrl.isEmpty() || tok.isEmpty())
        return;

    auto alive = aliveFlag;
    workerPool.addJob ([this, alive, baseUrl, tok]()
    {
        vocalcloner::AccountSession session;
        juce::String err;
        const bool ok = vocalcloner::CustomHttpClient::fetchAccountInfo (baseUrl, tok, session, err);

        juce::MessageManager::callAsync ([this, alive, ok, session]()
        {
            if (! alive->load (std::memory_order_acquire))
                return;

            if (ok)
            {
                accountSession = session;
                notifyUI();
                if (getCurrentProvider() == vocalcloner::ProviderType::CustomHttp && availableVoices.empty())
                    refreshVoicesAsync();
            }
        });
    });
}

void VocalClonerAudioProcessor::cancelActiveJob()
{
    cancelFlag.store (true, std::memory_order_release);
    setStatus ("Cancelling conversion...");
    notifyUI();
}

void VocalClonerAudioProcessor::setStatus (const juce::String& text, bool isError)
{
    globalStatusText = text;
    globalStatusIsError = isError;
}

void VocalClonerAudioProcessor::notifyUI()
{
    if (onStateChanged)
        onStateChanged();
}

void VocalClonerAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // NOTE: API keys are NEVER written here (stored strictly in SecureSettings local user file).
    auto state = apvts.copyState();
    state.setProperty ("selectedVoiceId", selectedVoiceId, nullptr);
    state.setProperty ("selectedVoiceName", selectedVoiceName, nullptr);

    std::unique_ptr<juce::XmlElement> xml (state.createXml());
    copyXmlToBinary (*xml, destData);
}

void VocalClonerAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    std::unique_ptr<juce::XmlElement> xmlState (getXmlFromBinary (data, sizeInBytes));
    if (xmlState != nullptr && xmlState->hasTagName (apvts.state.getType()))
    {
        auto tree = juce::ValueTree::fromXml (*xmlState);
        selectedVoiceId = tree.getProperty ("selectedVoiceId", "").toString();
        selectedVoiceName = tree.getProperty ("selectedVoiceName", "").toString();
        apvts.replaceState (tree);
        notifyUI();
    }
}

juce::AudioProcessorEditor* VocalClonerAudioProcessor::createEditor()
{
    return new VocalClonerAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new VocalClonerAudioProcessor();
}
