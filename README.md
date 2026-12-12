# CalmMaster v0.2 + CalmTrack v0.1

Two plugins from one project:
- **CalmTrack** - put one on EACH instrument track. Pick the instrument (Piano / Melody, Arp, Pad, Bass, Strings, Drums), and it sets level, pan, low cut, mud cut, soft top, warmth and a built-in reverb for you. A peak meter tells you how much to raise or lower Level.
- **CalmMaster** - put one on the MASTER track (details below).

## CalmTrack quick use
1. Add CalmTrack as the LAST plugin on an instrument track (after Pianoteq or your instrument).
2. Choose the Instrument. Everything is set; change any slider by hand if you like.
3. Play the loudest part of the song and read "Loudest peak". Follow the hint (for example "Raise Level by about 3 dB").
4. Do the same on every track, then use CalmMaster on the Master.
5. The built-in reverb replaces the reverb send. If you also send the track to an Ableton reverb, use less Space.

---

# CalmMaster

## New in v0.2: Reference check (right side of the CalmMaster window)
1. Press **Load reference...** and pick a professional relaxing track you like (WAV, MP3, FLAC). It is only measured; nothing is copied or saved from it except a few numbers.
2. Play your whole song once. The plugin measures what leaves it: loudness, peak, how much the loudness moves, stereo width and the tone balance in 8 bands.
3. The chart shows your song (blue) against the reference (orange). Bars above the line mean more energy than the song's own average, below the line less.
4. The advice box says in plain words what differs (bass, boxy low-mids, harsh highs, width, dynamics, loudness) and which slider it would change.
5. **Apply suggestions** moves Low cut, Mud cut, Soft top, Width and Glue for you. Loudness only moves if you tick **Also match loudness** (leave it off if you want soft music at a lower level).
6. **Reset meter** clears the song measurement, so you can play it again after changing things.
The reference is remembered inside your Ableton project.
Limits: the tone comparison depends on the instrument and mix style, so use the advice as a hint and trust your ears.

One plugin for mixing and mastering **relaxing music** (calm piano, piano + nature, lofi, sleep/study).
Put it on the **Master** track (or on a single track). Windows VST3, built by GitHub Actions.

## What it does (signal order)
1. **Low cut** - removes rumble (20 Hz = off).
2. **Mud cut** + **Mud freq** - takes a little out of the boxy low-mids.
3. **Soft top** - tames harsh highs (shelf at 8 kHz).
4. **Glue** - very gentle compression (0 = off).
5. **Warmth** - soft saturation.
6. **Width** - 100 % = unchanged.
7. **Loudness** - how hard the signal is pushed into the limiter.
8. **Ceiling** - the limiter's top level (-1 dB is safe for Spotify / YouTube).
9. **Loudness meter** (ITU BS.1770 / EBU R128 LUFS) measured after the limiter, with a **Target** (-14 / -16 / -18) and a hint such as "Raise Loudness by 1.2 dB".

Presets: Init (flat), Calm Piano, Piano + Nature, Lofi, Sleep / Study. They are starting points - tune by ear.

## How to use it for a song
1. Mix your tracks as normal (faders, balance, reverb).
2. Put CalmMaster on the Master track, pick a preset, pick a **Target** (-16 LUFS is a good start for relaxing music).
3. Play the **whole song once**. Look at "Integrated". Follow the hint and change **Loudness**, play again.
4. If "Gain reduction" is often above 3 dB, the limiter is working too hard: lower your loudest notes in the mix instead.
5. Export a WAV (44.1 kHz, 16 or 24 bit). For an exact LUFS check use the free Youlean Loudness Meter.

The plugin reports a small delay (about 3 ms) to the DAW, so Ableton compensates automatically.

## Build it on GitHub (same as CalmComposer)
1. Make a new repository, e.g. `calmmaster`.
2. Upload ALL of these (keep the folders): `CMakeLists.txt`, `README.md`, `.gitignore`, folder `Source/`, folder `tests/`, folder `.github/workflows/` with `build.yml`.
3. Open the **Actions** tab. Wait for the green check (first build takes about 10 minutes because JUCE is downloaded and compiled).
4. Open the finished run, scroll to **Artifacts**, download `CalmMaster-and-CalmTrack-VST3`, unzip it.
5. Copy BOTH folders, `CalmMaster.vst3` and `CalmTrack.vst3`, into `C:\Program Files\Common Files\VST3\`.
6. Ableton: Preferences > Plug-ins > turn on **Use VST3 Plug-in System Folders**, press **Rescan**. CalmMaster appears under Plug-ins > VST3.

## Tests (already passing before you got this)
- `tests/dsp_test.cpp` - (v0.2) band analysis, width, dynamics and the advice rules; also: filters, LUFS meter (reads -20 LUFS for a -20 dBFS stereo 1 kHz sine, as the standard says), limiter never above the ceiling, compressor, warmth, whole chain, bypass.
- `tests/wrapper_test.cpp` - parameters, all presets, state save/load (Linux only, needs JUCE; GitHub runs just dsp_test). The tests also cover CalmTrack: reverb level and tail time, level, pan, bypass, all instrument presets..

## Known limits of v0.1
- Warmth has no oversampling (keep it moderate, under about 60 %).
- Plain sliders, no graphs yet.
- The loudness meter is software-checked against the standard, but still do one check with Youlean before releasing.
- No reverb in CalmMaster (CalmTrack has one).
