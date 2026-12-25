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

Next: tests in the game, `work/sound-try`, list of places.

## How to test

- `python tools/sound/test.py`: the core alone, seconds.
- `python tools/sound/test_game.py [old] [map] [ride]`: in the hidden, silent game.
- By hand in the console: `s_room_info 1`, `s_channels`, `s_path x y z`, `s_play_near file forward right up`, `s_times`, `s_record name` ... `s_record`.

## Decisions

- Timbre: `s_smooth 0`, sounds of 11 and 22 kHz keep the rough treble they always had. `s_smooth 1` smooths it. For Neon's ears.
- How loud a sound is over the distance stays as it was (it ends at 1000 units / attenuation): monsters and balance rely on it.
- Loops that stand in the map (`ambient_generic`) are muffled less: many were placed inside of walls.
- An `env_sound` changes the echo that the map gives, and only indoors, because the last one stays in force when one goes outside. With an entry under `rooms` in `sound.json` it decides alone.
- Sounds without attenuation, menus, music, rain and wind (they play on the player) have no direction and no echo.

## Changed old files

`s_mix.c` (three parts became functions, hook for the new mixer), `s_main.c` (hooks, variations), `s_load.c` (`.ogg` in place of a missing `.wav`), `sound.h`, `soundlib` (`.ogg`), `common.h` (one enum), `sv_game.c` (sentence 0),
`xash.vcxproj`, `mainui/menus/SourceMenus.cpp`. New: `s_space`, `s_room`, `s_mixer`, `s_groups`, `s_hrtf.h`, `snd_ogg.c`, `3rdparty/vorbis` (from the older checkout `openremix` on this disk, no download).
