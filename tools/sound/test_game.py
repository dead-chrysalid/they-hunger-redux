"""The sound in the real game, out of sight and silent: what the mixer makes is written to a file and measured.

    python tools/sound/test_game.py [door] [gate] [lips] [old] [files] [map] [ride]      (without arguments: all, two at a time; one part takes about a minute)

door: past the corner of a wall next to a steady tone
gate: a door that opens
lips: somebody who speaks
old: the new mixer against the old one, sentences, saved games
files: sound.json, .ogg, files that change while the game runs
map: walls, a walk past a corner, sixty sounds at once, under water
ride: the opening ride, for everything at once
"""
import json
import re
import subprocess
import sys
import threading
import time
import wave
from concurrent.futures import ThreadPoolExecutor

import numpy as np

import game as G
from test import FAILED, band, check, clicks, db

RATE = 44100


def tone(file, hz, seconds, level=0.4):
    x = (level * 32767 * np.sin(2 * np.pi * hz * np.arange(int(seconds * RATE)) / RATE)).astype(np.int16)
    with wave.open(str(file), 'wb') as w:
        w.setparams((1, 2, RATE, 0, 'NONE', ''))
        w.writeframes(x.tobytes())


def pitch(x):
    x = np.asarray(x)
    f = np.abs(np.fft.rfft(x * np.hanning(len(x)), 1 << 18))
    return np.argmax(f) * RATE / (1 << 18)


def old():
    files = ['weapons/357_shot1.wav', 'ambience/alien_powernode.wav', 'barney/ba_pain1.wav', 'doors/doormove2.wav']
    lines = ['s_room 0', 'echo BEFORE', 's_channels']
    for mixer in (1, 0):
        lines += [f's_mixer {mixer}', 'stopsound', '@seconds 0.3']
        for i, f in enumerate(files):
            lines += [f's_record {mixer}_{i}', f's_play_near {f} 200 0 0 0.8', '@seconds 1.2', 's_record', 'stopsound']
        lines += [f's_record {mixer}_word', 'spk !SC_SCREAM1', '@seconds 1.5', 's_record', 'stopsound']
    lines += ['s_mixer 1', 'spk !0', '@seconds 0.3', 'echo FIRST', 's_channels', 'stopsound', 'save sndtest', '@seconds 0.5', 'load sndtest', '@waitmap they22', '@seconds 1', 'echo AFTER', 's_channels']
    text, s = G.play('they22', lines, 'old')
    for i, f in enumerate(files):
        new, was = s[f'1_{i}'], s[f'0_{i}']
        n = min(new.shape[1], was.shape[1])
        off = [band(new[0, :n], lo, hi) - band(was[0, :n], lo, hi) for lo, hi in ((50, 300), (300, 1000), (1000, 3000), (3000, 6000))]
        check(f'new against old, {f}', max(map(abs, off)) < 3 and abs(db(new[:, :n]) - db(was[:, :n])) < 2, 'dB ' + ' '.join(f'{x:+.1f}' for x in off))
    a, b = s['1_word'], s['0_word']
    check('a sentence is as before', abs(db(a) - db(b)) < 0.3 and db(a) > -40, f'{db(a):.1f} and {db(b):.1f} dB')
    part = text.split('FIRST')[-1][:600]
    check('the first sentence plays', 'CHANNEL 64 !0' in part and 'sample 0 ' not in part.split('CHANNELS')[0], '')
    loops = [sorted(set(l.split('CHANNEL ')[1].split()[1] for l in text.split(w)[-1].split('CHANNELS')[0].splitlines() if 'CHANNEL ' in l)) for w in ('BEFORE', 'AFTER')]
    check('a saved game has the same ambience', loops[0] == loops[1] and loops[0], loops[1])


def files():
    box = G.own_box('files')
    own = box / 'HungerRedux/sound/test'
    own.mkdir(parents=True, exist_ok=True)
    for name, hz in (('a', 500), ('b', 700), ('c', 900), ('change', 400)):
        tone(own / f'{name}.wav', hz, 0.8)
    tone(own / 'long.wav', 600, 1)
    (own / 'loop.ogg').unlink(missing_ok=True)
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', str(own / 'long.wav'), '-metadata', 'LOOPSTART=0', '-c:a', 'libvorbis', str(own / 'loop.ogg')], check=True)
    rules = own.parent / 'sound.json'
    rules.write_text(json.dumps({'sounds': {'test/any': {'files': ['test/a.wav', 'test/b.wav', 'test/c.wav'], 'loudness': 0.5, 'range': 500},
                                            'test/a.wav': {'pitch': 200}}, 'rooms': {'5': {'seconds': 4, 'loudness': 0.5, 'treble': 0.9}}}))
    lines = ['stopsound', 's_room 0']
    for i in range(6):
        lines += [f's_record any{i}', 's_play_near test/any 100 0 0', '@seconds 0.5', 's_record', 'stopsound']
    lines += ['s_record double', 's_play_near test/a.wav 100 0 0', '@seconds 0.35', 's_record', 'stopsound',
              's_play_near test/any 700 0 0', '@seconds 0.1', 'echo FAR', 's_channels', 'stopsound']
    lines += ['s_record ogg', 's_play_near test/loop.ogg 100 0 0', '@seconds 2.5', 's_record', 'stopsound']
    lines += ['s_play_near test/change.wav 100 0 0', '@seconds 0.3', 'stopsound', '@seconds 5', 'echo CHANGE', '@seconds 7', 's_record changed', 's_play_near test/change.wav 100 0 0',
              '@seconds 0.5', 's_record', 'stopsound']
    lines += ['s_room 1', 'room_type 5', '@seconds 2', 's_room_info']
    log, done = box / 'output.txt', threading.Event()

    def change():
        log.unlink(missing_ok=True)
        while not done.is_set() and not (log.exists() and 'CHANGE' in log.read_text(encoding='utf-8', errors='replace')):
            time.sleep(0.1)
        tone(own / 'change.wav', 1000, 0.8)

    t = threading.Thread(target=change)
    t.start()
    text, s = G.play('they22', lines, 'files')
    done.set()
    t.join()
    got = [round(pitch(s[f'any{i}'][0]), -1) for i in range(6)]
    check('sound.json: variations, never the same twice in a row', set(got) <= {500, 700, 900} and len(set(got)) > 1 and all(x != y for x, y in zip(got, got[1:])), got)
    check('sound.json: pitch', abs(pitch(s['double'][0]) - 1000) < 5, f'{pitch(s["double"][0]):.0f} Hz')
    check('sound.json: range', 'test/' not in text.split('FAR')[-1].split('CHANNELS')[0], '')
    x = s['ogg'][0]
    check('.ogg plays and repeats', abs(pitch(x) - 600) < 3 and db(x[int(1.6 * RATE):int(2.3 * RATE)]) > -30, f'{pitch(x):.0f} Hz')
    check('a changed file is loaded', 'Hot-reloaded sound/test/change.wav' in text and abs(pitch(s['changed'][0]) - 1000) < 5, f'{pitch(s["changed"][0]):.0f} Hz')
    check('sound.json: rooms', 'type 5: echo 4.' in text or 'type 5: echo 3.9' in text, G.said(text, 'type 5')[:1])


def door():
    """Past the edge of a wall and back, next to a steady tone, in a .bsp"""
    own = G.own_box('door') / 'HungerRedux/sound/test'
    own.mkdir(parents=True, exist_ok=True)
    tone(own / 'long.wav', 300, 1)
    (own / 'loop.ogg').unlink(missing_ok=True)
    subprocess.run(['ffmpeg', '-v', 'error', '-y', '-i', str(own / 'long.wav'), '-metadata', 'LOOPSTART=0', '-c:a', 'libvorbis', '-q:a', '9', str(own / 'loop.ogg')], check=True)
    steps = [round(1290 - 5 * abs(i)) for i in range(-44, 1)] + [round(1290 - 5 * i) for i in range(45)]
    lines = ['noclip', 'stopsound', 's_play_at test/loop.ogg 1300 1360 784 0.5', 'test_place 1290 1540 720 0', '@seconds 1', 's_room_info', 's_record open', '@seconds 0.5', 's_record', 's_record walk']
    lines += [x for a in steps[45:] + steps[:45] for x in (f'test_place {a} 1540 720 0', '@seconds 0.03', 's_channels')] + ['s_record', 'test_place 1070 1540 720 0', '@seconds 1', 's_channels', 's_room_info']
    text, s = G.play('they22', lines, 'door')
    seen = [[float(x) for x in re.search(r'gain (\S+), room (\S+), treble (\S+) Hz', l).groups()] for l in G.said(text, 'loop.ogg')]
    seen = seen[:-1]          # the last one is somewhere else
    gains = np.array([x[0] for x in seen])
    print('   gain on the way:', ' '.join(f'{x:.2f}' for x in gains))
    print('   treble on the way:', ' '.join(f'{x[2]:.0f}' for x in seen[::4]))
    jump = np.abs(np.diff(20 * np.log10(np.maximum(gains, 1e-3)))).max()
    check('past a corner: it gets quieter and duller', gains.min() < gains.max() * 0.75 and min(x[2] for x in seen) < 12000, f'{gains.max():.2f} to {gains.min():.2f}')
    check('past a corner: no jump', jump < 3, f'at most {jump:.1f} dB in 30 ms')
    a, b = clicks(s['open'][0]), clicks(s['walk'][0])
    check('past a corner: no clicks', b < a + 25 and b < -40, f'{b:.0f} dB, while standing {a:.0f} dB')
    return text, {}


def gate():
    """a sliding door between the ears and a machine, closed, then open"""
    lines = ['noclip', 'stopsound', 's_mixer 1', 's_play_at ambience/alien_powernode.wav -1540 -2480 520 0.5', 'test_place -1690 -2480 490 0', '@seconds 1.5', 's_path -1540 -2480 520', 'echo OPEN',
             '@seconds 4', 's_path -1540 -2480 520', 's_room_info']
    text, s = G.play('they21', lines, 'gate', script='stage("start", function() wait(3.5) fire("gasrmdr") end)')
    p = [[float(x) for x in re.search(r'gain (\S+), treble up to (\S+) Hz', l).groups()] for l in G.said(text, 'PATH from')]
    print('\n'.join(G.said(text, 'PATH meets')))
    check('a closed door muffles, an open one does not', p[0][0] < 0.75 and p[0][1] < 3000 and p[1][0] > 0.85 and p[1][1] > 8000, p)
    return text, {}


def lips():
    """the same sentence of somebody with the new mixer and with the old one"""
    def speak(mixer):
        text, _ = G.play('they21', ['noclip', f's_mixer {mixer}', 'test_place -1840 -2130 490 270', '@seconds 2.5', *(['s_channels', '@seconds 0.05'] * 60)], f'lips{mixer}',
                         script='stage("start", function() wait(2.5) fire("talk2") end)')
        return [int(re.search(r'mouth (\d+)', l).group(1)) for l in text.splitlines() if re.search(r'CHANNEL .* channel 2 ', l)]
    with ThreadPoolExecutor(2) as pool:
        new, was = pool.map(speak, (1, 0))
    print('   new:', new, '\n   old:', was)
    check('lips move as before', min(len(new), len(was)) > 10 and np.std(new) > 3 and 0.6 < np.mean(new) / max(np.mean(was), 1) < 1.7, f'on average {np.mean(new or [0]):.0f}, before {np.mean(was or [0]):.0f}')


def map_():
    # they22 is a .bsp: valley is a map of triangles
    lines = ['s_times', 's_mixer 1.5']
    lines += [f's_play_near ambience/alien_powernode.wav {100 + 37 * i % 500} {(-1) ** i * (50 + 61 * i % 400)} {i % 7 * 10} 0.3 0.1' for i in range(60)]
    lines += ['@seconds 1', 's_times', '+left', '@seconds 2', 's_times', '-left', 'stopsound', 's_mixer 0', '@seconds 0.5']
    lines += ['s_mixer 1', 's_room_info', 's_channels', 's_record walk', 'noclip', 's_play_near ambience/alien_powernode.wav 100 0 0 0.3 0.5', '@seconds 0.3']
    lines += [x for i in range(50) for x in (f'test_place {64 + i * 10} {-1440 + i * 4} 460 {i * 5}', '@wait 3')]
    lines += ['s_channels', 's_record', 's_room_info']
    text, s = G.play('valley', lines, 'map')
    times = [float(l.split(':')[1].split()[0]) for l in G.said(text, 'SOUND TIME')]
    check('sixty sounds', max(times[1:]) < 0.5, f'{times} ms a frame')
    x = s['walk']
    print('   walk:', x.shape, f'{clicks(x[0]):.0f} dB treble', [round(float(db(x[:, i:i + RATE // 4])), 1) for i in range(0, x.shape[1] - RATE // 4, RATE // 4)])
    return text, s


def ride():
    lines = ['script_run stop("start") fade_in(0.1) drive("car","road",150,45) start("road") start("rain") start("radio")', 's_times', '@seconds 8']
    for i in range(3):
        lines += [f's_record ride{i}', '@seconds 7', 's_record', 's_room_info', 's_channels', 's_times']
    text, s = G.play('ride', lines, 'ride')
    for i in range(3):
        x = s[f'ride{i}']
        print(f'   {db(x):.1f} dB, loudest {np.abs(x).max():.2f}, at the limit {np.mean(np.abs(x) > 0.96) * 100:.2f} %')
    check('the ride never clips', all(np.mean(np.abs(x) > 0.995) < 1e-3 for x in s.values()), '')
    return text, s


if __name__ == '__main__':
    parts = {'door': door, 'gate': gate, 'lips': lips, 'old': old, 'files': files, 'map': map_, 'ride': ride}
    chosen = sys.argv[1:] or list(parts)
    with ThreadPoolExecutor(2) as pool:
        results = {n: pool.submit(parts[n]) for n in chosen}
    for n, r in results.items():
        r = r.result()
        if r:
            for l in r[0].splitlines():
                if any(x in l for x in ('ROOM', 'EARS', 'SOUND TIME', 'Host_', 'SLOW')) or ('CHANNEL ' in l and 'gain 0.000, room 0.000' not in l):
                    print(n, l[:220])
    print(f'{len(FAILED)} wrong' if FAILED else 'all as it should be')
    sys.exit(bool(FAILED))
