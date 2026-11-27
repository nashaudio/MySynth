#include "SynthPlugin.h"
#include "SynthNote.h"

MySynth::MySynth(const char* resources) : Synth(resources)
{
    // PARAMETERS: describe the interface using Klang's control names.
    // Dial and Slider accept (label, minimum, maximum, initial value).
    // Also available: Button, Toggle, Menu, Meter, PitchBend and ModWheel.
    // Controls can be grouped and given an explicit { x, y, width, height }.
    // Bach's assignment automation addresses parameters 5, 6, 7 and 8.
    parameters = {
        Dial("Param 0"), Dial("Param 1"), Dial("Param 2"), Dial("Param 3"), Dial("Param 4"),
        Dial("Param 5"), Dial("Param 6"), Dial("Param 7"), Dial("Param 8"), Dial("Param 9"),
    };
    presets = {
        { "Preset 1", { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
        { "Preset 2", { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
        { "Preset 3", { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 } },
    };
    for (int n = 0; n < 32; ++n)
        notes[n] = new MyNote(this);
    // Initialise synthesiser-level variables here.
}

MySynth::~MySynth()
{
    for (auto* note : notes)
        delete note;
}

void MySynth::presetLoaded(int iPresetNum, const char* sPresetName)
{
    // A preset has been loaded. Retrieve its values from parameters[index].
}

void MySynth::optionChanged(int iOptionMenu, int iItem)
{
    // Menu iOptionMenu has been changed to item iItem (both zero-based).
}

void MySynth::buttonPressed(int iButton)
{
    // Button iButton has been pressed.
}

void MySynth::postProcess(const float** inputBuffers, float** outputBuffers, int numSamples)
{
    const float* input[2] = { inputBuffers[0], inputBuffers[1] };
    float* output[2] = { outputBuffers[0], outputBuffers[1] };
    while (numSamples--)
    {
        const float in0 = *input[0]++, in1 = *input[1]++;
        float& out0 = *output[0]++, &out1 = *output[1]++;
        // Add processing for the combined voices here.
        out0 = in0;
        out1 = in1;
    }
}
