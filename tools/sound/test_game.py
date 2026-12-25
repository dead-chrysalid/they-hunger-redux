"""The sound in the real game, out of sight and silent: what the mixer makes is written to a file and measured.

    python tools/sound/test_game.py [old] [map] [ride]      (without arguments: all three, two at a time, about a minute and a half)

old: the new mixer against the old one, sentences, saved games, sound.json, .ogg, files that change while the game runs
map: walls, a walk past a corner, sixty sounds at once, under water
ride: the opening ride, for everything at once
"""
import json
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
    box = G.own_box('old')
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
    files = ['weapons/357_shot1.wav', 'ambience/alien_powernode.wav', 'barney/ba_pain1.wav', 'doors/doormove2.wav']
    lines = ['s_room 0']
    for mixer in (1, 0):
        lines += [f's_mixer {mixer}', '@seconds 0.3']
        for i, f in enumerate(files):
            lines += [f's_record {mixer}_{i}', f's_play_near {f} 200 0 0 0.8', '@seconds 1.2', 's_record', 'stopsound']
        lines += [f's_record {mixer}_word', 'spk !SC_SCREAM1', '@seconds 1.5', 's_record', 'stopsound']
    lines += ['s_mixer 1', 'spk !0', '@seconds 0.3', 'echo FIRST', 's_channels', 'stopsound']
    for i in range(6):
        lines += [f's_record any{i}', 's_play_near test/any 100 0 0', '@seconds 0.5', 's_record', 'stopsound']
    lines += ['s_record double', 's_play_near test/a.wav 100 0 0', '@seconds 0.35', 's_record', 'stopsound',
              's_play_near test/any 700 0 0', '@seconds 0.1', 'echo FAR', 's_channels', 'stopsound']
    lines += ['s_record ogg', 's_play_near test/loop.ogg 100 0 0', '@seconds 2.5', 's_record', 'stopsound']
    lines += ['s_play_near test/change.wav 100 0 0', '@seconds 0.3', 'stopsound', '@seconds 6', 'echo CHANGE', '@seconds 9', 's_record changed', 's_play_near test/change.wav 100 0 0',
              '@seconds 0.5', 's_record', 'stopsound']
    lines += ['s_room 1', 'echo BEFORE', 's_channels', 'save sndtest', '@seconds 0.5', 'load sndtest', '@waitmap they22', '@seconds 1', 'echo AFTER', 's_channels',
              'room_type 5', '@seconds 2', 's_room_info']
    log, done = box / 'output.txt', threading.Event()

    def change():
        log.unlink(missing_ok=True)
        while not done.is_set() and not (log.exists() and 'CHANGE' in log.read_text(encoding='utf-8', errors='replace')):
            time.sleep(0.1)
        tone(own / 'change.wav', 1000, 0.8)

    t = threading.Thread(target=change)
    t.start()
    text, s = G.play('they22', lines, 'old')
    done.set()
    t.join()
    for i, f in enumerate(files):
        new, was = s[f'1_{i}'], s[f'0_{i}']
        n = min(new.shape[1], was.shape[1])
        off = [band(new[0, :n], lo, hi) - band(was[0, :n], lo, hi) for lo, hi in ((50, 300), (300, 1000), (1000, 3000), (3000, 6000))]
        check(f'new against old, {f}', max(map(abs, off)) < 3 and abs(db(new[:, :n]) - db(was[:, :n])) < 2, 'dB ' + ' '.join(f'{x:+.1f}' for x in off))
    a, b = s['1_word'], s['0_word']
    check('a sentence is as before', abs(db(a) - db(b)) < 0.3 and db(a) > -40, f'{db(a):.1f} and {db(b):.1f} dB')
    part = text.split('FIRST')[-1][:600]
    check('the first sentence plays', 'CHANNEL 64 !0' in part and 'sample 0 ' not in part.split('CHANNELS')[0], '')
    got = [round(pitch(s[f'any{i}'][0]), -1) for i in range(6)]
    check('sound.json: variations, never the same twice in a row', set(got) <= {500, 700, 900} and len(set(got)) > 1 and all(x != y for x, y in zip(got, got[1:])), got)
    check('sound.json: pitch', abs(pitch(s['double'][0]) - 1000) < 5, f'{pitch(s["double"][0]):.0f} Hz')
    check('sound.json: range', 'test/' not in text.split('FAR')[-1].split('CHANNELS')[0], '')
    x = s['ogg'][0]
    check('.ogg plays and repeats', abs(pitch(x) - 600) < 3 and db(x[int(1.6 * RATE):int(2.3 * RATE)]) > -30, f'{pitch(x):.0f} Hz')
    check('a changed file is loaded', 'Hot-reloaded sound/test/change.wav' in text and abs(pitch(s['changed'][0]) - 1000) < 5, f'{pitch(s["changed"][0]):.0f} Hz')
    loops = [sorted(set(l.split()[2] for l in text.split(w)[-1].split('CHANNELS')[0].splitlines() if 'CHANNEL ' in l)) for w in ('BEFORE', 'AFTER')]
    check('a saved game has the same ambience', loops[0] == loops[1] and loops[0], loops[1])
    check('sound.json: rooms', 'type 5: echo 4.' in text or 'type 5: echo 3.9' in text, G.said(text, 'type 5')[:1])


def map_():
    # they22 is a .bsp: valley is a map of triangles
    lines = ['echo TIMES', 's_times']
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
    lines = ['script_run stop("start") fade_in(0.1) drive("car","road",150,45) start("road") start("rain") start("radio")', 's_times']
    for i in range(6):
        lines += [f's_record ride{i}', '@seconds 7', 's_record', 's_room_info', 's_channels', 's_times']
    text, s = G.play('ride', lines, 'ride')
    for i in range(6):
        x = s[f'ride{i}']
        print(f'   {db(x):.1f} dB, loudest {np.abs(x).max():.2f}, at the limit {np.mean(np.abs(x) > 0.96) * 100:.2f} %')
    check('the ride never clips', all(np.mean(np.abs(x) > 0.995) < 1e-3 for x in s.values()), '')
    return text, s


if __name__ == '__main__':
    parts = {'old': old, 'map': map_, 'ride': ride}
    chosen = sys.argv[1:] or list(parts)
    with ThreadPoolExecutor(2) as pool:
        results = {n: pool.submit(parts[n]) for n in chosen}
    for n, r in results.items():
        r = r.result()
        if r:
            for l in r[0].splitlines():
                if any(x in l for x in ('ROOM', 'EARS', 'SOUND TIME', 'Host_')) or ('CHANNEL ' in l and 'gain 0.000, room 0.000' not in l):
                    print(n, l[:220])
    print(f'{len(FAILED)} wrong' if FAILED else 'all as it should be')
    sys.exit(bool(FAILED))
