# corpse/KRAKEN

Eldritch decay and distortion. A fuzz and a nest of writhing feedback delays for Akai MPC
standalone, in either order. By Corpsesoniq.

The plugin and its folder are called **Corpsekraken**; the panel says corpse/KRAKEN. A slash
cannot go in a folder name, and the MPC finds a plugin's skin by its folder name.

## The two halves

**The corpse (left)** is a fuzz, run at four times the sample rate so the top end is fizz and
not aliasing.

| Control | What it does |
|---|---|
| GAIN | Drive, from none to +48 dB |
| CORROSION | A dying battery. As a note fades, the bias slides off centre so the tail clips on one side and splutters, and a gate closes under it. Up past halfway the tails break into pieces |
| DECAY | How long each note lives before it rots: 60 ms (a choked palm mute) to 4 s. At the top it never does. Every pick starts the clock again |
| LOW / MID / HIGH | +/-15 dB at 110 Hz, 750 Hz and 3.2 kHz, after the fuzz |
| VOICING | CORPSE: tight, one clipping stage, the low end cut before the diodes. KRAKEN: full range, two stages stacked |
| CLIP | SILICON: hard. GERMANIUM: softer and lopsided, so warmer |

**The kraken (right)** is up to eight arms reaching out of the signal. Each arm is a delay with
its own feedback, swaying on its own slow rate, so the pitch of each repeat writhes and no two
arms line up. They sit 6 to 55 ms out, alternating sides and spreading wider as they go.

| Control | What it does |
|---|---|
| TENTACLES | How many arms, one to eight. In between, the next arm fades in |
| DEPTH | How far and how fast they sway. At zero they are still: plain multi-tap echoes |
| RESONANCE | How much each arm feeds itself. High, they sing at their own pitches |
| BRINE | Salt. Every pass round an arm gets darker and grittier, and the arms' output is sample-and-held and bit-reduced, down to about 2.9 kHz and 5 bits |
| SUBMERGE | Puts the arms under water: a resonant low-pass slowly swaying between 300 Hz and 1 kHz |
| MODE | DIRT: fuzz first, the arms grow out of it. DRIP: the arms first, then everything into the fuzz together, which is much nastier |
| MIX | How much of the arms you hear |
| VOLUME | Output level. Unity at 70 |

**The footswitches.** BYPASS, with the amber lamp. DECAY / CRUSH wakes the kraken, with the
green lamp; with it off this is a fuzz pedal.

**The porthole meter** is a VU meter on the output: about 300 ms to swing, 0 VU at -18 dBFS
(the usual digital alignment), the red from 0 to +3. Its needle points at the printed mark for
the level it shows; the angles were read off the painted scale.

## Programs

Eldritch Decay, Shipwreck, Dying Battery, Into The Trench, Ink Cloud, Barnacle Choke, Sunken
Choir, Tentacle Grip, Salt Rot, Clean Corpse, Abyssal Drip, Kraken Wakes. They are level-matched
to within a few dB of each other on a plucked low-E part.

## What was measured

All offline, from `test/kraken_test.cpp`, which drives the plugin class itself, and
`test/hb_test.cpp` for the oversampler.

- **Oversampling.** The halfband used twice for 4x passes a sine through up and down with a
  whole 19-sample delay and the error 60 dB or more below the signal; a tone in the band it
  removes comes out 71 dB down.
- **Aliasing at full gain.** A top-E sine (659 Hz): 44 dB below the harmonics with silicon,
  45 with germanium. A 3.1 kHz sine, the hardest case: 23 and 25 dB. Fizz on high notes at full
  gain is partly aliasing; 8x would buy more at twice the cost.
- **DECAY** lands where its dial says: 62 ms for 60, 183 for 173, 511 for 501, 2161 for 2220.
- **The arms** land where they should: impulse repeats at 6.8, 10.4, 15.0, 20.6, 27.3, 35.4,
  44.8 and 56.0 ms, which is each arm plus the fuzz's 0.66 ms of oversampling latency.
- **Worst case** (everything up, RESONANCE full, 20 s of noise bursts): bounded by the output
  clamp, and no denormals in the silence afterwards.
- **MODE** switches with a 6 ms dip; the jump across it is no bigger than the music's own.
- **CPU**, worst-case settings: 1.9% of one x86 core. A mono source (the usual guitar on an MPC
  track) in DIRT runs one fuzz instead of two.
- Host simulator: no failures or warnings at 32, 128 and 512-frame blocks, five seeds each.

## Limits

- Tested on an MPC One Gen 2 (MPC OS 3.10.1) only. Gen1 devices get the armv7 build, which has
  not been run on hardware.
- The needle is a plain tapered line in the colour of the one that was painted on the plate,
  standing in until there is a needle in Eric's own art.

## Building it yourself

Needs Akai's MPC Plugin Builder SDK. Put this folder in the SDK's `plugins/`, then:

```
python3 tools/build.py plugins/Corpsekraken
python3 skin-src/make_skin.py      # from inside the plugin folder, after one build
python3 tools/package.py plugins/Corpsekraken
```

`skin-src/make_skin.py` reads `build/params.json`, so build once before regenerating the skin.

## Licence

MIT. All panel art is Eric's own.
