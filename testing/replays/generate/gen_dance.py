#!/usr/bin/env python3
"""Generate dance test songs (StepMania .sm charts) and scripted dancers for the Performous autoplay harness.

Usage: gen_dance.py <outdir>
Creates <outdir>/songs/<song>/song.sm and <outdir>/<run>.json for each run (same format as gen.py).
"""
import json
import os
import random
import sys

ROWS = 16  # Rows per measure (16th notes)
PANELS = {'dance-single': 4, 'dance-double': 8, 'dance-solo': 6}
LEVELS = ['Beginner', 'Easy', 'Medium', 'Hard', 'Challenge']
FIRST, LAST = 2, 34  # Measures with notes


class Chart:
    """Notes on a 16th grid: rows[measure * ROWS + row] = {panel: char}"""
    def __init__(self, panels):
        self.panels = panels
        self.rows = {}
        self.busy = {}  # panel -> last row of a hold on it

    def free(self, row, panel):
        return panel not in self.rows.get(row, {}) and self.busy.get(panel, -1) < row

    def put(self, row, panel, char):
        self.rows.setdefault(row, {})[panel] = char

    def text(self):
        out = []
        for m in range(LAST + 2):
            for r in range(ROWS):
                cols = self.rows.get(m * ROWS + r, {})
                out.append(''.join(cols.get(p, '0') for p in range(self.panels)))
            out.append(',')
        out[-1] = ';'
        return '\n'.join(out)


def make_chart(panels, level, seed):
    """Taps, jumps, holds, rolls, mines and lifts; denser for higher levels"""
    rng = random.Random(seed)
    c = Chart(panels)
    step = [4, 4, 2, 2, 1][level]  # Grid of the taps, in rows (4 = quarter notes)
    density = [0.6, 0.8, 0.6, 0.75, 0.6][level]
    for row in range(FIRST * ROWS, LAST * ROWS, step):
        beat = row % 4 == 0
        if rng.random() > (density if beat else density * 0.6):
            continue
        free = [p for p in range(panels) if c.free(row, p)]
        if not free:
            continue
        r = rng.random()
        if r < 0.08 and level >= 1 and row % ROWS == 0:  # Hold (or roll) for 1 or 2 beats
            p = rng.choice(free)
            length = rng.choice([4, 8])
            c.put(row, p, '4' if rng.random() < 0.3 else '2')
            c.put(row + length, p, '3')
            c.busy[p] = row + length
        elif r < 0.16 and level >= 2 and len(free) >= 2:  # Jump
            for p in rng.sample(free, 2):
                c.put(row, p, '1')
        elif r < 0.22 and level >= 1:  # Mine, with no note on its panel nearby
            p = rng.choice(free)
            if all(c.free(row + d, p) for d in range(-4, 5)):
                c.put(row, p, 'M')
        elif r < 0.24:
            c.put(row, rng.choice(free), 'L')  # Lift (played as a tap)
        else:
            c.put(row, rng.choice(free), '1')
    return c


class Timing:
    """Beats to seconds as the game plays them: constant BPM, stops in chart time"""
    def __init__(self, bpm, stops):
        self.spb = 60.0 / bpm
        self.stops = stops  # [(beat, seconds)]

    def chart(self, row):
        return row / 4 * self.spb

    def audio(self, t):
        """Audio time of chart time t (a note at a stop is played before it)"""
        return t + sum(d for b, d in self.stops if b * self.spb < t)


def notes_of(chart, timing):
    """[(begin, end, panel, type)] in chart time"""
    out, holds = [], {}
    for row in sorted(chart.rows):
        for p, ch in sorted(chart.rows[row].items()):
            t = timing.chart(row)
            if ch in '24':
                holds[p] = (t, ch)
            elif ch == '3':
                b, kind = holds.pop(p)
                out.append((b, t, p, kind))
            else:
                out.append((t, t, p, ch))
    return sorted(out)


def write_song(outdir, name, bpm, stops, charts):
    folder = os.path.join(outdir, 'songs', name)
    os.makedirs(folder, exist_ok=True)
    head = [f'#TITLE:{name};', '#ARTIST:Autoplay;', '#MUSIC:song.ogg;', '#OFFSET:0.000;',
            f'#BPMS:0.000={bpm:.3f};', '#STOPS:' + ','.join(f'{b:.3f}={s:.3f}' for b, s in stops) + ';']
    body = []
    for (mode, level), chart in charts.items():
        body += ['#NOTES:', f'     {mode}:', '     Autoplay:', f'     {LEVELS[level]}:', f'     {level + 1}:',
                 '     0,0,0,0,0:', chart.text()]
    with open(os.path.join(folder, 'song.sm'), 'w') as f:
        f.write('\n'.join(head + body) + '\n')


# ---------------------------------------------------------------------------------------------
# Dancers. Each returns a list of [time, button, value] events (button = panel).

def dancer(notes, timing, seed, sloppy=False, fast=False):
    """Steps on the notes (the autoplay harness feeds events in song time, after the controller delay).
    sloppy: misses, wrong panels, timing errors, early hold releases, steps on mines, extra steps.
    fast: presses up to 80 ms off, so that a press may fall in the window of a neighbouring note."""
    rng = random.Random(seed)
    ev = []

    def add(t, panel, value):
        if t > 0.5:
            ev.append([round(t, 4), panel, value])

    panels = max(n[2] for n in notes) + 1
    for b, e, p, kind in notes:
        at = timing.audio(b)
        if kind == 'M':
            if sloppy and rng.random() < 0.5:  # Stand on it
                add(at - 0.05, p, 1.0)
                add(at + 0.05, p, 0.0)
            continue
        if sloppy and rng.random() < 0.15:  # Miss
            continue
        err = rng.uniform(-0.08, 0.08) if fast else rng.uniform(-0.12, 0.12) if sloppy else rng.uniform(-0.03, 0.03)
        panel = p
        if sloppy and rng.random() < 0.08:  # Wrong panel
            panel = (p + 1) % panels
        if e > b:  # Hold
            end = timing.audio(e)
            if sloppy and rng.random() < 0.3:
                end = at + (end - at) * rng.uniform(0.2, 0.8)  # Let go too early
            else:
                end += rng.uniform(0.0, 0.1)
            add(at + err, panel, 1.0)
            add(end, panel, 0.0)
        else:
            add(at + err, panel, 1.0)
            add(at + err + 0.06, panel, 0.0)
        if sloppy and rng.random() < 0.05:  # Extra step
            q = rng.randrange(panels)
            add(at + 0.2, q, 1.0)
            add(at + 0.26, q, 0.0)
    ev.sort(key=lambda x: (x[0], x[2]))  # Releases first at equal times
    return ev


def main():
    out = sys.argv[1]
    # Song C: 120 BPM, no stops. Song D: 150 BPM, two stops (one right on a note).
    songs = {
        'Autoplay C': dict(bpm=120.0, stops=[], end=72.0, charts=[('dance-single', 3), ('dance-single', 4), ('dance-double', 2)],
                           config={'game/instrument_miss_penalty': True, 'audio/controller_delay': 0.08}),
        'Autoplay D': dict(bpm=150.0, stops=[(40.0, 1.5), (90.0, 0.75)], end=60.0,
                           charts=[('dance-single', 0), ('dance-single', 3), ('dance-solo', 2)],
                           config={'game/instrument_miss_penalty': False, 'audio/controller_delay': 0.0}),
    }
    players = {
        'Autoplay C': [
            dict(name='single-hard-good', track='dance-single', level=3, keyboard=True, sloppy=False, fast=False),
            dict(name='single-challenge-sloppy', track='dance-single', level=4, keyboard=False, sloppy=True, fast=False),
            dict(name='double-medium-good', track='dance-double', level=2, keyboard=True, sloppy=False, fast=False),
        ],
        'Autoplay D': [
            dict(name='single-beginner-sloppy', track='dance-single', level=0, keyboard=False, sloppy=True, fast=False),
            dict(name='single-hard-fast', track='dance-single', level=3, keyboard=True, sloppy=False, fast=True),
            dict(name='solo-medium-sloppy', track='dance-solo', level=2, keyboard=False, sloppy=True, fast=False),
        ],
    }
    for seed, (song, s) in enumerate(songs.items()):
        timing = Timing(s['bpm'], s['stops'])
        charts = {(m, lv): make_chart(PANELS[m], lv, 100 * seed + 10 * lv + PANELS[m]) for m, lv in s['charts']}
        if s['stops']:  # A note right on the first stop
            b, _ = s['stops'][0]
            for c in charts.values():
                row = int(b * 4)
                if c.free(row, 0):
                    c.put(row, 0, '1')
        write_song(out, song, s['bpm'], s['stops'], charts)
        ps = []
        for n, p in enumerate(players[song]):
            notes = notes_of(charts[(p['track'], p['level'])], timing)
            events = dancer(notes, timing, 1000 * seed + n, p['sloppy'], p['fast'])
            ps.append(dict(name='dance-' + p['name'], dance=True, drums=False, keyboard=p['keyboard'], track=p['track'],
                           level=p['level'], events=events))
        spec = dict(song=song, end=s['end'], players=ps, config=s['config'])
        with open(os.path.join(out, song.replace(' ', '_') + '.json'), 'w') as f:
            json.dump(spec, f)
        print(song, [(p['name'], len(p['events'])) for p in ps])


if __name__ == '__main__':
    main()
