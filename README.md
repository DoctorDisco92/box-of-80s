# Box of 80s

An effect plugin for Akai MPC standalone hardware (built with the official
[MPC Plugin Builder SDK](https://github.com/inmusic-software/mpc-plugin-builder-sdk), MPC OS 3.10.1+),
made with the MPC Key 37 (gen 1) in mind. Manufacturer: DoctorDisco92.

## What is in the box

- **PREAMP page** – an 80s rack-style preamp with four modes (CLN1, CLN2, EDGE, DIST), Input Gain, Volume,
  a stereo chorus (mono/stereo output), and a **Hi-Z** switch. The pedal graphic is touchable: two sliders
  (Volume, Input Gain), the chorus button under the chorus LED, and four footswitches that select a mode directly.
  The LEDs follow the active mode.
- **REVERB page** – a stereo reverb with three modes (**Nocturne**, **Spring**, **Plate**) and Level, Decay, Tone,
  Modulation, HPF and Pre-Delay.
- **DELAY page** – a dual-echo delay with rhythms **Halo, Analog, Tape, Quarter, Dotted 8th**, Time, Feedback, Level,
  Rate, Depth, HPF, Tone, Saturate, Hold and Tempo.
- **TUNER page** – a strobe-style tuner (YIN pitch detection, adjustable reference pitch, optional output mute).

Signal chain: input select → Hi-Z → preamp mode → chorus → delay → reverb.

## Honest caveats

- This is an **inspired-by recreation, not a circuit-level copy** of any product, and it uses no manufacturer logos
  or names in the UI. The voicings, the delay rhythms and the reverb modes are approximations by ear and by
  published descriptions.
- **Hi-Z** is an EQ compensation (it restores the top end a passive pickup loses into a low input impedance). Real input
  impedance is analog hardware and cannot be changed in software.
- The strobe animates through a parameter written from the audio thread; whether the MPC redraws it live has not been
  tested on hardware. The note and cents readouts are the fallback.
- The mode button drawn on the pedal is decorative; use the four footswitches (or the Mode switch on the right).
- The ARM binaries are built by CI and have **not been tested on a real MPC yet**. The DSP passes the SDK's host
  simulator (load sequence, block sizes, parameter sweeps, state round-trip, NaN/denormal checks).
- The sky-blue accent (`#55C3EC`) was estimated from a photo.

## Build

GitHub Actions builds it on every push (Actions tab → latest run → artifact `box-of-80s`). Locally:

```sh
git clone https://github.com/inmusic-software/mpc-plugin-builder-sdk sdk
cp -r plugins/BoxOf80s sdk/plugins/
python sdk/tools/build.py sdk/plugins/BoxOf80s          # needs zig (installed automatically with pip) 
```

## Install

Follow the SDK's `docs/install-and-test.md`: enable **Custom Plug-In Support** on the MPC, then copy the
`DoctorDisco92 - VST - Box of 80s` folder into the `VST2 Plugins` folder of your drive (or use `tools/mpc_remote.py`
over the network). The effect shows up in the insert-effect list.

## Regenerating the artwork and skin

```sh
python plugins/BoxOf80s/art/make_art.py                     # Pillow; writes assets/
python plugins/BoxOf80s/art/make_skin.py --sdk sdk --params <params.json from host_sim dump>
```

## Layout

- `plugins/BoxOf80s/src/BoxOf80s.cpp` – all DSP and parameters
- `plugins/BoxOf80s/skins/` – the MPC touch skin (committed, copied verbatim by the build)
- `plugins/BoxOf80s/ui.json`, `art/` – sources for the skin and artwork

MIT licensed.

## Releases and the Open MPC catalogue

Pushing a tag like `v1.0.0` runs `.github/workflows/release.yml`, which builds the plugin and publishes
`Box-of-80s-1.0.0-mpc-sdk.zip` as a GitHub release. `catalog-entry/box-of-80s.json` is the entry for the
[Open MPC catalogue](https://github.com/open-mpc/mpc-vst-plugins) (copy it to `catalog/plugins/box-of-80s.json` in a PR there).
