// MySynth: the whole instrument. Start here to define its controls and presets.
#pragma once
#include <dsp.h>
using namespace DSP;
#include "SynthExtra.h"

// Paths are relative to the project, found from any of the supplied IDE builds.
inline constexpr const char* standaloneMidiFileDirectory = "Tests";
inline constexpr const char* synthesiserSoundDirectory = "Resources/Sounds";

class MySynth : public DSP::Synth
{
public:
    explicit MySynth(const char* resources = nullptr);
    ~MySynth() override;

    void setSampleRate(float sampleRate) override { stk::Stk::setSampleRate(sampleRate); }
    float getSampleRate() const override { return stk::Stk::sampleRate(); }

    // Process the combined voices, for example to add an instrument-wide effect.
    void postProcess(const float** inputBuffers, float** outputBuffers, int numSamples) override;
    void presetLoaded(int iPresetNum, const char* sPresetName) override;
    void optionChanged(int iOptionMenu, int iItem) override;
    void buttonPressed(int iButton) override;

    // Declare synthesiser-level member variables here.
};
