#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "AnalysisComponent.h"
#include "StandaloneHarness.h"
#include "SequencePlayer.h"

class PluginProcessor : public juce::AudioProcessor, public StandaloneHarnessControl
{
public:
    PluginProcessor();
    ~PluginProcessor() override;
    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported(const BusesLayout&) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }
    int getNumPrograms() override;
    int getCurrentProgram() override { return currentProgram.load(); }
    void setCurrentProgram(int index) override;
    const juce::String getProgramName(int index) override;
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    MiniPlugin::Synth* getSynth() { return instrument.get(); }
    AnalysisBuffer& getAnalysisBuffer() noexcept { return analysisBuffer; }
    juce::MidiKeyboardState& getKeyboardState() noexcept override { return keyboardState; }
    float getControlValue(int index) const;
    void setControlValue(int index, float value, bool notifyHost = true);
    void panic() override { panicPending.store(true); }

    void setStandaloneHarnessBypassed(bool value) noexcept override { bypassed.store(value); }
    bool isStandaloneHarnessBypassed() const noexcept override { return bypassed.load(); }
    std::string getStandaloneSettingsText() const override;
    juce::Array<juce::File> getStandaloneMidiFiles() const override;
    bool setStandaloneMidiFile(const juce::File&) override;
    void playStandaloneMidiFile() override;
    void stopStandaloneMidiFile() override;

    Playback getPlayback() const override;
    void seek(double seconds) override;
    void setLooping(bool value) override;
    void setLoopRange(double start, double end) override;
    juce::String getSequenceError() const override;

private:
    void applyProgram(int index);
    void synchroniseControls(bool broadcastWheels = true);
    void midiControl(const juce::MidiMessage&);
    static juce::File findProjectDirectory(const juce::String& name);

    // Destruction order matters: JUCE's voices refer to the student notes.
    std::unique_ptr<MiniPlugin::Synth> instrument;
    std::unique_ptr<SynthEngine> engine;
    std::vector<juce::AudioParameterFloat*> controlParameters;
    SequencePlayer sequence;
    juce::MidiKeyboardState keyboardState;
    juce::AudioBuffer<float> backingBuffer;
    juce::MidiBuffer renderMidi;
    AnalysisBuffer analysisBuffer;
    juce::String sequenceError;
    std::atomic<bool> bypassed { false }, panicPending { false };
    std::atomic<int> currentProgram { 0 }, requestedProgram { -1 };
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PluginProcessor)
};
