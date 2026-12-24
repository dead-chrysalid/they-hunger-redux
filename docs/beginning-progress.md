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
| Speed | Fewer objects and materials, everything of the car matt and simple. Numbers below |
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

New: `tools/scenes/{car_sounds,listen,look,roadside,river}.py`. Private content repository: `mapsrc/ep1start` (copy of `episode1`, new:
`start.py`, `script.lua`, one line at the end of `extra.py`), `scenes/beginning` (what the scripts of the ride make).

Changed, all of them files of the ride only: `tools/scenes/{ride,car,sounds}.py`, `ride.lua`, `docs/scenes.md`. No engine, game or renderer code.

## How to try it

`work/beginning-try/StartGame.cmd`, New Game. To the gorge directly: `map ep1start` in the console (without the waking up).
How it is made: `docs/scenes.md`.

## For the others

- **Weather zones (coordinator):** `they2` is only the gorge and the pipe now. Wanted there: what `river.py` writes for `they2` (thunderstorm, `rainWetness` .16,
  `skyIntensity` .55), in the pipe nothing changes. The ride itself still uses one `trigger_weather` (`storm`), fired by its script; it can become a zone.
- **Speed:** the ride is limited by the graphics card now, not by the processor.
