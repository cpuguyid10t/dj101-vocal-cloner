#pragma once

#include "PluginProcessor.h"
#include <juce_gui_extra/juce_gui_extra.h>
#include <memory>

class DJ101LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    DJ101LookAndFeel();

    // DJ 101 vinyl / electric royal blue / chrome palette
    static inline const juce::Colour kBgObsidian   { 0xff07090e };
    static inline const juce::Colour kPanelDark    { 0xff0e1320 };
    static inline const juce::Colour kPanelRaised  { 0xff151c2e };
    static inline const juce::Colour kBorderChrome { 0xff2c3854 };
    static inline const juce::Colour kRoyalBlue    { 0xff1f45ff };
    static inline const juce::Colour kElectricBlue { 0xff3b6bff };
    static inline const juce::Colour kChromeWhite  { 0xfff3f6fc };
    static inline const juce::Colour kSilverMuted  { 0xff94a3c2 };
    static inline const juce::Colour kRecordRed    { 0xffff3355 };
    static inline const juce::Colour kInTuneGreen  { 0xff1be38a };
    static inline const juce::Colour kWarnAmber    { 0xffffb020 };

    void drawRotarySlider (juce::Graphics& g,
                           int x, int y, int width, int height,
                           float sliderPosProportional,
                           float rotaryStartAngle,
                           float rotaryEndAngle,
                           juce::Slider& slider) override;

    void drawButtonBackground (juce::Graphics& g,
                               juce::Button& button,
                               const juce::Colour& backgroundColour,
                               bool shouldDrawButtonAsHighlighted,
                               bool shouldDrawButtonAsDown) override;

    void drawToggleButton (juce::Graphics& g,
                           juce::ToggleButton& button,
                           bool shouldDrawButtonAsHighlighted,
                           bool shouldDrawButtonAsDown) override;

    void drawComboBox (juce::Graphics& g,
                       int width, int height,
                       bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH,
                       juce::ComboBox& box) override;
};

class LivePitchTunerComponent final : public juce::Component
{
public:
    void updateTelemetry (const vocalcloner::LivePitchTelemetry& telemetry, bool pitchCorrectionEnabled);
    void paint (juce::Graphics& g) override;

private:
    bool voiced = false;
    bool correctionEnabled = false;
    int nearestMidi = -1;
    float centsError = 0.0f;
    float detectedHz = 0.0f;
};

class WaveformViewComponent final : public juce::Component,
                                    public juce::FileDragAndDropTarget
{
public:
    explicit WaveformViewComponent (VocalClonerAudioProcessor& proc);

    void setDisplayData (std::shared_ptr<const juce::AudioBuffer<float>> dryBuf,
                         std::shared_ptr<const juce::AudioBuffer<float>> tunedBuf,
                         std::shared_ptr<const juce::AudioBuffer<float>> clonedBuf,
                         float fadeInMs,
                         float fadeOutMs,
                         double sampleRate,
                         bool recordingNow,
                         double recordSeconds,
                         float auditionNormPos);

    void paint (juce::Graphics& g) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    VocalClonerAudioProcessor& processor;
    std::shared_ptr<const juce::AudioBuffer<float>> dry;
    std::shared_ptr<const juce::AudioBuffer<float>> tuned;
    std::shared_ptr<const juce::AudioBuffer<float>> cloned;
    float fadeInMs = 25.0f;
    float fadeOutMs = 25.0f;
    double sampleRate = 44100.0;
    bool isRecording = false;
    double recordingSeconds = 0.0;
    float playheadNorm = -1.0f;
    bool dragOver = false;
};

class TrackTimelineComponent final : public juce::Component,
                                     public juce::FileDragAndDropTarget
{
public:
    explicit TrackTimelineComponent (VocalClonerAudioProcessor& proc);

    void paint (juce::Graphics& g) override;
    void mouseDown (const juce::MouseEvent& e) override;
    void mouseDrag (const juce::MouseEvent& e) override;

    bool isInterestedInFileDrag (const juce::StringArray& files) override;
    void fileDragEnter (const juce::StringArray&, int, int) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray& files, int, int) override;

private:
    void scrubToMouseX (int mouseX);
    static juce::String formatTime (double seconds);

    VocalClonerAudioProcessor& processor;
    bool dragOver = false;
};

class ClipListModel final : public juce::ListBoxModel
{
public:
    explicit ClipListModel (VocalClonerAudioProcessor& proc, std::function<void()> onRefresh);

    void setClips (std::vector<vocalcloner::VocalClip> newClips);
    int getNumRows() override { return static_cast<int> (clips.size()); }
    void paintListBoxItem (int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected) override;
    void listBoxItemClicked (int row, const juce::MouseEvent& e) override;
    void selectedRowsChanged (int lastRowSelected) override;

private:
    VocalClonerAudioProcessor& processor;
    std::function<void()> refreshCallback;
    std::vector<vocalcloner::VocalClip> clips;
};

class VocalClonerAudioProcessorEditor final : public juce::AudioProcessorEditor,
                                              private juce::Timer
{
public:
    explicit VocalClonerAudioProcessorEditor (VocalClonerAudioProcessor&);
    ~VocalClonerAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress& key) override;

private:
    void timerCallback() override;
    void syncFromProcessor();
    void updateProviderFields();
    void updateStudioDeckVisibility();
    void launchUploadOrTrainDialog();
    void configureRotaryKnob (juce::Slider& slider, juce::Label& label, const juce::String& text, const juce::String& suffix);

    VocalClonerAudioProcessor& audioProcessor;
    DJ101LookAndFeel lookAndFeel;
    juce::Image logoImage;
    float vinylAngleRadians = 0.0f;
    bool studioDeckVisible = false;

    // Header controls
    LivePitchTunerComponent tunerView;
    juce::Slider dryWetSlider, outputGainSlider;
    juce::Label dryWetLabel, outputGainLabel;
    juce::ToggleButton bypassButton { "Bypass" };
    juce::TextButton studioDeckToggle { "Studio Deck" };

    // Standalone Studio Track Deck controls
    TrackTimelineComponent trackTimelineView;
    juce::TextButton loadTrackButton { "Load Track" };
    juce::TextButton playTrackButton { "Play" };
    juce::TextButton stopTrackButton { "Stop" };
    juce::ComboBox deckModeBox;
    juce::Label trackVolLabel;
    juce::Slider trackVolSlider;
    juce::TextButton quickTrainVoiceButton { "Train 101 Voice" };
    juce::TextButton exportMixButton { "Export Mix WAV" };

    // Left column: waveform, transport, audition, clip list
    WaveformViewComponent waveformView;
    juce::TextButton recordButton { "REC / PUNCH" };
    juce::TextButton stopRecButton { "STOP" };
    juce::ToggleButton autoPunchToggle { "DAW Auto-Punch" };
    juce::TextButton loadWavButton { "Load WAV" };
    juce::TextButton exportWavButton { "Export WAV" };
    juce::TextButton convertButton { "CLONE VOCAL" };

    juce::TextButton auditionButton { "Audition" };
    juce::ComboBox auditionSourceBox;
    juce::Slider punchFadeSlider;
    juce::Label punchFadeLabel;
    juce::TextButton clearClipsButton { "Clear" };

    std::unique_ptr<ClipListModel> clipListModel;
    juce::ListBox clipListBox;

    // Right column Card 1: Optional Pitch Correction
    juce::ToggleButton pitchEnabledToggle { "Enable Pitch Correction" };
    juce::ToggleButton pitchLiveToggle { "Live Monitor Tune" };
    juce::Label keyLabel, scaleLabel;
    juce::ComboBox keyBox, scaleBox;
    juce::Slider pitchStrengthSlider, pitchRetuneSlider;
    juce::Label pitchStrengthLabel, pitchRetuneLabel;
    juce::TextButton previewPitchButton { "Preview Pitch Fix" };
    juce::Label pitchSummaryLabel;

    // Right column Card 2: Cloud Voice Provider
    juce::Label providerLabel, apiKeyLabel, voiceModelLabel, manualVoiceIdLabel, customUrlLabel;
    juce::ComboBox providerBox;
    juce::TextEditor apiKeyEditor;
    juce::ToggleButton showKeyToggle { "Show" };
    juce::TextButton refreshVoicesButton { "Refresh Voices" };
    juce::TextButton uploadVoiceButton { "Upload / Train" };
    juce::ComboBox voiceModelBox;
    juce::TextEditor manualVoiceIdEditor;
    juce::TextEditor customUrlEditor;

    juce::Slider pitchShiftSlider, convStrengthSlider, modelMixSlider;
    juce::Label pitchShiftLabel, convStrengthLabel, modelMixLabel;
    juce::ToggleButton removeNoiseToggle { "Remove Noise" };
    juce::ToggleButton expressiveToggle { "Expressive Singing" };

    // Footer status
    juce::Label statusLabel;

    // APVTS attachments
    using SliderAttach = juce::AudioProcessorValueTreeState::SliderAttachment;
    using ButtonAttach = juce::AudioProcessorValueTreeState::ButtonAttachment;
    using ComboAttach  = juce::AudioProcessorValueTreeState::ComboBoxAttachment;

    std::unique_ptr<SliderAttach> dryWetAttach, outputGainAttach, punchFadeAttach;
    std::unique_ptr<SliderAttach> pitchStrengthAttach, pitchRetuneAttach;
    std::unique_ptr<SliderAttach> pitchShiftAttach, convStrengthAttach, modelMixAttach;
    std::unique_ptr<ButtonAttach> bypassAttach, pitchEnabledAttach, pitchLiveAttach;
    std::unique_ptr<ButtonAttach> removeNoiseAttach, expressiveAttach;
    std::unique_ptr<ComboAttach>  keyAttach, scaleAttach, providerAttach;

    std::unique_ptr<juce::FileChooser> fileChooser;
    bool updatingVoiceCombo = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VocalClonerAudioProcessorEditor)
};
