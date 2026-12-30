#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include <juce_core/juce_core.h>
#include <atomic>
#include <vector>

namespace vocalcloner
{

enum class ScaleType : int
{
    Chromatic = 0,
    Major,
    NaturalMinor,
    HarmonicMinor,
    MajorPentatonic,
    MinorPentatonic,
    Dorian,
    Mixolydian
};

struct PitchCorrectionSettings
{
    bool enabled = false;
    bool liveMonitorCorrection = false;
    int keyRoot = 0; // 0 = C, 1 = C#, ..., 11 = B
    ScaleType scale = ScaleType::Major;
    float strength = 0.85f;      // 0.0 .. 1.0
    float retuneSpeedMs = 25.0f; // 5.0 .. 200.0 ms
    float minHz = 75.0f;
    float maxHz = 1050.0f;
    float deadzoneCents = 8.0f;
};

struct PitchEstimate
{
    float frequencyHz = 0.0f;
    float confidence = 0.0f; // 0.0 .. 1.0 (1 - yinMin)
    bool voiced = false;
};

struct PitchAnalysisReport
{
    int totalFrames = 0;
    int voicedFrames = 0;
    float averageCorrectionCents = 0.0f;
    float maxCorrectionCents = 0.0f;
};

struct LivePitchTelemetry
{
    std::atomic<float> detectedHz { 0.0f };
    std::atomic<float> targetHz { 0.0f };
    std::atomic<float> centsError { 0.0f };
    std::atomic<int> nearestMidiNote { -1 };
    std::atomic<bool> voiced { false };
};

class PitchCorrector
{
public:
    static juce::StringArray getKeyNames();
    static juce::StringArray getScaleNames();
    static juce::String midiNoteToName (int midiNote);
    static std::vector<int> getScaleIntervals (ScaleType scale);

    static float frequencyToMidi (float hz);
    static float midiToFrequency (float midiNote);

    /** Detects pitch in a mono audio frame using the YIN algorithm with parabolic interpolation. */
    static PitchEstimate detectPitchYin (const float* samples,
                                         int numSamples,
                                         double sampleRate,
                                         float minHz = 75.0f,
                                         float maxHz = 1050.0f,
                                         float yinThreshold = 0.18f);

    /** Quantizes an input frequency to the nearest note in the configured key/scale. */
    static float quantizeFrequencyToScale (float inputHz,
                                           const PitchCorrectionSettings& settings,
                                           float* outCentsCorrection = nullptr,
                                           int* outNearestMidi = nullptr);

    /**
     * Formant-preserving offline TD-PSOLA pitch correction.
     * Leaves unvoiced consonants/breaths intact and corrects voiced vocal segments to the chosen key/scale.
     */
    static void processOffline (juce::AudioBuffer<float>& buffer,
                                double sampleRate,
                                const PitchCorrectionSettings& settings,
                                PitchAnalysisReport* outReport = nullptr);
};

/**
 * Allocation-free real-time pitch tracker and optional live pitch corrector
 * (dual-tap Hann-windowed delay line) safe for AudioProcessor::processBlock().
 */
class RealtimePitchProcessor
{
public:
    void prepare (double sampleRate, int maxBlockSize, int numChannels);
    void reset();

    void processBlock (juce::AudioBuffer<float>& buffer,
                       const PitchCorrectionSettings& settings,
                       LivePitchTelemetry& telemetry);

private:
    void runPitchDetection (const PitchCorrectionSettings& settings,
                            LivePitchTelemetry& telemetry);

    double currentSampleRate = 44100.0;
    int configuredChannels = 2;

    // Analysis ring buffer (mono sum)
    std::vector<float> analysisRing;
    std::vector<float> analysisScratch;
    int analysisWritePos = 0;
    int samplesSinceAnalysis = 0;
    int analysisWindowSize = 2048;
    int analysisHopSize = 512;

    // Dual-tap pitch shift delay line per channel
    std::vector<std::vector<float>> delayLines;
    int delayBufferSize = 8192;
    int delayWritePos = 0;
    float grainPhasor = 0.0f;
    float grainSizeSamples = 1600.0f;

    float targetRatio = 1.0f;
    float smoothedRatio = 1.0f;
    float wetMixSmoothed = 0.0f;
    bool lastVoiced = false;
};

} // namespace vocalcloner
