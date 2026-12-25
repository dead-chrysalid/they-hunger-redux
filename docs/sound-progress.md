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

## State

- [ ] first full build of the folder
- [ ] everything else

