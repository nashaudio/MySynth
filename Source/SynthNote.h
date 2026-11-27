// MyNote: one polyphonic voice. Each note has its own oscillators and state.
#pragma once
#include "SynthPlugin.h"

class MyNote : public DSP::Synth::Note
{
public:
    explicit MyNote(MySynth* synthesiser) : Note(synthesiser) {}
    MySynth* getSynthesiser() { return static_cast<MySynth*>(synthesiser); }

    void onStartNote(int pitch, float velocity) override;
    bool onStopNote(float velocity) override;
    void onPitchWheel(int value) override;
    void onControlChange(int controller, int value) override;
    bool process(float** outputBuffer, int numChannels, int numSamples) override;

private:
    // Declare note-level variables here.
    float fFrequency = 440.f;
    float fLevel = 1.f;
    Sine signalGenerator;
};
