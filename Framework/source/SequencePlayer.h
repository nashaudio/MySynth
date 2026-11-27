#pragma once
#include <juce_audio_formats/juce_audio_formats.h>
#include "BachAutomation.h"
#include "SynthesiserAdapter.h"

// Owned by the processor. Mutations from the editor take its callback lock.
// File decoding happens before taking that lock; rendering performs no file IO.
class SequencePlayer
{
public:
    struct Data
    {
        juce::MidiMessageSequence events;
        juce::AudioBuffer<float> backing;
        double backingRate = 0;
        double duration = 0;
        bool bach = false;
        juce::String name;
    };

    static std::unique_ptr<Data> load(const juce::File& file, juce::String& error)
    {
        auto stream = file.createInputStream();
        juce::MidiFile midi;
        if (stream == nullptr || !midi.readFrom(*stream) || midi.getNumTracks() == 0)
        {
            error = "Could not read MIDI file: " + file.getFileName();
            return {};
        }
        midi.convertTimestampTicksToSeconds();
        auto result = std::make_unique<Data>();
        result->name = file.getFileName();
        result->bach = file.getFileNameWithoutExtension().equalsIgnoreCase("Bach");
        const bool saintSaens = file.getFileNameWithoutExtension().equalsIgnoreCase("SaintSaens");
        if (saintSaens && midi.getNumTracks() < 2)
        {
            error = "SaintSaens.mid is missing the lesson melody track";
            return {};
        }

        juce::MidiMessageSequence merged;
        // Saint-Saens track 0 contains accompaniment; track 1 is the lesson solo.
        for (int t = 0; t < midi.getNumTracks(); ++t)
            if (!saintSaens || t == 1)
                merged.addSequence(*midi.getTrack(t), 0.0);
        int volume[16];
        std::fill(std::begin(volume), std::end(volume), 127);
        for (int e = 0; e < merged.getNumEvents(); ++e)
        {
            auto message = merged.getEventPointer(e)->message;
            if (message.isMetaEvent() || message.isSysEx() || message.isControllerOfType(64))
                continue; // The lesson MIDI intentionally ignores sustain pedal.
            if (message.isControllerOfType(7))
                volume[message.getChannel() - 1] = message.getControllerValue();
            if (saintSaens && message.isNoteOn())
                message.setVelocity(volume[message.getChannel() - 1] / 127.f);
            result->events.addEvent(message);
        }

        if (result->bach)
            for (const auto& event : lessons::bachAutomation)
            {
                auto message = lessonControlMessage(event.control, event.value);
                message.setTimeStamp(event.seconds());
                result->events.addEvent(message);
            }
        result->events.sort();
        result->duration = juce::jmax(0.001, result->events.getEndTime());

        if (saintSaens)
        {
            const auto backingFile = file.getSiblingFile("SaintSaens.wav");
            juce::AudioFormatManager formats;
            formats.registerBasicFormats();
            auto reader = std::unique_ptr<juce::AudioFormatReader>(formats.createReaderFor(backingFile));
            if (reader == nullptr || reader->lengthInSamples > std::numeric_limits<int>::max() - 4)
            {
                error = "Could not read SaintSaens.wav backing audio";
                return {};
            }
            result->backing.setSize(2, static_cast<int>(reader->lengthInSamples));
            if (!reader->read(&result->backing, 0, result->backing.getNumSamples(), 0, true, true))
            {
                error = "Could not decode SaintSaens.wav backing audio";
                return {};
            }
            result->backingRate = reader->sampleRate;
            result->duration = juce::jmax(result->duration, reader->lengthInSamples / reader->sampleRate);
        }
        error.clear();
        return result;
    }

    void setData(std::unique_ptr<Data> next)
    {
        data = std::move(next);
        playing = false;
        position = 0;
        nextEvent = 0;
        resetPending = true;
        loopStart = 0;
        loopEnd = getDuration();
    }

    void prepare(double newRate)
    {
        const double seconds = position / rate;
        rate = newRate;
        seek(seconds);
    }
    void play()
    {
        if (data == nullptr) return;
        if (position >= endSample()) seek(looping ? loopStart : 0);
        playing = true;
    }
    void stop() { playing = false; seek(0); }
    void seek(double seconds)
    {
        position = juce::jlimit<juce::int64>(0, lengthSamples(), std::llround(seconds * rate));
        nextEvent = 0;
        if (data != nullptr)
            while (nextEvent < data->events.getNumEvents()
                   && eventSample(nextEvent) < position)
                ++nextEvent;
        resetPending = true;
    }
    void setLoopRange(double start, double end)
    {
        loopStart = juce::jlimit(0.0, juce::jmax(0.0, getDuration() - 1.0 / rate), start);
        loopEnd = juce::jlimit(loopStart + 1.0 / rate, juce::jmax(loopStart + 1.0 / rate, getDuration()), end);
    }

    void render(juce::MidiBuffer& midi, juce::AudioBuffer<float>& backing, int count)
    {
        if (resetPending)
        {
            resetAt(midi, 0);
            resetPending = false;
        }
        int offset = 0;
        while (playing && data != nullptr && offset < count)
        {
            if (looping && position >= endSample()) seek(loopStart);
            if (resetPending) { resetAt(midi, offset); resetPending = false; }
            const auto remaining = endSample() - position;
            const int chunk = static_cast<int>(juce::jmin<juce::int64>(count - offset, remaining));
            const auto end = position + chunk;
            while (nextEvent < data->events.getNumEvents() && eventSample(nextEvent) < end)
            {
                midi.addEvent(data->events.getEventPointer(nextEvent)->message,
                              offset + static_cast<int>(juce::jmax<juce::int64>(0, eventSample(nextEvent) - position)));
                ++nextEvent;
            }
            addBacking(backing, offset, chunk);
            position = end;
            offset += chunk;
            if (position >= endSample())
            {
                if (looping)
                {
                    seek(loopStart);
                    if (offset < count) { resetAt(midi, offset); resetPending = false; }
                }
                else
                {
                    playing = false;
                    if (offset < count) panic(midi, offset);
                    else resetPending = true;
                }
            }
        }
    }

    static void panic(juce::MidiBuffer& midi, int offset)
    {
        for (int channel = 1; channel <= 16; ++channel)
        {
            midi.addEvent(juce::MidiMessage::controllerEvent(channel, 64, 0), offset);
            midi.addEvent(juce::MidiMessage::allNotesOff(channel), offset);
            midi.addEvent(juce::MidiMessage::allSoundOff(channel), offset);
            midi.addEvent(juce::MidiMessage::allControllersOff(channel), offset);
            midi.addEvent(juce::MidiMessage::pitchWheel(channel, 8192), offset);
        }
    }

    double getPosition() const { return position / rate; }
    double getDuration() const { return data != nullptr ? data->duration : 0; }
    const Data* getData() const { return data.get(); }
    bool playing = false;
    bool looping = false;
    double loopStart = 0, loopEnd = 0;

private:
    juce::int64 eventSample(int index) const
    {
        return std::llround(data->events.getEventPointer(index)->message.getTimeStamp() * rate);
    }
    juce::int64 lengthSamples() const
    {
        return data != nullptr ? juce::jmax<juce::int64>(1, std::llround(data->duration * rate) + 1) : 0;
    }
    juce::int64 endSample() const
    {
        return looping && loopEnd < getDuration() ? juce::jmax<juce::int64>(1, std::llround(loopEnd * rate)) : lengthSamples();
    }
    void resetAt(juce::MidiBuffer& midi, int offset)
    {
        panic(midi, offset);
        // Chase controllers, program changes and assignment automation after a seek.
        // Only the latest value of each is needed, keeping the audio callback bounded.
        int controllers[16][128];
        int wheels[16], programs[16], controls[128];
        std::fill(&controllers[0][0], &controllers[0][0] + 16 * 128, -1);
        std::fill(std::begin(wheels), std::end(wheels), -1);
        std::fill(std::begin(programs), std::end(programs), -1);
        std::fill(std::begin(controls), std::end(controls), -1);
        if (data == nullptr) return;
        for (int i = 0; i < nextEvent; ++i)
        {
            const auto& m = data->events.getEventPointer(i)->message;
            if (m.isSysEx()) controls[m.getSysExData()[8]] = m.getSysExData()[9];
            else if (m.isController()) controllers[m.getChannel() - 1][m.getControllerNumber()] = m.getControllerValue();
            else if (m.isPitchWheel()) wheels[m.getChannel() - 1] = m.getPitchWheelValue();
            else if (m.isProgramChange()) programs[m.getChannel() - 1] = m.getProgramChangeNumber();
        }
        for (int c = 0; c < 16; ++c)
        {
            if (programs[c] >= 0) midi.addEvent(juce::MidiMessage::programChange(c + 1, programs[c]), offset);
            for (int n = 0; n < 128; ++n)
                if (controllers[c][n] >= 0 && n != 120 && n != 123)
                    midi.addEvent(juce::MidiMessage::controllerEvent(c + 1, n, controllers[c][n]), offset);
            if (wheels[c] >= 0) midi.addEvent(juce::MidiMessage::pitchWheel(c + 1, wheels[c]), offset);
        }
        for (int c = 0; c < 128; ++c)
            if (controls[c] >= 0) midi.addEvent(lessonControlMessage(c, controls[c]), offset);
    }

    void addBacking(juce::AudioBuffer<float>& output, int start, int count) const
    {
        const int length = data->backing.getNumSamples();
        if (length == 0) return;
        const double ratio = data->backingRate / rate;
        // Cubic resampling on the MIDI sample clock: pitch, duration and seeking
        // stay aligned at 44.1, 48, 96 kHz and when the audio device changes rate.
        for (int c = 0; c < juce::jmin(2, output.getNumChannels()); ++c)
        {
            const float* input = data->backing.getReadPointer(c);
            float* out = output.getWritePointer(c, start);
            for (int i = 0; i < count; ++i)
            {
                const double source = (position + i) * ratio;
                const auto index = static_cast<juce::int64>(std::floor(source));
                if (index >= length) break;
                const float f = static_cast<float>(source - index);
                const auto sample = [&](int delta) { return input[juce::jlimit<juce::int64>(0, length - 1, index + delta)]; };
                const float a = sample(-1), b = sample(0), c1 = sample(1), d = sample(2);
                out[i] += b + 0.5f * f * (c1 - a + f * (2*a - 5*b + 4*c1 - d + f * (3*(b - c1) + d - a)));
            }
        }
    }

    std::unique_ptr<Data> data;
    double rate = 44100;
    juce::int64 position = 0;
    int nextEvent = 0;
    bool resetPending = false;
};
