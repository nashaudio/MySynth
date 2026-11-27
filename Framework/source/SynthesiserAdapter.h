#pragma once
#include <juce_audio_basics/juce_audio_basics.h>
#include "dsp.h"

// A JUCE voice wraps a student note. Student notes write their output; JUCE
// voices add to a shared mix, so each adapter owns a prepared scratch buffer.
class SynthVoice final : public juce::SynthesiserVoice
{
public:
    explicit SynthVoice(MiniPlugin::Note& studentNote) : note(studentNote) {}

    void prepare(int maximumBlockSize) { scratch.setSize(2, juce::jmax(1, maximumBlockSize)); }
    bool canPlaySound(juce::SynthesiserSound*) override { return true; }

    void startNote(int pitch, float velocity, juce::SynthesiserSound*, int wheel) override
    {
        note.onStartNote(pitch, velocity);
        note.onPitchWheel(wheel);
    }

    void stopNote(float velocity, bool allowTailOff) override
    {
        const auto finished = note.onStopNote(velocity);
        if (!allowTailOff || finished)
            clearCurrentNote();
    }

    void pitchWheelMoved(int value) override { note.onPitchWheel(value); }
    void controllerMoved(int controller, int value) override { note.onControlChange(controller, value); }

    void renderNextBlock(juce::AudioBuffer<float>& output, int start, int count) override
    {
        while (isVoiceActive() && count > 0)
        {
            const int chunk = juce::jmin(count, scratch.getNumSamples());
            scratch.clear();
            float* channels[] = { scratch.getWritePointer(0), scratch.getWritePointer(1) };
            const bool continuing = note.process(channels, 2, chunk);
            for (int c = 0; c < juce::jmin(2, output.getNumChannels()); ++c)
                output.addFrom(c, start, scratch, c, 0, chunk);
            start += chunk;
            count -= chunk;
            if (!continuing)
                clearCurrentNote();
        }
    }

    using SynthesiserVoice::renderNextBlock;

private:
    MiniPlugin::Note& note;
    juce::AudioBuffer<float> scratch;
};

struct SynthSound final : juce::SynthesiserSound
{
    bool appliesToNote(int) override { return true; }
    bool appliesToChannel(int) override { return true; }
};

// Private sequencer events use a tagged SysEx packet, allowing JUCE to schedule
// the assignment automation on the same sample clock as ordinary MIDI events.
inline juce::MidiMessage lessonControlMessage(int control, int value)
{
    const juce::uint8 data[] = { 0x7d, 'M', 'y', 'S', 'y', 'n', 't', 'h',
                                static_cast<juce::uint8>(control), static_cast<juce::uint8>(value) };
    return juce::MidiMessage::createSysExMessage(data, sizeof(data));
}

class SynthEngine final : public juce::Synthesiser
{
public:
    explicit SynthEngine(MiniPlugin::Synth& studentSynth) : instrument(studentSynth)
    {
        setMinimumRenderingSubdivisionSize(1, true);
        setNoteStealingEnabled(true);
        for (auto* note : instrument.notes)
            if (note != nullptr)
                addVoice(new SynthVoice(*note));
        addSound(new SynthSound());
    }

    std::function<void(int, int)> automate;
    std::function<void(int)> selectPreset;
    std::function<void(const juce::MidiMessage&)> midiControl;

    // Controls operated from the UI update JUCE's remembered wheel state too,
    // so a newly allocated voice starts with the current bend position.
    void sendControl(const juce::MidiMessage& message) { juce::Synthesiser::handleMidiEvent(message); }

    void prepare(double rate, int maximumBlockSize)
    {
        setCurrentPlaybackSampleRate(rate);
        for (int v = 0; v < getNumVoices(); ++v)
            static_cast<SynthVoice*>(getVoice(v))->prepare(maximumBlockSize);
    }

protected:
    void handleMidiEvent(const juce::MidiMessage& message) override
    {
        if (message.isSysEx() && message.getSysExDataSize() == 10)
        {
            const auto* d = message.getSysExData();
            const juce::uint8 tag[] = { 0x7d, 'M', 'y', 'S', 'y', 'n', 't', 'h' };
            if (std::equal(std::begin(tag), std::end(tag), d))
            {
                if (automate) automate(d[8], d[9]);
                return;
            }
        }
        if (message.isAllSoundOff())
        {
            allNotesOff(message.getChannel(), false);
            return;
        }
        if (message.isProgramChange() && selectPreset)
            selectPreset(message.getProgramChangeNumber());
        if (midiControl && (message.isPitchWheel() || message.isController()))
            midiControl(message);
        juce::Synthesiser::handleMidiEvent(message);
    }

    void renderVoices(juce::AudioBuffer<float>& buffer, int start, int count) override
    {
        juce::Synthesiser::renderVoices(buffer, start, count);
        const float* input[] = { buffer.getReadPointer(0, start), buffer.getReadPointer(1, start) };
        float* output[] = { buffer.getWritePointer(0, start), buffer.getWritePointer(1, start) };
        instrument.postProcess(input, output, count);
    }

private:
    MiniPlugin::Synth& instrument;
};
