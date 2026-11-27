#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "../../Source/SynthPlugin.h"

#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>

// Keep exactly the same student translation units in VS, Xcode and CMake.
#include "../../Source/SynthExtra.cpp"
#include "../../Source/SynthNote.cpp"
#include "../../Source/SynthPlugin.cpp"
#include "include.cpp"

PluginProcessor::PluginProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true))
{
    const auto sounds = findProjectDirectory(synthesiserSoundDirectory);
    const auto resources = sounds.getFullPathName() + juce::File::getSeparatorString();
    instrument = std::make_unique<MySynth>(sounds.isDirectory() ? resources.toRawUTF8() : nullptr);
    auto& controls = instrument->parameters;
    for (unsigned int i = 0; i < controls.count; ++i)
    {
        const auto& c = controls[i];
        const bool discrete = c.type == klang::Control::MENU || c.type == klang::Control::TOGGLE
                           || c.type == klang::Control::BUTTON;
        const float maximum = juce::jmax(c.min + 0.0001f, c.max);
        auto* parameter = new juce::AudioParameterFloat(
            juce::ParameterID("parameter" + juce::String(i), 1), c.name.c_str(),
            juce::NormalisableRange<float>(c.min, maximum, discrete ? 1.f : 0.f),
            juce::jlimit(c.min, maximum, c.initial));
        addParameter(parameter);
        controlParameters.push_back(parameter);
    }
    engine = std::make_unique<SynthEngine>(*instrument);
    engine->automate = [this](int index, int value)
    {
        const float normalised = index == 7 ? juce::jmin(1.f, value / 100.f) : value / 127.f;
        if (juce::isPositiveAndBelow(index, controlParameters.size()))
        {
            auto* p = controlParameters[static_cast<size_t>(index)];
            setControlValue(index, p->convertFrom0to1(normalised), false);
            synchroniseControls();
        }
    };
    engine->selectPreset = [this](int index) { applyProgram(index); synchroniseControls(); };
    engine->midiControl = [this](const juce::MidiMessage& m) { midiControl(m); };
}

PluginProcessor::~PluginProcessor() = default;

juce::File PluginProcessor::findProjectDirectory(const juce::String& name)
{
    for (auto base : { juce::File::getSpecialLocation(juce::File::currentExecutableFile).getParentDirectory(),
                       juce::File::getCurrentWorkingDirectory() })
        for (int level = 0; level < 10; ++level)
        {
            const auto candidate = base.getChildFile(name);
            if (candidate.isDirectory()) return candidate;
            const auto parent = base.getParentDirectory();
            if (parent == base) break;
            base = parent;
        }
    return juce::File::getCurrentWorkingDirectory().getChildFile(name);
}

int PluginProcessor::getNumPrograms() { return juce::jmax(1, static_cast<int>(instrument->presets.count)); }
const juce::String PluginProcessor::getProgramName(int index)
{
    return juce::isPositiveAndBelow(index, instrument->presets.count)
         ? juce::String(instrument->presets[index].name.c_str()) : juce::String("Default");
}
void PluginProcessor::setCurrentProgram(int index)
{
    if (juce::isPositiveAndBelow(index, instrument->presets.count))
    {
        currentProgram.store(index);
        requestedProgram.store(index);
        updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withProgramChanged(true));
    }
}
void PluginProcessor::applyProgram(int index)
{
    if (!juce::isPositiveAndBelow(index, instrument->presets.count)) return;
    currentProgram.store(index);
    const auto& preset = instrument->presets[index];
    for (unsigned int c = 0; c < preset.values.count && c < controlParameters.size(); ++c)
        setControlValue(static_cast<int>(c), preset.values[c], false);
    synchroniseControls();
    instrument->onPreset(index);
    instrument->presetLoaded(index, preset.name.c_str());
    for (auto* note : instrument->notes)
        if (note != nullptr) note->onPreset(index);
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withProgramChanged(true));
}
float PluginProcessor::getControlValue(int index) const
{
    if (!juce::isPositiveAndBelow(index, controlParameters.size())) return 0.f;
    const auto& control = instrument->parameters[index];
    if (control.type == klang::Control::METER)
    {
        // Meter writes do not notify the host. Read the DSP value even when audio
        // is stopped; retain the published value if the audio callback is busy.
        const juce::ScopedTryLock lock(getCallbackLock());
        if (lock.isLocked()) return static_cast<float>(control);
    }
    return controlParameters[static_cast<size_t>(index)]->get();
}
void PluginProcessor::setControlValue(int index, float value, bool notifyHost)
{
    if (!juce::isPositiveAndBelow(index, controlParameters.size())) return;
    auto* p = controlParameters[static_cast<size_t>(index)];
    const float normalised = p->convertTo0to1(value);
    if (notifyHost) p->setValueNotifyingHost(normalised);
    else static_cast<juce::AudioProcessorParameter*>(p)->setValue(normalised);
}
void PluginProcessor::synchroniseControls(bool broadcastWheels)
{
    for (unsigned int i = 0; i < controlParameters.size(); ++i)
    {
        auto& c = instrument->parameters[i];
        if (c.type == klang::Control::METER) continue; // DSP output, never a host input.
        const float value = getControlValue(static_cast<int>(i));
        if (static_cast<float>(c) == value) continue;
        c.set(value);
        if (broadcastWheels && c.type == klang::Control::WHEEL)
            for (int channel = 1; channel <= 16; ++channel)
                engine->sendControl(c.initial != 0
                    ? juce::MidiMessage::pitchWheel(channel, juce::jlimit(0, 16383, juce::roundToInt(value)))
                    : juce::MidiMessage::controllerEvent(channel, 1, juce::jlimit(0, 127, juce::roundToInt(value))));
        instrument->onControl(static_cast<int>(i), value);
        if (c.type == klang::Control::MENU) instrument->optionChanged(static_cast<int>(i), juce::roundToInt(value));
        if (c.type == klang::Control::BUTTON && value >= 0.5f) instrument->buttonPressed(static_cast<int>(i));
        for (auto* note : instrument->notes)
            if (note != nullptr) note->onControl(static_cast<int>(i), value);
    }
}
void PluginProcessor::midiControl(const juce::MidiMessage& message)
{
    for (unsigned int i = 0; i < instrument->parameters.count; ++i)
    {
        const auto& c = instrument->parameters[i];
        if (c.type != klang::Control::WHEEL) continue;
        const bool pitch = c.initial != 0;
        if (pitch && message.isPitchWheel()) setControlValue(static_cast<int>(i), static_cast<float>(message.getPitchWheelValue()), false);
        if (!pitch && message.isControllerOfType(1)) setControlValue(static_cast<int>(i), static_cast<float>(message.getControllerValue()), false);
    }
    synchroniseControls(false);
}

void PluginProcessor::prepareToPlay(double rate, int blockSize)
{
    instrument->setSampleRate(static_cast<float>(rate));
    klang::fs = static_cast<float>(rate);
    engine->prepare(rate, blockSize);
    analysisBuffer.setSampleRate(rate);
    backingBuffer.setSize(2, juce::jmax(1, blockSize));
    renderMidi.ensureSize(262144);
    sequence.prepare(rate);
    keyboardState.reset();
}
void PluginProcessor::releaseResources()
{
    engine->allNotesOff(0, false);
    keyboardState.reset();
}
bool PluginProcessor::isBusesLayoutSupported(const BusesLayout& layout) const
{
    return layout.getMainInputChannelSet().isDisabled()
        && layout.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}
void PluginProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    buffer.clear();
    const int program = requestedProgram.exchange(-1);
    if (program >= 0) applyProgram(program);
    synchroniseControls();

    // Hosts may send larger blocks than prepareToPlay advertised. Process bounded
    // chunks so voice and backing scratch buffers never allocate on the audio thread.
    int start = 0;
    while (start < buffer.getNumSamples())
    {
        const int count = juce::jmin(backingBuffer.getNumSamples(), buffer.getNumSamples() - start);
        renderMidi.clear();
        if (panicPending.exchange(false))
        {
            SequencePlayer::panic(renderMidi, 0);
            keyboardState.reset();
        }
        backingBuffer.clear();
        sequence.render(renderMidi, backingBuffer, count);
        renderMidi.addEvents(midi, start, count, -start);
        keyboardState.processNextMidiBuffer(renderMidi, 0, count, true);
        juce::AudioBuffer<float> output(buffer.getArrayOfWritePointers(), buffer.getNumChannels(), start, count);
        engine->renderNextBlock(output, renderMidi, 0, count);
        for (int c = 0; c < juce::jmin(2, buffer.getNumChannels()); ++c)
            buffer.addFrom(c, start, backingBuffer, c, 0, count);
        start += count;
    }
    if (bypassed.load()) buffer.clear();
    for (unsigned int i = 0; i < instrument->parameters.count; ++i)
        if (instrument->parameters[i].type == klang::Control::METER)
            setControlValue(static_cast<int>(i), static_cast<float>(instrument->parameters[i]), false);
    if (wrapperType == juce::AudioProcessor::wrapperType_Standalone) analysisBuffer.push(buffer);
    midi.clear();
}

juce::Array<juce::File> PluginProcessor::getStandaloneMidiFiles() const
{
    auto files = findProjectDirectory(standaloneMidiFileDirectory).findChildFiles(juce::File::findFiles, false, "*.mid;*.midi");
    files.sort();
    juce::Array<juce::File> ordered;
    for (const auto* name : { "Bach.mid", "SaintSaens.mid", "Popcorn.mid", "Arpeggios1.mid", "Arpeggios2.mid" })
        for (const auto& file : files)
            if (file.getFileName().equalsIgnoreCase(name)) ordered.add(file);
    for (const auto& file : files)
        if (!ordered.contains(file)) ordered.add(file);
    return ordered;
}
bool PluginProcessor::setStandaloneMidiFile(const juce::File& file)
{
    juce::String error;
    auto loaded = SequencePlayer::load(file, error);
    const juce::ScopedLock lock(getCallbackLock());
    sequenceError = error;
    if (loaded == nullptr) return false;
    sequence.setData(std::move(loaded));
    keyboardState.reset();
    return true;
}
void PluginProcessor::playStandaloneMidiFile() { const juce::ScopedLock lock(getCallbackLock()); sequence.play(); }
void PluginProcessor::stopStandaloneMidiFile() { const juce::ScopedLock lock(getCallbackLock()); sequence.stop(); keyboardState.reset(); }
void PluginProcessor::seek(double seconds) { const juce::ScopedLock lock(getCallbackLock()); sequence.seek(seconds); keyboardState.reset(); }
void PluginProcessor::setLooping(bool value) { const juce::ScopedLock lock(getCallbackLock()); sequence.looping = value; }
void PluginProcessor::setLoopRange(double start, double end) { const juce::ScopedLock lock(getCallbackLock()); sequence.setLoopRange(start, end); }
PluginProcessor::Playback PluginProcessor::getPlayback() const
{
    const juce::ScopedLock lock(getCallbackLock());
    return { sequence.getPosition(), sequence.getDuration(), sequence.playing, sequence.looping,
             sequence.getData() != nullptr ? sequence.getData()->name : juce::String(), sequence.loopStart, sequence.loopEnd };
}
juce::String PluginProcessor::getSequenceError() const { const juce::ScopedLock lock(getCallbackLock()); return sequenceError; }

juce::AudioProcessorEditor* PluginProcessor::createEditor() { return new PluginEditor(*this); }
void PluginProcessor::getStateInformation(juce::MemoryBlock& data)
{
    juce::ValueTree state("MySynthState");
    state.setProperty("program", currentProgram.load(), nullptr);
    for (unsigned int i = 0; i < controlParameters.size(); ++i)
        state.setProperty("parameter" + juce::String(i), getControlValue(static_cast<int>(i)), nullptr);
    if (auto xml = state.createXml()) copyXmlToBinary(*xml, data);
}
void PluginProcessor::setStateInformation(const void* data, int size)
{
    const auto xml = getXmlFromBinary(data, size);
    if (xml == nullptr || !xml->hasTagName("MySynthState")) return;
    const auto state = juce::ValueTree::fromXml(*xml);
    currentProgram.store(juce::jlimit(0, getNumPrograms() - 1, static_cast<int>(state.getProperty("program", 0))));
    requestedProgram.store(-1);
    for (unsigned int i = 0; i < controlParameters.size(); ++i)
    {
        const juce::Identifier property("parameter" + juce::String(i));
        if (state.hasProperty(property)) setControlValue(static_cast<int>(i), static_cast<float>(state[property]), false);
    }
    updateHostDisplay(juce::AudioProcessorListener::ChangeDetails{}.withProgramChanged(true));
}
std::string PluginProcessor::getStandaloneSettingsText() const
{
    std::vector<float> values;
    values.reserve (instrument->parameters.count);

    {
        const juce::ScopedLock lock (getCallbackLock());
        for (unsigned int p = 0; p < instrument->parameters.count; ++p)
        {
            const auto& parameter = instrument->parameters[p];
            values.push_back (parameter.type == DSP::Parameter::METER || parameter.type == DSP::Parameter::BUTTON
                                  ? 0.f : getControlValue (static_cast<int> (p)));
        }
    }

    std::ostringstream text;
    text.imbue (std::locale::classic());
    text << "{ \"Copied Preset\", { ";

    for (std::size_t i = 0; i < values.size(); ++i)
    {
        if (i != 0)
            text << ", ";

        const auto value = values[i];
        if (! std::isfinite (value))
            text << "0";
        else if (value == 0.f && std::signbit (value))
            text << "-0.f";
        else
        {
            std::ostringstream literal;
            literal.imbue (std::locale::classic());
            literal << std::setprecision (std::numeric_limits<float>::max_digits10) << value;
            const auto scalar = literal.str();
            text << scalar;
            if (scalar.find_first_of (".eE") != std::string::npos)
                text << 'f';
        }
    }

    text << " } },";
    return text.str();
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new PluginProcessor(); }
