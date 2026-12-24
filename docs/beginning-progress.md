# New beginning: state

Branch `beginning`. Brief: `docs/parallel-work.md`, "New beginning". The owner's list: `docs/map-migration-plan.md`, sections 1 and 2.

A new game starts with the ride at night. The car is hit by lightning, breaks through the boards at the old landing and falls into the
lake above the dam. The player wakes up in the wreck, below the dam, in a gorge without a way up. In the lit window of the sluice house
stands an outline. It pulls a lever and the gate opens. The siren wails, the water rises over the roof of the car. The one headlight that still burns shines into the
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
  graphics card: lighting 4.3, post 2.0 to 2.3, upscaling 1.2. 144 would need 6.9: what is left is the renderer's. In the gorge, after the second
  round of light: graphics card 9.7 to 10.5 ms (lighting 5.6 to 7.0, post 2.2 to 2.9, upscaling 1.2 to 1.3), processor 14.4 to 16.3 ms, so about 60 to 70 a second and limited
  by the processor. Two places on the roof of the car, 3440x1440, another test window was open around that time. In the first round it was 10.6 to 11.7 and 17 to 22: the
  machine was busier then, the new lamps did not cost anything that can be seen. The big map takes most of it (`episode1`: processor 15 to 25). Measure again when branch `speed` is in.
- `Error: SV_StartSound: !0 not precached` in the console comes from `episode1` and was there before.

## After Neon has played (24 December, third round)

| Neon | Cause, and what was done |
| --- | --- |
| Radio: only the first line | The file was whole (`radio1.wav`, 19 s). The radio is a hidden actor, hidden ones are not sent to the player, so its sound stayed on the road and the car drove away from it. Now the car speaks for its hidden parts (`Cinema_Voice`, sdk). Hits every script with sounds from hidden, attached actors |
| Car too fast | 320 instead of 440 units a second (needle just over 30 miles), 190 at both bend signs, 230 in the village and between the houses. From the first gear to the strike about 2:18 (reckoned), before about 1:45 |
| Gas pedal at the bend sign | Brakes before the sign, faster only behind it. Same at the first one |
| Crab | Brakes hard to walking speed when it lands, pedal down when it is at the glass: that throws it over the roof |
| First half weaker than the second | A farm with one lit window, barn, washing, scarecrow (s 4000), a chapel with a red window and crosses (6830), candles at the wreck (8580), a sawmill (9720), flickering lamps, lightning twice |
| Gorge: zombies, noise | No figure but the outline in the window. The siren sounds six seconds, the waterfall is quieter, thunder is far away and rare |
| Light without a source | The fill lamp over the car is gone. Its place took the glare of the floodlight, right at that lamp |
| Shorter waking up | Three seconds, then the door is stuck: it glows, four kicks with the use key, each bends it further, then it flies off. Two seconds later the player stands on the roof and is free. Before 20 seconds without control |
| Outlines on zombies, gate, water | Gate and water were doors with the flag "use only", which makes them usable: flag removed, and rising water is never usable now (`doors.cpp`). Zombies: the script made them visible with `usable`; an actor without `target` is not usable any more (`cinema.cpp`) |
| Crash | Very likely not the zombie. Using all three kinds of zombie 13 times (HUD on, script running, after loading) does not crash. But the game ended at 22:35:28, while two test windows of this session were loading: the graphics card runs out of memory then, the game closes, Windows writes no report (there is none). A test died the same way later ("Vulkan call failed with result -2") |
| Heavy on the graphics card | Partly this session again: a light bake ran from 22:33 to 22:35. By itself the ride takes 7.2 to 8.5 ms at 3440x1440, less than the gorge. All trees together cost .2 to .6 ms; a fifth of them, hidden behind others, is gone, which cannot be measured. The rest is the resolution: lighting 4.1, post 2.0, upscaling 1.2 |

So that this does not happen again: while a game runs from a folder in `work/`, `regress.window` gives all tests one window together, and bakes wait (`somebody_plays`). It works only for branches that have it: **merge it early**.

An empty list of trees (`"trees":[]`) makes the renderer lose the device. Not looked into.

## The light of the gorge (second round)

It was nearly black (half of a picture below 0 to 5 of 255). Now: a cold floodlight on a mast at the western edge shines on the wreck and the water, a warm work lamp
hangs over the mouth of the pipe, the headlight under water is stronger, three old lamps lead through the pipe, the window of the sluice house glows warm, and the haze of
the night is brighter (weather `they2` in `river.py`). The ride is unchanged. Average brightness on the roof and the climb
47 to 61, they4 in `pairs-they4.png` 66; before 2 to 15. Baked again, pictures of the baked map looked at.

## Who is in the gorge (Neon, 24 December)

Zombies are met only after the church in they4. "It can be a silhouette of a zombie, just not throw any at the player's face." So: the three figures on the edge are gone, no
bodies, no monsters. The one at the lever is part of the picture of the lit window (`river.py`, choices 6 to 8 of `flotsam`): a black outline, no model, no face at any
brightness, 300 units up behind bars. When the player looks back from the pipe, the window is empty.

Nobody gets stuck: who does nothing is taken by the water after about half a minute, through the pipe (`info_current`) and up to the air in the place to breathe, with full
health. The current does not let anybody swim back into the gorge, so the walk `they3-they2` ends at the place to breathe now.

## Tested

Third round, on the finished files:

- The ride in one go with key, lever, radio, crab, title, strike and level change; saved and loaded while the host talks. His voice has the place of the car all the time
  (`s_show 1`).
- Door: real presses of the use key; saved and loaded between the kicks. New Game, kicks, roof, pipe, y 1902, saved and loaded in the ride and in the pipe.
- Nobody presses anything, no god mode: the door gives way after half a minute, then the water takes the player to the air at y 1329, health 100. Saved and loaded in the car
  and on the roof.
- `tools/regress.py --built script room world play`: no differences, but a picture of they5 taken during lightning; the same map again: none. `edit`, `blender` and `convert`
  were not run.

Earlier rounds:

- New Game in a folder made like `beginning-try` (hidden window): ride starts; saved and loaded while the lightning hits; level change; wakes up in the car;
  swims into the pipe; saved and loaded there; on past the place to breathe (y 1706). The baked light of both maps is loaded.
- The start of the ride with real presses of the use key: key three times, lever; saved and loaded while driving; up to the village.
- Saved and loaded in the middle of the climb onto the roof.
- A player who does nothing, without god mode: gets to the air at y 1329 with health 100, stays there alive, and can swim on north.
- After the last change once more: New Game to y 1908 with saving and loading in the ride and in the pipe; saving and loading in the car, at the lever, on the roof and at the
  place to breathe.
- Pictures of all of it looked at.

## Not tested

- Nobody has heard the sounds. Engine, starter, key, lever were only compared as spectra with recordings.
- The rest of episode one after the first tunnel in this copy. Only they2 was changed, the walks of the layout were not run again.
- `work/beginning-try` was made again after the last change and compared, but not started: its twin in `work/regress/beginning-try-test` was.

- The tunnel of they3 behind the place to breathe (y 1900) is black without a torch. That is as in `episode1`, nothing was changed there.

## Open questions for Neon

- The ride shows three still figures (a lit window, one upstairs, one on a dark porch) and the neighbour at the start. They are zombie models, seen from the car in the dark.
  Neon wants no zombies in the player's face before the church of they4: is that far enough away, or outlines there, too?
- They1 later: the road of the ride goes on past the landing. Nothing blocks a way on.

## To merge

1. Branch `beginning` (only `tools/scenes`, `docs`, and the commit about build priority that is on `assets`, too).
2. Content: `start.py`, `script.lua`, the last line of `extra.py` and the walk `gorge` from `mapsrc/ep1start` into `mapsrc/episode1` (its `notes.md` says how), build, bake.
3. Into the game: `models/ride`, `sound/ride`, `scripts/ride_*.lua`, `maps/ride`, `rt/scenes/ride`, and the entries of `rt/data/{textures,weather,vegetation}.json`
   (`stage.merged` puts them together). `river.py` writes `they2` into `weather.json`.
4. `gameinfo.txt`: `startmap "ride"`. The chapter list still names `thintro`, if it has one.
