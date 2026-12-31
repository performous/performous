#!/usr/bin/env python3
"""Generate singing test songs (UltraStar .txt) and scripted singers for the Performous autoplay harness.

Usage: gen_vocals.py <outdir>
Creates <outdir>/songs/<song>/song.txt and <outdir>/<run>.json for each run (same format as gen.py).
"""
import json
import os
import random
import sys

BEAT = 0.05  # Seconds per beat of the .txt file: #BPM:300 counts quarters of four beats
BPM = 300
SCALE = [0, 2, 4, 5, 7, 9, 11]


def make_track(seed, lines, low):
    """[(begin beat, end beat, MIDI note, type)], '-' for the end of a line. Mostly normal notes, some golden, freestyle and rap"""
    rng = random.Random(seed)
    out, beat, degree = [], 40, 4
    for line in range(lines):
        for _ in range(rng.randint(4, 7)):
            length = rng.choice([3, 4, 6, 8, 12])
            degree = max(0, min(11, degree + rng.choice([-2, -1, -1, 0, 1, 1, 2])))
            kind = rng.choices(':*FRG', [80, 10, 4, 3, 3])[0]
            out.append((beat, beat + length, low + 12 * (degree // 7) + SCALE[degree % 7], kind))
            beat += length + rng.choice([0, 0, 1, 2])
        out.append((beat, beat, 0, '-'))
        beat += rng.choice([4, 8, 16])
    return out[:-1]


def write_song(outdir, name, tracks):
    folder = os.path.join(outdir, 'songs', name)
    os.makedirs(folder, exist_ok=True)
    text = [f'#TITLE:{name}', '#ARTIST:Autoplay', '#MP3:song.ogg', f'#BPM:{BPM}', '#GAP:0']
    for n, track in enumerate(tracks):
        if len(tracks) > 1:
            text.append(f'P{n + 1}')
        for begin, end, midi, kind in track:
            text.append(f'- {begin}' if kind == '-' else f'{kind} {begin} {end - begin} {midi - 60} la')
    with open(os.path.join(folder, 'song.txt'), 'w') as f:
        f.write('\n'.join(text + ['E']) + '\n')


# ---------------------------------------------------------------------------------------------
# Singers. Each returns a list of [begin, end, MIDI note, vibrato (semitones)]: what the microphone hears.

def singer(track, seed, sloppy=False):
    """sloppy: misses, late and short notes, up to 2 semitones off, other octaves, singing between the lines"""
    rng = random.Random(seed)
    voice = []
    for begin, end, midi, kind in track:
        b, e = begin * BEAT, end * BEAT
        if kind == '-':
            if sloppy and rng.random() < 0.4:
                voice.append([b, b + 0.2, 62.0, 0.0])
            continue
        if not sloppy:
            voice.append([b, e, midi + rng.uniform(-0.2, 0.2), rng.choice([0.0, 0.1, 0.3])])
            continue
        if rng.random() < 0.12:  # Miss
            continue
        if rng.random() < 0.3:  # Late, or stops early
            b += rng.uniform(0.0, 0.5) * (e - b)
        elif rng.random() < 0.3:
            e -= rng.uniform(0.0, 0.5) * (e - b)
        off = rng.choice([0.0, 0.0, rng.uniform(-0.6, 0.6), rng.uniform(-1.4, 1.4), rng.uniform(-2.0, 2.0)])
        if rng.random() < 0.1:
            off += rng.choice([-12, 12])
        voice.append([b, e, midi + off, rng.choice([0.0, 0.3, 0.6])])
    return [[round(x, 4) for x in note] for note in voice]


def main():
    out = sys.argv[1]
    solo = make_track(1, 11, 57)
    duet = [make_track(2, 10, 60), make_track(3, 10, 50)]
    normal, hard, perfect = 0, 1, 2
    songs = {
        'Autoplay E': ([solo], [
            dict(name='vocals-normal-good', voices=[singer(solo, 10)], difficulty=normal),
            dict(name='vocals-hard-sloppy', voices=[singer(solo, 11, sloppy=True)], difficulty=hard),
            dict(name='vocals-perfect-good', voices=[singer(solo, 12)], difficulty=perfect),
        ]),
        'Autoplay F': (duet, [
            dict(name='vocals-duet-sloppy', voices=[singer(duet[0], 20), singer(duet[1], 21, sloppy=True)], difficulty=normal),
        ]),
    }
    for song, (tracks, players) in songs.items():
        write_song(out, song, tracks)
        ps = [dict(name=p['name'], vocals=True, voices=p['voices'], config={
            'game/difficulty': p['difficulty'],
            'audio/devices': ['out=2 mics=' + ','.join(['blue', 'red'][:len(p['voices'])])],
        }) for p in players]
        end = max(t[-1][1] for t in tracks) * BEAT + 1.0
        spec = dict(song=song, end=end, players=ps, config={'audio/round-trip': 0.05})
        with open(os.path.join(out, song.replace(' ', '_') + '.json'), 'w') as f:
            json.dump(spec, f)
        print(song, round(end, 1), 's', [(p['name'], [len(v) for v in p['voices']]) for p in ps])


if __name__ == '__main__':
    main()
