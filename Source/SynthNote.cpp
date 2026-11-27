#include "SynthNote.h"

void MyNote::onStartNote(int pitch, float velocity)
{
    fFrequency = 440.f * std::pow(2.f, (pitch - 69.f) / 12.f);
    fLevel = velocity;
    signalGenerator.reset();
    signalGenerator.setFrequency(fFrequency);
}

// Return true to stop immediately; return false to render a release envelope.
bool MyNote::onStopNote(float velocity)
{
    return true;
}

void MyNote::onPitchWheel(int value)
{
    // Raw MIDI pitch bend: 0..16383, centred at 8192.
}

void MyNote::onControlChange(int controller, int value)
{
    // Raw MIDI controller number and value: 0..127.
}

// Write this note's stereo audio. The framework mixes the voices together.
// Return false when a release envelope has finished and the voice can be reused.
bool MyNote::process(float** outputBuffer, int numChannels, int numSamples)
{
    float* output[2] = { outputBuffer[0], outputBuffer[1] };
    // float gain = parameters[0];
    while (numSamples--)
    {
        const float sample = signalGenerator.tick() * fLevel;
        *output[0]++ = sample;
        *output[1]++ = sample;
    }
    return true;
}
