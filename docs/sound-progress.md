# Better sound: state

Branch `sound`, folder `work/sound-src`. Task: [parallel-work.md](parallel-work.md) "Third round", [map-migration-plan.md](map-migration-plan.md) "7. Navmeshes and sound".

## Decision: a mixer of our own, not OpenAL Soft

The question was whether the library is the best way. It isn't, for this engine:

- The engine mixes in the main thread into a ring buffer, and everything hangs on that: words of sentences with their own pitch, start and end, lip movement read from the sample that
  plays right now, loop points, positions in saved games, streams, the pause in the menu. With OpenAL each of these has to be rebuilt with queued buffers and offsets that are asked back from
  another thread. That is most of the work and most of the risk, and Neon would hear every mistake.
- What the library would give is direction by headphones, a low-pass filter and reverb. These are three small, well-known parts (a short filter for each ear, two one-pole filters, a feedback delay network).
- Our own is exact: the same input gives the same samples, so tests can compare numbers. No download, no DLL, no second licence.
- What the library does better: its filters for the ears were measured on a dummy head, ours are calculated (sphere with ears and outer ears). The table is one file (`s_hrtf.h`, made by `tools/sound/hrtf.py`),
  so a measured one can replace it later, if Neon finds front and back hard to tell apart. That would be a download of about 1 MB and needs Neon's yes. **Nothing has to be downloaded now.**
- 2026-12-25: the coordinator passed on Neon's yes to `openal-soft-1.25.2.tar.bz2` (source code, 1.1 MB, openal-soft.org). It came when our own mixer was finished, so it was **not downloaded and not used**: there is no new DLL.
  If Neon finds front and back hard to tell apart, the ear data in that package is the first thing to look at (look at its licence, too). Data from other places is not allowed.

## Plan

| File | What |
| --- | --- |
| `engine/engine/client/s_space.c`, `.h` | The sound itself: ears, muffling, room, limiter. Knows nothing of the engine, so a small program can test it |
| `engine/engine/client/s_hrtf.h` | Filters for the ears, from `tools/sound/hrtf.py` |
| `engine/engine/client/s_room.c` | Questions to the map: how muffled, from where does it come around the corner, how large is the room, what is it made of |
| `engine/engine/client/s_groups.c` | `sound.json`, hot reload |
| `s_mix.c`, `s_main.c`, `s_load.c` | small hooks; the old mixer stays, `s_mixer 0` |
| `tools/sound/` | tests with numbers |

Channels, sentences, loops, saves stay in the old code. Only the last step is new: instead of adding a channel into the paint buffer with two volumes, it is fetched as numbers and goes through the new part.

## State (2026-12-25)

Done and committed:
- New mixer in the engine (`s_mixer 1`, `0` is the old one, both can be switched while it plays). Direction for headphones or loudspeakers, muffling, echo of the room, under water, limiter instead of clipping, no clicks when
  a sound is stopped.
- Questions to the map: 128 lines from the ears tell size, material and sky, one line about half a microsecond. For each sound ten times a second: free, through the wall, around one corner, around two.
- `sound/sound.json`, `.ogg` for sounds and music, hot reload, first sentence of `sentences.txt`, settings in the SOUND window.
- The buffer in front of the device is 60 ms instead of 120 ms when frames are even, it grows by itself after long frames. What was played is wiped, so a hitch is a gap and no stutter of old sound.

**Finished, Neon has to listen.** `work/sound-try/StartGame.cmd`: the whole game, a new game begins with the ride. Manual: [sound.md](sound.md).

## Where one hears it best (headphones on, `~` for the console)

1. New game: the ride. Radio and engine are below and in front, thunder and rain all around. Look around: the radio stays where it is.
2. Beginning of episode one (`map episode1`): the waterfall. Turn once around yourself, then go behind a rock.
3. `test_place -3544 2872 -170 0` in episode one: a metal duct. Shoot or walk: short and hard.
4. `test_place -8880 -6900 -1160 0`: a cave, 2.4 seconds of echo. Then any place outside.
5. A house with zombies: stand next to a door, close it, open it. Go past the edge of the door slowly.
6. Any water: dive.
7. In the SOUND window switch SOUND SYSTEM between NEW and HALF-LIFE at the same place.

## Tested

`python tools/sound/test.py` (the core, seconds) and `test_game.py [door] [gate] [lips] [old] [files] [map] [ride]` (hidden game, about 50 s a part, two at a time): all as it should be.

| What | Number |
| --- | --- |
| New against old, sound in front | loudness within 1.2 dB, each band within 1.5 dB. Without direction: the same |
| Between the ears at 90 degrees | 0.61 ms and 11 dB |
| Behind against in front | 5.5 dB less treble |
| A closed door | 0.62 as loud, treble up to 1800 Hz. Open: unchanged |
| Past a corner at walking pace | at most 2.4 dB in 30 ms, no click |
| Cut off in the middle | click 38 dB lower than the old way |
| Echo | duct 0.3 s, concrete rooms 0.5 to 1 s, caves up to 2.4 s. The core does what it is told within a few percent |
| Lips | 19 on average with both mixers |
| Time | 0.03 ms a frame in normal places, 60 sounds at 144 frames 0.12 ms, while turning 0.17 ms, asking the map 0.02 ms |
| From the mixer to the device | 45 to 65 ms, before 120 |

Started once as a whole game, hidden (ride, episode one, save, load). That was a copy like `sound-try` in its own folder, `sound-try` itself was not started.

**Not tested:**

- Whether it sounds good. Nobody has listened yet.
- `tools/regress.py`: has to run before the merge goes live.
- Going from one map to the next, music as `.ogg`, LISTENING WITH: SPEAKERS in the game.
- Under water: only in the core, not in a map.
- Voices over the network, films, a long session.

## Open, for Neon

- Is front and back clear enough? If not: a measured table instead of the calculated one, from the OpenAL Soft package (about 1 MB), see the decision above.
- Is the echo too strong or too weak (`s_roomvolume`), are walls too thick?
- `s_smooth 1`: better or too dull?

## For the merge

- No change of the interfaces between engine, renderer and game. Only `xash.dll` and `menu.dll` are different (the change in `sv_game.c` is in `xash.dll`).
- New files in `xash.vcxproj`; the vorbis folder comes from the disk, licences are next to it, `THIRD_PARTY.md` has a line.
- `HungerRedux/sound/sound.json` is committed in the content repository (44 sounds with small differences in pitch). It has to go into the live game, and into `work/maps/extra/HungerRedux/sound` for tests.
- "lavaman" in they9 can be heard now (`!TH_SCREAM1`).
- `sound-try` does not have the repair of "Too many geometry infos" of the speed session: it can stop there as in `all-try`.

## Decisions

- Timbre: `s_smooth 0`, sounds of 11 and 22 kHz keep the rough treble they always had. `s_smooth 1` smooths it. For Neon's ears.
- How loud a sound is over the distance stays as it was (it ends at 1000 units / attenuation): monsters and balance rely on it.
- Loops that stand in the map (`ambient_generic`) are muffled less: many were placed inside of walls.
- An `env_sound` changes the echo that the map gives, and only indoors, because the last one stays in force when one goes outside. With an entry under `rooms` in `sound.json` it decides alone.
- Sounds without attenuation, menus, music, rain and wind (they play on the player) have no direction and no echo.

## Changed old files

`s_mix.c` (three parts became functions, hook for the new mixer), `s_main.c` (hooks, variations), `s_load.c` (`.ogg` in place of a missing `.wav`), `sound.h`, `soundlib` (`.ogg`), `common.h` (one enum), `sv_game.c` (sentence 0),
`xash.vcxproj`, `mainui/menus/SourceMenus.cpp`. New: `s_space`, `s_room`, `s_mixer`, `s_groups`, `s_hrtf.h`, `snd_ogg.c`, `3rdparty/vorbis` (from the older checkout `openremix` on this disk, no download).
