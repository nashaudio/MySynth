#include "PluginProcessor.h"
#include "PluginEditor.h"

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter();
#include <juce_audio_plugin_client/Standalone/juce_StandaloneFilterWindow.h>
#include <iostream>
#include <stdexcept>
#include <sstream>

namespace
{
int checks = 0;
void check(bool condition, const char* description)
{
    ++checks;
    if (!condition) throw std::runtime_error(description);
}
void near(double actual, double expected, double tolerance, const char* description)
{
    check(std::abs(actual - expected) <= tolerance, description);
}
void process(PluginProcessor& processor, juce::AudioBuffer<float>& output, juce::MidiBuffer& midi)
{
    processor.processBlock(output, midi);
    bool finite = true;
    for (int c = 0; c < output.getNumChannels(); ++c)
        for (int i = 0; i < output.getNumSamples(); ++i)
            finite = finite && std::isfinite(output.getSample(c, i));
    check(finite, "Finite audio output");
}

struct TestInstrument : MiniPlugin::Synth
{
    struct TestNote : MiniPlugin::Note
    {
        explicit TestNote(TestInstrument* s) : Note(s) {}
        void onStartNote(int, float) override { release = -1; }
        bool onStopNote(float) override { release = 12; return false; }
        void onPitchWheel(int value) override { wheel = value; }
        void onControlChange(int, int) override { ++controllers; }
        bool process(float** out, int channels, int samples) override
        {
            for (int i = 0; i < samples; ++i)
            {
                const float sample = release == 0 ? 0.f : 1.f;
                for (int c = 0; c < channels; ++c) out[c][i] = sample;
                if (release > 0) --release;
            }
            return release != 0;
        }
        int release = -1, wheel = 0, controllers = 0;
    };
    explicit TestInstrument(int voices)
    {
        for (int v = 0; v < voices; ++v) notes[v] = new TestNote(this);
        parameters = { klang::Dial("Gain", 0.f, 1.f, 1.f) };
    }
    ~TestInstrument() override { for (auto* n : notes) delete n; }
    void setSampleRate(float r) override { rate = r; }
    float getSampleRate() const override { return rate; }
    void postProcess(const float** in, float** out, int samples) override
    {
        for (int c = 0; c < 2; ++c)
            for (int s = 0; s < samples; ++s) out[c][s] = in[c][s] * static_cast<float>(parameters[0]);
    }
    float rate = 48000;
};

void testVoices()
{
    TestInstrument instrument(2);
    SynthEngine engine(instrument);
    engine.prepare(48000, 64);
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.f), 7);
    midi.addEvent(juce::MidiMessage::noteOn(1, 64, 1.f), 11);
    midi.addEvent(juce::MidiMessage::noteOff(1, 60), 19);
    midi.addEvent(juce::MidiMessage::pitchWheel(1, 10000), 40);
    engine.automate = [&](int, int value) { instrument.parameters[0].set(value / 127.f); };
    midi.addEvent(lessonControlMessage(0, 0), 55);
    audio.clear();
    engine.renderNextBlock(audio, midi, 0, 128);
    near(audio.getSample(0, 6), 0, 0, "Sample-accurate note start");
    near(audio.getSample(0, 7), 1, 0, "First voice onset");
    near(audio.getSample(0, 11), 2, 0, "Student voices sum rather than overwrite");
    near(audio.getSample(0, 30), 2, 0, "Release callback keeps voice alive");
    near(audio.getSample(0, 31), 1, 0, "Finished release returns the voice");
    near(audio.getSample(0, 54), 1, 0, "Automation leaves preceding samples untouched");
    near(audio.getSample(0, 55), 0, 0, "Automation and postProcess change on the event sample");
    near(static_cast<TestInstrument::TestNote*>(instrument.notes[1])->wheel, 10000, 0, "Pitch wheel forwarded");
    check(!engine.getVoice(0)->isVoiceActive(), "Release completion clears JUCE voice");
    engine.allNotesOff(0, false);
    check(!engine.getVoice(1)->isVoiceActive(), "Forced stop overrides student release");

    // Repeated allocations steal voices instead of leaving new notes silent.
    for (int n = 0; n < 40; ++n) engine.noteOn(1, 40 + n, 1.f);
    check(engine.getNumVoices() == 2 && engine.getVoice(0)->isVoiceActive()
          && engine.getVoice(1)->isVoiceActive(), "JUCE voice stealing");

    DSP::Wavetable wave;
    DSP::FunctionP generator = [](float phase, MiniPlugin::Synth::Note*) { return std::sin(phase); };
    wave.generate(generator, instrument.notes[0]);
    wave.distort(generator, instrument.notes[0]);
    check(std::isfinite(wave.tick()), "Legacy note-aware wavetable callbacks remain available");
}

void testProcessor(const juce::File& root)
{
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_Standalone);
    PluginProcessor processor;
    processor.prepareToPlay(48000, 128);
    check(processor.acceptsMidi() && !processor.producesMidi(), "Instrument MIDI metadata");
    check(processor.getTotalNumInputChannels() == 0 && processor.getTotalNumOutputChannels() == 2, "Stereo instrument buses");
    check(processor.getParameters().size() == 10 && processor.getNumPrograms() == 3, "Host parameters and presets exposed");
    check(processor.getSynth()->getWavetable(0) != nullptr, "Original sample wavetables found");
    DSP::Wavetable sample;
    sample = *processor.getSynth()->getWavetable(0);
    check(std::isfinite(sample.tick()), "Original sample wavetable can be copied and played");
    juce::AudioBuffer<float> audio(2, 513);
    juce::MidiBuffer midi;
    midi.addEvent(juce::MidiMessage::noteOn(1, 69, 0.5f), 37);
    midi.addEvent(juce::MidiMessage::noteOff(1, 69), 333);
    process(processor, audio, midi);
    near(audio.getMagnitude(0, 0, 37), 0, 0, "Processor respects host MIDI offsets");
    check(audio.getMagnitude(0, 50, 250) > 0.1f, "Default student sine produces audio");
    near(audio.getMagnitude(0, 333, 180), 0, 0, "Default note stops immediately");
    check(midi.isEmpty(), "Internal automation never leaks as MIDI output");

    processor.getKeyboardState().noteOn(1, 64, 0.6f);
    process(processor, audio, midi);
    check(audio.getMagnitude(0, 513) > 0.1f, "Onscreen keyboard reaches synth");
    processor.panic();
    process(processor, audio, midi);
    near(audio.getMagnitude(0, 513), 0, 0, "Panic silences voices");
    check(!processor.getKeyboardState().isNoteOn(1, 64), "Panic clears onscreen keyboard");

    processor.setControlValue(5, 0.731f);
    juce::MemoryBlock state;
    processor.getStateInformation(state);
    processor.setControlValue(5, 0.1f);
    processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    near(processor.getControlValue(5), 0.731f, 0.00001, "State restores raw control values");
    processor.setCurrentProgram(1);
    process(processor, audio, midi);
    near(processor.getControlValue(5), 0, 0, "Preset applies its control values");

    const auto files = processor.getStandaloneMidiFiles();
    check(files.size() == 5 && files[0].getFileName() == "Bach.mid", "All five MIDI examples with Bach first");
    check(processor.setStandaloneMidiFile(root.getChildFile("Tests/Bach.mid")), "Load Bach assignment MIDI");
    processor.seek(20.0);
    processor.playStandaloneMidiFile();
    audio.setSize(2, 1);
    process(processor, audio, midi);
    int expected[4] = {};
    for (const auto& event : lessons::bachAutomation)
        if (event.seconds() <= 20.0) expected[event.control - 5] = event.value;
    for (int c = 5; c <= 8; ++c)
        near(processor.getControlValue(c), c == 7 ? juce::jmin(1.f, expected[c-5] / 100.f) : expected[c-5] / 127.f,
             0.00001, "Bach seek chases the assignment's exact automation values");
    processor.stopStandaloneMidiFile();
    process(processor, audio, midi);
    near(audio.getMagnitude(0, 1), 0, 0, "Stop clears sounding sequence notes");
    near(processor.getPlayback().position, 0, 0, "Stop rewinds sequence");

    check(!processor.setStandaloneMidiFile(root.getChildFile("Tests/missing.mid")), "Missing MIDI reports failure");
    check(processor.getSequenceError().isNotEmpty(), "Load failure has a visible error");
    check(processor.setStandaloneMidiFile(root.getChildFile("Tests/Bach.mid")), "Valid load clears failure");

    auto editor = std::unique_ptr<juce::AudioProcessorEditor>(processor.createEditor());
    check(editor->getWidth() == 400 && editor->getHeight() == 300, "Instrument editor matches MyEffect dimensions");
    const auto saveImage = [&](const juce::File& file)
    {
        auto stream = file.createOutputStream();
        check(stream != nullptr, "Create UI snapshot");
        stream->setPosition(0);
        stream->truncate();
        juce::PNGImageFormat format;
        check(format.writeImageToStream(editor->createComponentSnapshot(editor->getLocalBounds()), *stream), "Render UI snapshot");
    };
    saveImage(root.getChildFile("Build/Validation/editor.png"));
    editor->handleCommandMessage(0x4d594154);
    check(editor->getWidth() == 900, "Analysis panel docks alongside the synth");
    saveImage(root.getChildFile("Build/Validation/analysis.png"));
}

template<class T, class Predicate>
T* findComponent(juce::Component& root, Predicate matches)
{
    if (auto* component = dynamic_cast<T*>(&root))
        if (matches(*component)) return component;
    for (auto* child : root.getChildren())
        if (auto* component = findComponent<T>(*child, matches)) return component;
    return nullptr;
}

void testStandaloneControls(const juce::File& root)
{
    const auto piano = [](auto&) { return true; };
    const auto progress = [](auto& slider) { return slider.getName() == "Playback progress"; };
    const auto loop = [](auto& button) { return button.getButtonText() == "Loop"; };
    juce::AudioProcessor::setTypeOfNextNewPlugin(juce::AudioProcessor::wrapperType_VST3);
    {
        PluginProcessor plugin;
        auto editor = std::unique_ptr<juce::AudioProcessorEditor>(plugin.createEditor());
        check(editor->getWidth() == 400 && editor->getHeight() == 300, "Hosted instrument uses MyEffect editor dimensions");
        check(findComponent<juce::MidiKeyboardComponent>(*editor, piano) == nullptr,
              "Hosted plugin contains no piano keyboard");
        check(findComponent<juce::Slider>(*editor, progress) == nullptr
              && findComponent<juce::ToggleButton>(*editor, loop) == nullptr,
              "Hosted plugin contains no lesson progress or loop controls");
        check(!editor->keyPressed(juce::KeyPress('a')), "Hosted editor leaves computer keyboard notes to its host");
        editor->handleCommandMessage(0x4d594154);
        check(editor->getWidth() == 400 && editor->getHeight() == 300, "Standalone Tools commands do not resize a hosted plugin");
    }

    juce::Array<juce::StandalonePluginHolder::PluginInOuts> channels;
    channels.add({ 0, 0 });
    auto holder = std::make_unique<juce::StandalonePluginHolder>
        (nullptr, false, juce::String(), nullptr, channels, false);
    check(holder->deviceManager.getCurrentAudioDevice() == nullptr, "Standalone UI regression opens no audio device");
    juce::StandaloneFilterWindow window("Standalone controls regression", juce::Colours::grey, std::move(holder));
    auto* processor = dynamic_cast<PluginProcessor*>(window.getAudioProcessor());
    check(processor != nullptr && !window.isVisible(), "Standalone regression window stays hidden");
    auto* editor = processor->getActiveEditor();
    auto* content = window.getContentComponent();
    auto* keyboard = findComponent<juce::MidiKeyboardComponent>(*content, piano);
    auto* timeline = findComponent<juce::Slider>(*content, progress);
    auto* loopButton = findComponent<juce::ToggleButton>(*content, loop);
    check(editor && keyboard && timeline && loopButton, "Standalone host owns piano, progress and loop controls");
    check(!editor->isParentOf(keyboard) && !editor->isParentOf(timeline) && !editor->isParentOf(loopButton),
          "Standalone playback widgets are outside the plugin editor");
    check(editor->getWidth() == 400 && editor->getHeight() == 300, "Standalone embeds the compact plugin editor");
    const auto layout = [&]
    {
        const auto keys = content->getLocalArea(keyboard, keyboard->getLocalBounds());
        const auto strip = content->getLocalArea(timeline->getParentComponent(), timeline->getParentComponent()->getLocalBounds());
        check(keys.getX() == 0 && keys.getWidth() == content->getWidth() && keys.getBottom() == content->getHeight(),
              "Standalone keyboard spans the window and touches its bottom edge");
        check(strip.getY() == editor->getBottom() && keys.getY() > strip.getY(),
              "Transport strip begins directly below the plugin UI");
        const auto image = content->createComponentSnapshot(content->getLocalBounds());
        const auto panel = image.getPixelAt(1, strip.getY() + 1);
        const auto plugin = image.getPixelAt(1, editor->getY() + 1);
        check(panel.getBrightness() > plugin.getBrightness()
              && panel.getBrightness() - plugin.getBrightness() < 0.15f,
              "Transport background is slightly lighter than the plugin UI");
    };
    const auto snapshot = [&](const char* name)
    {
        auto stream = root.getChildFile("Build/Validation").getChildFile(name).createOutputStream();
        check(stream != nullptr, "Create standalone UI snapshot");
        stream->setPosition(0);
        stream->truncate();
        check(juce::PNGImageFormat().writeImageToStream(content->createComponentSnapshot(content->getLocalBounds()), *stream),
              "Render standalone UI snapshot");
    };
    layout();
    snapshot("standalone.png");
    check(content->keyPressed(juce::KeyPress('a')), "Standalone host forwards computer-keyboard note mappings");
    processor->prepareToPlay(48000, 128);
    check(processor->setStandaloneMidiFile(root.getChildFile("Tests/Bach.mid")), "Host transport loads the lesson MIDI");
    juce::Thread::sleep(80);
    juce::Timer::callPendingTimersSynchronously();
    timeline->setValue(12.5, juce::sendNotificationSync);
    near(processor->getPlayback().position, 12.5, 0.001, "Host progress control seeks the lesson");
    loopButton->setToggleState(true, juce::dontSendNotification);
    loopButton->onClick();
    juce::Thread::sleep(80);
    juce::Timer::callPendingTimersSynchronously();
    check(processor->getPlayback().looping && timeline->getSliderStyle() == juce::Slider::ThreeValueHorizontal,
          "Host Loop control enables range handles");
    timeline->setMinAndMaxValues(2.0, 5.0, juce::sendNotificationSync);
    near(processor->getPlayback().loopStart, 2.0, 0.001, "Host loop start reaches the sequence player");
    near(processor->getPlayback().loopEnd, 5.0, 0.001, "Host loop end reaches the sequence player");
    loopButton->setToggleState(false, juce::dontSendNotification);
    loopButton->onClick();
    processor->stopStandaloneMidiFile();
    juce::AudioBuffer<float> audio(2, 128);
    juce::MidiBuffer midi;
    process(*processor, audio, midi);
    const auto key = keyboard->getRectangleForKey(60);
    const int keyX = juce::roundToInt(key.getCentreX());
    const int keyY = juce::roundToInt(key.getBottom() - 16.f);
    const auto unpressed = keyboard->createComponentSnapshot(keyboard->getLocalBounds()).getPixelAt(keyX, keyY);
    processor->getKeyboardState().noteOn(1, 60, 0.8f);
    juce::Thread::sleep(80);
    juce::Timer::callPendingTimersSynchronously();
    const auto pressed = keyboard->createComponentSnapshot(keyboard->getLocalBounds()).getPixelAt(keyX, keyY);
    check(pressed != unpressed, "Standalone piano displays the synth keyboard MIDI state");
    process(*processor, audio, midi);
    check(audio.getMagnitude(0, audio.getNumSamples()) > 0.1f, "Standalone keyboard MIDI state plays the synth engine");
    processor->getKeyboardState().noteOff(1, 60, 0.f);
    process(*processor, audio, midi);
    near(audio.getMagnitude(0, audio.getNumSamples()), 0, 0, "Standalone keyboard note release stops the synth");
    editor->handleCommandMessage(0x4d594154);
    check(editor->getWidth() == 900 && editor->getHeight() == 300, "Docked analysis preserves compact editor height");
    layout();
    snapshot("standalone-analysis.png");
    editor->handleCommandMessage(0x4d594154);
    layout();
    check(!window.isVisible(), "Standalone layout and piano tests remain headless");
    processor->releaseResources();
}

void testMetersAndSettings()
{
    PluginProcessor processor;
    processor.prepareToPlay(48000, 64);
    auto& parameters = processor.getSynth()->parameters;
    parameters[1].type = klang::Control::METER;
    parameters[2].type = klang::Control::BUTTON;
    parameters[1] = 0.75f;
    near(processor.getControlValue(1), 0.75, 0, "Meter reads DSP writes while audio is stopped");
    juce::AudioBuffer<float> audio(2, 64);
    juce::MidiBuffer midi;
    process(processor, audio, midi);
    near(static_cast<float>(parameters[1]), 0.75, 0, "Host synchronisation preserves DSP meter output");
    processor.setControlValue(1, 0.25f);
    process(processor, audio, midi);
    near(processor.getControlValue(1), 0.75, 0, "Host writes cannot overwrite a read-only meter");
    parameters[1] = klang::signal(0.125f);
    near(processor.getControlValue(1), 0.125, 0, "Signal assignment refreshes the meter without a host notification");
    parameters[1] << klang::signal(0.875f);
    near(processor.getControlValue(1), 0.875, 0, "Signal routing updates a meter");

    processor.setControlValue(0, 0.12345679f);
    processor.setControlValue(2, 1.f);
    const auto copied = processor.getStandaloneSettingsText();
    check(copied.find("{ \"Copied Preset\", { ") == 0, "Copied settings are a C++ preset entry");
    check(copied.substr(copied.size() - 5) == " } },", "Copied preset retains initializer punctuation");
    const auto begin = copied.find("{ ", copied.find("Copied Preset")) + 2;
    std::istringstream values(copied.substr(begin));
    for (unsigned int i = 0; i < parameters.count; ++i)
    {
        std::string literal;
        check(static_cast<bool>(std::getline(values, literal, ',')), "Copied settings contain every control");
        const bool output = parameters[i].type == klang::Control::METER
                         || parameters[i].type == klang::Control::BUTTON;
        near(std::stof(literal), output ? 0.f : processor.getControlValue(static_cast<int>(i)), 0,
             "Copied settings round-trip exactly and reset meters/buttons");
        if (i == 0) check(literal.find('f') != std::string::npos, "Fractional settings use float literals");
    }

    struct Listener : juce::AudioProcessorListener
    {
        int programs = 0;
        void audioProcessorParameterChanged(juce::AudioProcessor*, int, float) override {}
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& details) override
        {
            if (details.programChanged) ++programs;
        }
    } listener;
    processor.addListener(&listener);
    processor.setCurrentProgram(1);
    check(listener.programs > 0 && processor.getCurrentProgram() == 1, "Program selection notifies the standalone toolbar");
    process(processor, audio, midi);
    const int applied = listener.programs;
    juce::MemoryBlock state;
    processor.getStateInformation(state);
    processor.setStateInformation(state.getData(), static_cast<int>(state.getSize()));
    check(listener.programs > applied, "State restoration refreshes the standalone preset selector");
    processor.removeListener(&listener);
}

void testSequences(const juce::File& root)
{
    juce::String error;
    for (const auto* name : { "Bach.mid", "SaintSaens.mid", "Popcorn.mid", "Arpeggios1.mid", "Arpeggios2.mid" })
    {
        auto data = SequencePlayer::load(root.getChildFile("Tests").getChildFile(name), error);
        check(data != nullptr && error.isEmpty() && data->events.getNumEvents() > 0, "MIDI lesson decodes");
    }
    auto saint = SequencePlayer::load(root.getChildFile("Tests/SaintSaens.mid"), error);
    check(saint != nullptr && saint->backing.getNumSamples() > 0, "Saint-Saens backing decodes");
    juce::MidiFile original;
    auto input = root.getChildFile("Tests/SaintSaens.mid").createInputStream();
    check(original.readFrom(*input), "Read lesson reference");
    original.convertTimestampTicksToSeconds();
    int noteCount = 0, actualCount = 0, volume = 127;
    for (int e = 0; e < original.getTrack(1)->getNumEvents(); ++e)
    {
        const auto& m = original.getTrack(1)->getEventPointer(e)->message;
        if (m.isControllerOfType(7)) volume = m.getControllerValue();
        if (m.isNoteOn())
        {
            ++noteCount;
            bool found = false;
            for (int i = 0; i < saint->events.getNumEvents(); ++i)
            {
                const auto& transformed = saint->events.getEventPointer(i)->message;
                if (transformed.isNoteOn() && transformed.getTimeStamp() == m.getTimeStamp()
                    && transformed.getNoteNumber() == m.getNoteNumber())
                {
                    near(transformed.getVelocity(), volume, 0, "Saint-Saens CC7 becomes solo note velocity");
                    found = true;
                    break;
                }
            }
            check(found, "Saint-Saens solo note retained");
        }
    }
    for (int e = 0; e < saint->events.getNumEvents(); ++e)
    {
        const auto& m = saint->events.getEventPointer(e)->message;
        if (m.isNoteOn()) ++actualCount;
        check(!m.isControllerOfType(64), "Lesson sustain pedal ignored");
    }
    check(noteCount == actualCount, "Only Saint-Saens solo track is synthesised");
    std::cout << "Saint-Saens source rate: " << saint->backingRate << " Hz; duration: " << saint->duration << " s\n";

    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        auto data = SequencePlayer::load(root.getChildFile("Tests/SaintSaens.mid"), error);
        const float expected = data->backing.getSample(0, static_cast<int>(12.0 * data->backingRate));
        const float expectedLater = data->backing.getSample(0, static_cast<int>(std::llround(12.01 * data->backingRate)));
        SequencePlayer player;
        player.setData(std::move(data));
        player.prepare(rate);
        player.seek(12.0);
        player.play();
        juce::MidiBuffer midi;
        juce::AudioBuffer<float> backing(2, 1025);
        backing.clear();
        player.render(midi, backing, 1025);
        near(backing.getSample(0, 0), expected, 0.000001, "Backing seeks to the same source sample at every device rate");
        near(backing.getSample(0, static_cast<int>(std::llround(rate / 100))), expectedLater, 0.000001,
             "Resampled backing reaches the same musical time at every device rate");
        near(player.getPosition(), 12.0 + 1025.0 / rate, 1.0 / rate, "Backing and MIDI advance on the same clock");
        const auto beforeRateChange = player.getPosition();
        player.prepare(48000);
        near(player.getPosition(), beforeRateChange, 1.0 / 48000, "Sample-rate change preserves musical time");
        player.seek(player.getDuration() - 0.001);
        backing.clear(); midi.clear();
        player.render(midi, backing, 257);
        check(!player.playing, "Sequence stops at EOF");
        player.seek(player.getDuration() - 0.001);
        player.looping = true;
        player.play();
        backing.clear(); midi.clear();
        player.render(midi, backing, 257);
        check(player.playing && player.getPosition() < 0.01, "Loop wraps inside an audio block");
        bool panicFound = false;
        for (const auto event : midi) if (event.getMessage().isAllSoundOff()) panicFound = true;
        check(panicFound, "Loop boundary terminates old voices");
        player.setLoopRange(10.0, 10.002);
        player.seek(10.001);
        backing.clear(); midi.clear();
        player.render(midi, backing, 257);
        check(player.getPosition() >= 10.0 && player.getPosition() < 10.002,
              "Selected loop section wraps repeatedly inside one block");
    }

    // Every scheduled event must survive arbitrary block boundaries exactly once.
    SequencePlayer player;
    auto bach = SequencePlayer::load(root.getChildFile("Tests/Bach.mid"), error);
    const int expectedEvents = bach->events.getNumEvents();
    player.setData(std::move(bach)); player.prepare(48000); player.play();
    int observed = 0;
    juce::int64 clock = 0;
    juce::AudioBuffer<float> backing(2, 997);
    while (player.playing)
    {
        juce::MidiBuffer midi;
        backing.clear();
        player.render(midi, backing, 997);
        for (const auto event : midi)
        {
            const auto m = event.getMessage();
            if (m.isNoteOn() || m.isNoteOff() || m.isSysEx())
            {
                const auto& expected = player.getData()->events.getEventPointer(observed++)->message;
                near(static_cast<double>(clock + event.samplePosition), std::llround(expected.getTimeStamp() * 48000), 0,
                     "Bach event is scheduled on the exact sample without duplication");
            }
        }
        clock += 997;
    }
    check(observed == expectedEvents, "All Bach notes and automation events played");
}
}

int main(int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI initialise;
    try
    {
        const juce::File root(argc > 1 ? juce::String(argv[1]) : juce::File::getCurrentWorkingDirectory().getFullPathName());
        root.getChildFile("Build/Validation").createDirectory();
        testVoices();
        testProcessor(root);
        testStandaloneControls(root);
        testMetersAndSettings();
        testSequences(root);
        std::cout << "PASS: " << checks << " checks\n";
        return 0;
    }
    catch (const std::exception& error)
    {
        std::cerr << "FAIL after " << checks << " checks: " << error.what() << "\n";
        return 1;
    }
}
