#include "api/CustomHttpClient.h"
#include "api/ElevenLabsClient.h"
#include "api/KitsAiClient.h"
#include "api/VoiceProvider.h"
#include "dsp/ClipEngine.h"
#include "dsp/PitchCorrector.h"
#include "dsp/TrackDeck.h"
#include "util/AudioFileIO.h"
#include "util/SecureSettings.h"

#include <cmath>
#include <iostream>
#include <vector>

using namespace vocalcloner;

namespace
{
int gFailures = 0;

void check (bool condition, const char* msg)
{
    if (! condition)
    {
        std::cerr << "[FAIL] " << msg << "\n";
        ++gFailures;
    }
    else
    {
        std::cout << "[PASS] " << msg << "\n";
    }
}

juce::AudioBuffer<float> makeVocalTone (double sampleRate, float freqHz, float durationSec)
{
    const int n = static_cast<int> (std::round (sampleRate * durationSec));
    juce::AudioBuffer<float> buf (2, n);
    const double twoPi = 6.28318530717958647692;

    for (int i = 0; i < n; ++i)
    {
        const double t = static_cast<double> (i) / sampleRate;
        // Vocal-like harmonic wave (fundamental + 2nd + 3rd harmonic)
        const float sample = static_cast<float> (
            0.55 * std::sin (twoPi * freqHz * t)
            + 0.25 * std::sin (twoPi * 2.0 * freqHz * t)
            + 0.10 * std::sin (twoPi * 3.0 * freqHz * t));
        buf.setSample (0, i, sample);
        buf.setSample (1, i, sample);
    }
    return buf;
}

void testYinPitchDetection()
{
    const double sr = 44100.0;
    auto tone440 = makeVocalTone (sr, 440.0f, 0.1f);
    const auto est440 = PitchCorrector::detectPitchYin (tone440.getReadPointer (0), 2048, sr);
    check (est440.voiced && std::abs (est440.frequencyHz - 440.0f) < 1.5f,
           "YIN detects 440 Hz vocal tone accurately");

    auto toneC3 = makeVocalTone (sr, 130.81f, 0.15f);
    const auto estC3 = PitchCorrector::detectPitchYin (toneC3.getReadPointer (0), 2048, sr);
    check (estC3.voiced && std::abs (estC3.frequencyHz - 130.81f) < 1.5f,
           "YIN detects low C3 (130.81 Hz) vocal tone accurately");

    std::vector<float> silence (2048, 0.0f);
    const auto estSil = PitchCorrector::detectPitchYin (silence.data(), 2048, sr);
    check (! estSil.voiced, "YIN marks silence as unvoiced");
}

void testScaleQuantization()
{
    PitchCorrectionSettings settings;
    settings.enabled = true;
    settings.keyRoot = 0; // C
    settings.scale = ScaleType::Major;
    settings.strength = 1.0f;
    settings.deadzoneCents = 0.0f;

    // 455 Hz is ~58 cents sharp of A4 (440 Hz), still closer to A4 than B4 (493.88 Hz) in C Major
    int midi = -1;
    float cents = 0.0f;
    const float target = PitchCorrector::quantizeFrequencyToScale (455.0f, settings, &cents, &midi);
    check (midi == 69 && std::abs (target - 440.0f) < 0.5f,
           "C Major quantizes sharp 455 Hz note down to A4 (440 Hz)");

    // F#4 (369.99 Hz) is outside C Major -> should snap to F4 (65) or G4 (67)
    int fsMidi = -1;
    PitchCorrector::quantizeFrequencyToScale (369.99f, settings, nullptr, &fsMidi);
    check (fsMidi == 65 || fsMidi == 67,
           "C Major snaps out-of-scale F#4 to neighboring in-scale note");

    // Strength = 0 leaves pitch unchanged
    settings.strength = 0.0f;
    const float untouched = PitchCorrector::quantizeFrequencyToScale (455.0f, settings);
    check (std::abs (untouched - 455.0f) < 0.1f,
           "Strength 0 leaves input frequency unchanged");
}

void testOfflineTdPsolaPitchCorrection()
{
    const double sr = 44100.0;
    auto offKey = makeVocalTone (sr, 455.0f, 0.55f); // ~58 cents sharp of A4

    PitchCorrectionSettings settings;
    settings.enabled = true;
    settings.keyRoot = 0; // C
    settings.scale = ScaleType::Major;
    settings.strength = 1.0f;
    settings.retuneSpeedMs = 10.0f;
    settings.deadzoneCents = 0.0f;

    PitchAnalysisReport report;
    PitchCorrector::processOffline (offKey, sr, settings, &report);

    check (report.voicedFrames > 20 && report.averageCorrectionCents > 40.0f,
           "TD-PSOLA reports voiced frames and off-key correction amount");

    // Measure pitch in the steady middle of the corrected buffer
    const int midOffset = offKey.getNumSamples() / 2 - 1024;
    const auto correctedEst = PitchCorrector::detectPitchYin (offKey.getReadPointer (0) + midOffset, 2048, sr);
    std::cout << "  -> Off-key 455.0 Hz corrected to " << correctedEst.frequencyHz << " Hz\n";
    check (correctedEst.voiced && std::abs (correctedEst.frequencyHz - 440.0f) < 4.5f,
           "TD-PSOLA corrects 455 Hz off-key vocal to ~440 Hz (A4)");

    // Ensure finite output everywhere
    bool allFinite = true;
    for (int ch = 0; ch < offKey.getNumChannels(); ++ch)
        for (int i = 0; i < offKey.getNumSamples(); ++i)
            if (! std::isfinite (offKey.getSample (ch, i)))
                allFinite = false;
    check (allFinite, "TD-PSOLA output contains no NaN/Inf values");
}

void testRealtimePitchProcessor()
{
    const double sr = 44100.0;
    RealtimePitchProcessor rt;
    rt.prepare (sr, 512, 2);

    PitchCorrectionSettings settings;
    settings.enabled = true;
    settings.liveMonitorCorrection = true;
    settings.keyRoot = 0;
    settings.scale = ScaleType::Major;
    settings.strength = 1.0f;

    LivePitchTelemetry telemetry;
    auto fullTone = makeVocalTone (sr, 455.0f, 0.2f);
    juce::AudioBuffer<float> block (2, 512);

    for (int pos = 0; pos + 512 <= fullTone.getNumSamples(); pos += 512)
    {
        for (int ch = 0; ch < 2; ++ch)
            block.copyFrom (ch, 0, fullTone, ch, pos, 512);
        rt.processBlock (block, settings, telemetry);
    }

    check (telemetry.voiced.load() && telemetry.nearestMidiNote.load() == 69,
           "RealtimePitchProcessor populates live tuner telemetry (A4)");
}

void testClipEnginePunchInAndCrossfade()
{
    const double sr = 44100.0;
    ClipEngine engine;
    engine.prepare (sr, 512, 2);

    // 1. Test punch-in timeline replacement with edge crossfades
    juce::AudioBuffer<float> dummyDry (2, 1000);
    dummyDry.clear();
    const int clipId = engine.addImportedClip ("Word Punch-In", dummyDry, sr, 1000);
    engine.setClipFadeMs (clipId, 5.0f, 5.0f); // ~220 sample fade

    auto cloned = std::make_shared<juce::AudioBuffer<float>> (2, 1000);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 1000; ++i)
            cloned->setSample (ch, i, 1.0f);

    engine.setClipConvertedAudio (clipId, cloned, "Test Singer");

    juce::AudioBuffer<float> dawBlock (2, 3000);
    dawBlock.clear(); // dry track = 0.0
    engine.processAudio (dawBlock, true, 0, 1.0f, 1.0f, false);

    check (std::abs (dawBlock.getSample (0, 500)) < 1e-6f,
           "Punch-in leaves dry track untouched before clip start");
    check (dawBlock.getSample (0, 1000) < 0.05f && dawBlock.getSample (0, 1110) > 0.3f && dawBlock.getSample (0, 1110) < 0.7f,
           "Punch-in applies smooth raised-cosine fade-in at start edge");
    check (std::abs (dawBlock.getSample (0, 1500) - 1.0f) < 1e-5f,
           "Punch-in plays 100% cloned vocal in clip center");
    check (dawBlock.getSample (0, 1999) < 0.05f,
           "Punch-in applies smooth fade-out at end edge");
    check (std::abs (dawBlock.getSample (0, 2500)) < 1e-6f,
           "Punch-in leaves dry track untouched after clip end");

    // 2. Test lock-free FIFO recording
    engine.startRecording (44100, "Rec Take");
    auto recSource = makeVocalTone (sr, 330.0f, 0.25f);
    engine.processAudio (recSource, true, 44100, 1.0f, 1.0f, false);
    engine.drainRecordFifo();
    const int recId = engine.stopRecordingAndCommitClip();
    const auto* recClip = engine.findClip (recId);
    check (recId > 0 && recClip != nullptr && recClip->rawAudio != nullptr && recClip->rawAudio->getNumSamples() == recSource.getNumSamples(),
           "ClipEngine lock-free FIFO records and commits full clip accurately");
}

void testAudioFileIoAndSettings()
{
    auto src = makeVocalTone (44100.0, 261.63f, 0.2f);
    juce::MemoryBlock wavBytes;
    juce::String err;
    check (AudioFileIO::encodeWavToMemory (wavBytes, src, 44100.0, 16, &err) && wavBytes.getSize() > 44,
           "AudioFileIO encodes stereo buffer to in-memory WAV");

    juce::AudioBuffer<float> decoded48k;
    double origSr = 0.0;
    check (AudioFileIO::decodeAudioFromMemory (wavBytes, decoded48k, 48000.0, &origSr, &err)
           && std::abs (origSr - 44100.0) < 1.0
           && decoded48k.getNumSamples() > src.getNumSamples(),
           "AudioFileIO decodes WAV from memory and resamples 44.1kHz -> 48kHz");

    const auto tmpCfg = juce::File::createTempFile (".json");
    LocalUserConfig cfg;
    cfg.kitsApiKey = "kits_test_key_123";
    cfg.elevenLabsApiKey = "el_test_key_456";
    cfg.customEndpointUrl = "http://127.0.0.1:9000/convert";
    cfg.dj101AccountEmail = "tester@studio.com";
    cfg.dj101SessionToken = "dj101_s_sample_token";
    check (SecureSettings::save (cfg, tmpCfg), "SecureSettings saves local JSON config");

    const auto loaded = SecureSettings::load (tmpCfg);
    tmpCfg.deleteFile();
    check (loaded.kitsApiKey == cfg.kitsApiKey
           && loaded.elevenLabsApiKey == cfg.elevenLabsApiKey
           && loaded.customEndpointUrl == cfg.customEndpointUrl
           && loaded.dj101AccountEmail == cfg.dj101AccountEmail
           && loaded.dj101SessionToken == cfg.dj101SessionToken,
           "SecureSettings reloads saved keys and DJ 101 account session accurately");
}

void testApiParsingAndMultipart()
{
    const juce::String kitsVoicesJson = R"({
        "data": [
            { "id": 1014961, "title": "Female LoFi", "isUsable": true },
            { "id": 9999999, "title": "Still Training", "isUsable": false }
        ]
    })";
    const auto kv = KitsAiClient::parseVoiceModelsJson (kitsVoicesJson, true);
    check (kv.size() == 1 && kv[0].id == "1014961" && kv[0].isCustomClone,
           "KitsAiClient parses usable voice models and skips training models");

    const juce::String kitsJobJson = R"({
        "id": 554433,
        "status": "success",
        "outputFileUrl": null,
        "lossyOutputFileUrl": "https://cdn.kits.ai/output.mp3"
    })";
    juce::String jid, jstat, jurl, jerr;
    check (KitsAiClient::parseJobStatusJson (kitsJobJson, jid, jstat, jurl, jerr)
           && jid == "554433" && jstat == "success" && jurl == "https://cdn.kits.ai/output.mp3",
           "KitsAiClient parses job status and falls back to lossyOutputFileUrl");

    const juce::String elVoicesJson = R"({
        "voices": [
            { "voice_id": "pre1", "name": "Rachel", "category": "premade" },
            { "voice_id": "cln1", "name": "DJ 101 Lead", "category": "cloned" }
        ]
    })";
    const auto ev = ElevenLabsClient::parseVoicesJson (elVoicesJson);
    check (ev.size() == 2 && ev[0].id == "cln1" && ev[0].isCustomClone,
           "ElevenLabsClient parses voices and sorts user clones first");

    MultipartFormBuilder form;
    form.addField ("voiceModelId", "1014961");
    juce::MemoryBlock fakeAudio ("RIFFDATA", 8);
    form.addFile ("soundFile", "take.wav", "audio/wav", fakeAudio);
    const auto payload = form.finalize().toString();
    check (payload.contains ("name=\"voiceModelId\"") && payload.contains ("filename=\"take.wav\"") && payload.contains ("RIFFDATA"),
           "MultipartFormBuilder generates valid RFC 7578 multipart payload");

    check (CustomHttpClient::deriveBaseUrl ("https://myuser--dj101.modal.run/convert/") == "https://myuser--dj101.modal.run"
           && CustomHttpClient::deriveBaseUrl ("https://myuser--dj101.modal.run/") == "https://myuser--dj101.modal.run",
           "CustomHttpClient::deriveBaseUrl normalizes backend endpoint URLs");

    const juce::String authJson = R"({
        "token": "dj101_s_abc123",
        "user": {
            "email": "mike@studio.com",
            "role": "user",
            "trains_used": 1,
            "max_trains": 2,
            "conversions_used": 7,
            "max_conversions": 50
        }
    })";
    AccountSession sess;
    check (CustomHttpClient::parseAccountJson (authJson, sess)
           && sess.signedIn && sess.email == "mike@studio.com"
           && sess.token == "dj101_s_abc123"
           && sess.trainsUsed == 1 && sess.maxTrains == 2
           && sess.conversionsUsed == 7 && sess.maxConversions == 50,
           "CustomHttpClient::parseAccountJson parses token, email, and beta usage quotas");

    check (CustomHttpClient::extractErrorDetail (R"({"detail":"Invalid or expired invite code."})", 403)
           == "Invalid or expired invite code.",
           "CustomHttpClient::extractErrorDetail surfaces clean server error details");
}

void testTrackDeckAndMixdown()
{
    const double sr = 44100.0;
    TrackDeck deck;
    deck.prepare (sr);

    // Constant 0.4f backing track of 2000 samples
    juce::AudioBuffer<float> beat (2, 2000);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 2000; ++i)
            beat.setSample (ch, i, 0.4f);

    deck.loadTrack ("Test Beat.wav", beat, sr);
    deck.setTrackGain (1.0f);
    check (deck.hasTrack() && deck.getLengthInSamples() == 2000,
           "TrackDeck loads backing track and reports accurate sample length");

    // Test real-time renderBlock + auto-stop at track end
    deck.play();
    juce::AudioBuffer<float> out (2, 1200);
    out.clear();
    const int64_t pos0 = deck.renderBlock (out, false);
    check (pos0 == 0 && std::abs (out.getSample (0, 600) - 0.4f) < 1e-5f && deck.getPlayheadSample() == 1200 && deck.isPlaying(),
           "TrackDeck renders block and advances playhead accurately");

    out.clear();
    const int64_t pos1 = deck.renderBlock (out, false);
    check (pos1 == 1200 && std::abs (out.getSample (0, 799) - 0.4f) < 1e-5f && std::abs (out.getSample (0, 900)) < 1e-5f && ! deck.isPlaying(),
           "TrackDeck pads silence past end and auto-stops at end of track");

    // Set up a converted vocal punch-in clip at [500..1500) with value 0.5f
    ClipEngine engine;
    engine.prepare (sr, 512, 2);
    juce::AudioBuffer<float> dummyDry (2, 1000);
    dummyDry.clear();
    const int clipId = engine.addImportedClip ("Standalone Punch-In", dummyDry, sr, 500);
    engine.setClipFadeMs (clipId, 0.0f, 0.0f);

    auto cloned = std::make_shared<juce::AudioBuffer<float>> (2, 1000);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < 1000; ++i)
            cloned->setSample (ch, i, 0.5f);
    engine.setClipConvertedAudio (clipId, cloned, "101 Model");

    // Mode 1: Mix Over Beat (additive: 0.4 + 0.5 = 0.9 inside punch-in, 0.4 outside)
    deck.setReplaceMode (false);
    const auto mixAdd = TrackDeck::renderMixdown (deck, engine, 1.0f, 1.0f);
    check (mixAdd.getNumSamples() == 2000
           && std::abs (mixAdd.getSample (0, 200) - 0.4f) < 1e-5f
           && std::abs (mixAdd.getSample (0, 1000) - 0.9f) < 1e-5f
           && std::abs (mixAdd.getSample (0, 1800) - 0.4f) < 1e-5f,
           "TrackDeck::renderMixdown layers cloned punch-in over beat in Mix Over Beat mode");

    // Mode 2: Replace Track (replaces 0.4 with 0.5 inside punch-in, keeps 0.4 outside)
    deck.setReplaceMode (true);
    const auto mixReplace = TrackDeck::renderMixdown (deck, engine, 1.0f, 1.0f);
    check (mixReplace.getNumSamples() == 2000
           && std::abs (mixReplace.getSample (0, 200) - 0.4f) < 1e-5f
           && std::abs (mixReplace.getSample (0, 1000) - 0.5f) < 1e-5f
           && std::abs (mixReplace.getSample (0, 1800) - 0.4f) < 1e-5f,
           "TrackDeck::renderMixdown replaces track with cloned punch-in in Replace Track mode");

    // Zero-bleed overdub recording: captureInputOnly records mic (0.25f) before backing track (0.4f) is mixed
    engine.startRecording (500, "Zero-Bleed Take");
    const int recSamples = 8192;
    juce::AudioBuffer<float> micBuf (2, recSamples);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < recSamples; ++i)
            micBuf.setSample (ch, i, 0.25f);
    engine.captureInputOnly (micBuf, true, 500);
    // Simulate backing track mixed into output buffer after capture
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < recSamples; ++i)
            micBuf.setSample (ch, i, micBuf.getSample (ch, i) + 0.4f);
    engine.processAudio (micBuf, true, 500, 1.0f, 1.0f, false, true, true);
    engine.drainRecordFifo();
    const int zbId = engine.stopRecordingAndCommitClip();
    const auto* zbClip = engine.findClip (zbId);
    check (zbId > 0 && zbClip != nullptr && zbClip->rawAudio != nullptr
           && zbClip->rawAudio->getNumSamples() == recSamples
           && std::abs (zbClip->rawAudio->getSample (0, 256) - 0.25f) < 1e-5f,
           "ClipEngine::captureInputOnly records clean mic take without backing track bleed");
}
} // namespace

int main()
{
    testYinPitchDetection();
    testScaleQuantization();
    testOfflineTdPsolaPitchCorrection();
    testRealtimePitchProcessor();
    testClipEnginePunchInAndCrossfade();
    testAudioFileIoAndSettings();
    testApiParsingAndMultipart();
    testTrackDeckAndMixdown();

    if (gFailures == 0)
    {
        std::cout << "\nALL TESTS PASSED!\n";
        return 0;
    }

    std::cerr << "\n" << gFailures << " TEST(S) FAILED!\n";
    return 1;
}
