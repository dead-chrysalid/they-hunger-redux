# New beginning: state

Branch `beginning`. Brief: `docs/parallel-work.md`, "New beginning". The owner's list: `docs/map-migration-plan.md`, sections 1 and 2.

A new game starts with the ride at night. The car is hit by lightning, breaks through the boards at the old landing and falls into the
lake above the dam. The player wakes up in the wreck, below the dam, in a gorge without a way up. In the lit window of the sluice house
somebody opens the gate. The siren wails, the water rises over the roof of the car. The one headlight that still burns shines into the
only way out: the pipe, whose grate the car has broken. What floats is drawn into it, and so is a swimmer. After it the known way through
the valley begins.

## The owner's list for the ride

| Wish | What was done |
| --- | --- |
| Speed | Fewer objects and materials, everything of the car matt and simple. Numbers under "Speed" |
| Too bright, car most of all, moon weaker, fewer lamps | Moon a third, fog and sky darker, 3 lit windows in the village, dials barely glow |
| Ground too shiny, must make sense | Rain made every ground wet like glass (`rainWetness` 1, now .12 to .16). Verge, mud, ditch, grass, forest floor, tracks at the ways in, own painted textures |
| Roadside unfinished | Fences, ways in, wood piles, letter boxes, a wreck, crosses, washing line, scarecrow, graveyard, stones, logs, reeds |
| Trees float | Real height of the ground's triangles, sunk by slope, roots |
| Somebody in every window | Three figures in the whole ride |
| Zombie at the sign | Gone |
| Holes and round shapes in the car | Body and cabin built anew as closed, angular shapes |
| Fuel gauge | Full |
| Engine and key | Modelled after how a real engine fires; starter, key, lever, button; the engine has gears now |
| Barren place of the lightning | Old landing with boathouse, jetty and boat, transformer, warning sign, the dam with its sluice house and red lamp |

## Files

New: `tools/scenes/{car_sounds,listen,look,roadside,river}.py`. Private content repository: `mapsrc/ep1start` (copy of `episode1`; new:
`start.py`, `script.lua`, one line at the end of `extra.py`), `scenes/beginning` (what the scripts of the ride make).

Changed, all of them files of the ride only: `tools/scenes/{ride,car,sounds}.py`, `ride.lua`, `docs/scenes.md`. No engine, game or renderer code.

## How to try it

`work/beginning-try/StartGame.cmd`, New Game. To the gorge directly: `map ep1start` in the console (without the waking up).
How it is made: `docs/scenes.md`.

## For the others

- **Weather zones (coordinator):** `they2` is only the gorge and the pipe now. Wanted there: what `river.py` writes for `they2` (thunderstorm, `rainWetness` .16,
  `skyIntensity` .55), in the pipe nothing changes. The ride itself still uses one `trigger_weather` (`storm`), fired by its script; it can become a zone.
- **Speed:** ride, 3440x1440, Neon's settings, nothing else running: 7.5 to 7.9 ms a frame (about 130 a second) at three places, limited by the
  graphics card: lighting 4.3, post 2.0 to 2.3, upscaling 1.2. 144 would need 6.9: what is left is the renderer's. In the gorge: graphics card 10.6 to 11.7 ms,
  processor 17 to 22 ms. That is the big map (`episode1` was measured with 15 to 25 before), but the gorge was not compared with the old lake at the same moment.
- `Error: SV_StartSound: !0 not precached` in the console comes from `episode1` and was there before.

## Tested

- New Game in a folder made like `beginning-try` (hidden window): ride starts; saved and loaded while the lightning hits; level change; wakes up in the car;
  swims into the pipe; saved and loaded there; on past the place to breathe (y 1706). The baked light of both maps is loaded.
- The start of the ride with real presses of the use key: key three times, lever; saved and loaded while driving; up to the village.
- Saved and loaded in the middle of the climb onto the roof.
- A player who does nothing: stands until the water carries them off, then the current takes them through the mouth to y 420. There it ends.
- Pictures of all of it looked at.

## Not tested

- Nobody has heard the sounds. Engine, starter, key, lever were only compared as spectra with recordings.
- The ride in one go from start to end. It was run in three pieces (start to village, storm to river, crab and title from pictures before).
- The rest of episode one after the first tunnel in this copy. Only they2 was changed, the walks of the layout were not run again.
- `work/beginning-try` itself was not started: only its twin in `work/regress/beginning-try-test`.

## Open questions for Neon

- Is it dark enough, or too dark? The gorge on the roof of the car and the pipe behind the mouth are nearly black.
- The figure who opens the gate is never explained. Is that right?
- They1 later: the road of the ride goes on past the landing. Nothing blocks a way on.

## To merge

1. Branch `beginning` (only `tools/scenes`, `docs`, and the commit about build priority that is on `assets`, too).
2. Content: `start.py`, `script.lua`, the last line of `extra.py` and the walk `gorge` from `mapsrc/ep1start` into `mapsrc/episode1` (its `notes.md` says how), build, bake.
3. Into the game: `models/ride`, `sound/ride`, `scripts/ride_*.lua`, `maps/ride`, `rt/scenes/ride`, and the entries of `rt/data/{textures,weather,vegetation}.json`
   (`stage.merged` puts them together). `river.py` writes `they2` into `weather.json`.
4. `gameinfo.txt`: `startmap "ride"`. The chapter list still names `thintro`, if it has one.
