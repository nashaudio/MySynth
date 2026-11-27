#pragma once
#include <juce_core/juce_core.h>
#include <string>

namespace juce { class MidiKeyboardState; }

// Implemented by the instrument adapter and discovered by the standalone wrapper.
class StandaloneHarnessControl
{
public:
    virtual ~StandaloneHarnessControl() = default;
    virtual void setStandaloneHarnessBypassed(bool) noexcept = 0;
    virtual bool isStandaloneHarnessBypassed() const noexcept = 0;
    virtual juce::Array<juce::File> getStandaloneMidiFiles() const = 0;
    virtual bool setStandaloneMidiFile(const juce::File&) = 0;
    virtual void playStandaloneMidiFile() = 0;
    virtual void stopStandaloneMidiFile() = 0;
    virtual void panic() = 0;
    virtual juce::MidiKeyboardState& getKeyboardState() noexcept = 0;
    struct Playback { double position, duration; bool playing, looping; juce::String name; double loopStart, loopEnd; };
    virtual Playback getPlayback() const = 0;
    virtual void seek(double seconds) = 0;
    virtual void setLooping(bool value) = 0;
    virtual void setLoopRange(double start, double end) = 0;
    virtual juce::String getSequenceError() const = 0;
    virtual std::string getStandaloneSettingsText() const = 0;
};

class StandaloneHarnessEditor
{
public:
    virtual ~StandaloneHarnessEditor() = default;
    virtual bool areStandaloneToolsExpanded() const noexcept = 0;
};
