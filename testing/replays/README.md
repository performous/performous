# Recorded games for the replay test

`gamereplaytest.cc` replays these games through `GuitarEngine` (guitar, bass, drums) or
`DanceEngine` (dance) and checks that every frame ends with the score, streak and star meter that the
game recorded (see `GameRecorder`). Singing is replayed through `Engine` and `VocalEngine`, and the score is
checked ten times per second and at the end of every lyrics line (see `VocalRecorder`).

The first recordings were made with the gameplay code from before `GuitarEngine` and `DanceEngine`
existed (where `GuitarGraph` and `DanceGraph` did everything), and proved that moving the rules out of
them kept the rules the same. Any change of the rules fails the test: re-record the games then, and explain the score
changes in the commit (`git log testing/replays` lists them).

## What they play

### Guitar, bass and drums

Two generated songs (`generate/gen.py`): guitar, bass and drums charts in four difficulties with
chords, tappable runs, sustains, a solo, drum fills, toms and cymbals. Song B ends with a Big Rock
Ending. Scripted players, one per game:

| Game | Plays |
|------|-------|
| A-guitar-expert-good | ±25 ms timing, hammer-ons and pull-offs, whammy on sustains, GodMode (and a second press while active) |
| A-bass-medium-sloppy | joystick; misses, early/late hits, wrong and extra frets, extra picks, released sustains |
| A-drums-expert-good | pro drums: toms and cymbals, drum fills that activate GodMode |
| A-drums-hard-sloppy | pro drums: misses, wrong pads, tom instead of cymbal, double hits, slow fills |
| B-guitar-hard-sloppy | no miss penalty, sloppy, Big Rock Ending |
| B-guitar-kids-sloppy | kids difficulty with the miss penalty (half the points), Big Rock Ending |
| B-drums-expert-good-lefty | lefty mode, not pro drums, Big Rock Ending |
| B-drums-easy-sloppy | easy, sloppy, an unfinished fill |

Song A uses an input delay of 80 ms and the miss penalty, song B neither (except for the kids game).
Notes under the drum fills and the Big Rock Ending give free points; the BRE bonus needs the last
chord, after the fill. Every game starts on the default difficulty and then changes it, like a
player would in the join menu.

### Dance

Two generated StepMania songs (`generate/gen_dance.py`) with taps, jumps, holds, rolls, mines and
lifts. Song C plays at 120 BPM and uses the miss penalty and an input delay of 80 ms; song D plays at
150 BPM with two stops (one right on a note) and neither. Scripted dancers, one per game:

| Game | Plays |
|------|-------|
| C-dance-single-hard-good | ±30 ms timing, holds held to the end, no mines |
| C-dance-single-challenge-sloppy | joystick; misses, ±120 ms timing, wrong and extra steps, holds released early, steps on mines |
| C-dance-double-medium-good | 8 panels |
| D-dance-single-beginner-sloppy | joystick, sloppy, through the stops |
| D-dance-single-hard-fast | up to 80 ms off, so that presses fall in the window of a neighbouring note |
| D-dance-solo-medium-sloppy | 6 panels, sloppy |

The dance rules have no randomness and no animated values: the replay must match exactly.

### Singing

Two generated UltraStar songs (`generate/gen_vocals.py`) with normal, golden, freestyle and rap notes; song F is
a duet. The voices are synthesized (a tone with harmonics and vibrato) and sent into the microphones' analyzers,
so the tones in the recordings are what the game's pitch detection found. Scripted singers:

| Game | Sings |
|------|-------|
| E-vocals-normal-good | normal difficulty, at most 20 cents off, vibrato |
| E-vocals-perfect-good | the same with the strict thresholds of the perfect difficulty |
| E-vocals-hard-sloppy | hard difficulty; misses, late and short notes, up to 2 semitones off, other octaves, singing between the lines |
| F-vocals-duet-sloppy | two singers on two tracks, the first one good and the second one sloppy |

The replay starts from the recorded tones, so a change of the pitch detection does not affect it. The replay must
match exactly.

## Recording them again

The games are played by the real game, without anyone at the controls:

1. Apply `generate/autoplay.patch` to the code to record with. It plays the scripted inputs as
   if they came from a keyboard, joystick or microphone, saves the report at the end and quits. It also slows the
   null sound device down to real time. This patch is for test runs only, never commit it.
2. Build Performous.
3. Run `generate/record.sh <performous binary>`, or `generate/record.sh <performous binary> .. 'C-dance-*'`
   for some of the games. It needs python3, ffmpeg and Xvfb, and uses its
   own home, config and data folders (your own config is not touched) with no sound. It takes about
   1.5 minutes per game.

Rendering is software only (Xvfb), about 12 frames per second. The game judges hits at frame time,
so the timing is coarser than a real game's, which does not matter for the comparison.

The score of sustains follows an animated value (correctness) that moves with the wall-clock time
between reads. The recording has the wall-clock time of every frame and draw, but the engine reads it
a little later, so the replayed score may differ by about a millionth; streaks and star meter must
match exactly.
