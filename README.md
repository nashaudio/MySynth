# MySynth

MySynth is a C++ synthesis teaching template for standalone applications, VST3
instruments and, on macOS, Audio Units. It combines the original MySynth student
API with MyEffect's modern JUCE framework and Klang control definitions.

## Student code

Start with the files in `Source`:

- `SynthPlugin.h/.cpp`: the whole instrument, its parameters and presets, event
  handlers, and `postProcess` for effects applied to the combined voices.
- `SynthNote.h/.cpp`: one note's oscillators and state, note-on/off, pitch wheel,
  MIDI controller handling and audio generation.
- `SynthExtra.h/.cpp`: your additional DSP objects and functions.

The initial instrument plays a velocity-sensitive sine wave with 32 voices.
JUCE allocates, mixes and steals voices. Each `MyNote::process` writes its own
stereo output, just as in the original template. Return `false` when the note
has finished. `onStopNote` returns `true` to terminate immediately, or `false`
to keep rendering a release envelope. A forced stop, Panic or voice steal can
terminate a voice even when its release has not finished.

The original `getSynthesiser()`, `parameters[index]`, `getSampleRate()`, note
callbacks and synth `postProcess` hook are retained. DSP helpers and the sixteen
original sample wavetables are included; use `getSynthesiser()->getWavetable(i)`
to obtain a sample. `DSP` replaces the old `APDI` namespace and helper includes.

Define controls in the synth constructor using Klang's `Dial`, `Slider`,
`Button`, `Toggle`, `Menu`, `Meter`, `PitchBend`, `ModWheel` and `Group` names,
as in MyEffect. For example, `Dial("Gain", 0.f, 1.f, 0.5f)` defines a gain dial.
Each control is also a host parameter, with a stable ID based on its index.
Presets are available in the editor and through the host's program interface;
plugin state restores parameter values. Parameter callbacks run during audio
processing. The framework is fully included for projects needing more control.

## Open and build

- Visual Studio: `Projects/MySynth.sln`
- Xcode: `Projects/MySynth.xcodeproj`
- VS Code: `Projects/MySynth.code-workspace`

VS Code and command-line builds require CMake 3.25 or later and Ninja. On Windows,
run the commands from a Visual Studio developer terminal; on macOS, install and
select Xcode. macOS defaults to Apple Silicon; the native Xcode project targets
macOS 15 or later.

```text
cmake --preset development
cmake --build --preset development-debug
cmake --build --preset development-release
```

All generated files belong under `Build`. CMake standalone products are in
`Build/Products/Debug` or `Build/Products/Release`, with VST3 bundles in the `VST3`
subdirectory. Native Visual Studio products are in `Build/VisualStudio/Products`.
Close the app and IDE before deleting `Build` for a clean rebuild.

## Play and analyse

The standalone host's onscreen piano accepts mouse clicks and the usual
computer-keyboard note mapping. Use Options > Audio/MIDI Settings in the standalone app;
enable your physical MIDI input there. In a plugin host, route a MIDI track to
MySynth. The instrument has stereo outputs and no audio input bus.

The standalone lower toolbar selects MIDI examples from `Tests`, with Play,
Stop/rewind and Bypass. Drag the timeline to seek. Enable Loop to expose two
outer timeline handles for selecting a section to repeat. Tools opens the
oscilloscope, spectrum and sonogram, which can also be
detached. The Tools toggle stays in place when the panel expands; the expanded
toolbar adds presets, Copy Settings and Panic. Panic clears sounding notes.
Copy Settings copies a C++ preset entry
for the synth constructor, with meters and momentary buttons reset to zero.
The standalone host owns the piano, playback progress bar and loop controls.
The lighter transport strip sits below the plugin UI, and the keyboard spans
the bottom edge of the standalone window. Plugin editors contain only the
instrument controls and use the same 400 by 300 dimensions as MyEffect; use
the plugin host's MIDI routing and program controls to play notes and select presets.

Assign new values to `Meter` controls through `parameters[index]` in the synth or
note code. Meters refresh automatically at 30 Hz, including while audio is stopped,
and host parameter synchronisation preserves their DSP values.

The included examples are Bach, Saint-Saens, Popcorn and two arpeggio sequences.
Additional `.mid` or `.midi` files placed in `Tests` appear on the next launch.
MIDI tempo maps are respected. Playback does not follow the DAW transport.

### Assignment and lesson behaviour

`Bach.mid` retains the assignment automation from Klang Studio's shared MySynth
lineage. Its full automation table is in `Framework/source/BachAutomation.h`.
It addresses zero-based parameters **5, 6, 7 and 8**, so retain their order for
the assignment. Parameters 5, 6 and 8 use MIDI value / 127; parameter 7 uses
min(value / 100, 1). These normalised values map onto each control's range.
Automation is scheduled on the exact event sample and restored when seeking or
looping. The original timing is 9/8 at 117 BPM.

`SaintSaens.mid` plays only track 1, the lesson solo; track 0's accompaniment is
provided by `SaintSaens.wav`. Controller 7 supplies the solo note velocities.
The included backing is 44.1 kHz and is resampled on the MIDI playback clock,
so playback speed, pitch, seeking and loops remain aligned at other device
sample rates. The lesson MIDI examples ignore sustain controller 64, matching
Studio; live and host MIDI retain JUCE sustain-pedal handling.

`Tests` and `Resources/Sounds` are found by searching above the executable and
from the working directory. Keep them with the project when running the supplied
builds. The original reference package under `Legacy` is excluded from Git.

## Regression checks

Optional checks exercise MIDI timing, polyphony, release tails, stealing,
keyboard routing, parameters/state, all five sequences, Bach automation and
Saint-Saens track/velocity/backing behaviour at 44.1, 48 and 96 kHz. They also
render editor and analysis-panel snapshots under `Build/Validation`.

```text
cmake --preset development -DMYSYNTH_BUILD_TESTS=ON
cmake --build --preset development-debug
ctest --test-dir Build/CMake -C Debug --output-on-failure
```
