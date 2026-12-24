# Lua scripts for maps

A map gets a script when `HungerRedux/maps/<map>/script.lua` exists. Maps without one work as before. The language is
Lua 5.4; the runtime is `sdk/dlls/script.cpp`.

```lua
stage("start", function()          -- runs once, when the map is played for the first time
	wait_for("church_trigger")      -- until something in the map fires that name
	go("ambush")
end)

stage("ambush", function()
	fire("church_door", "off")
	for i = 1, 3 do
		spawn { class = "monster_zombie", at = "grave" .. i, name = "wave" }
		wait(0.8)
	end
	wait_dead("wave")
	fire("church_door", "on")
end)

on("secret_button", function(who)  -- each time something in the map fires that name
	state.secrets = (state.secrets or 0) + 1
	text("Secrets found: " .. state.secrets)
end)
```

[examples/they4-graveyard.lua](examples/they4-graveyard.lua) does a scene of the campaign that way.

Save the file while the game runs, and it is used within a second. Stages that wait go on with the new version. If
you changed what a stage has already done, that stage starts again from its top. If the script has a mistake, the
console shows its line and the old version goes on.

## Stages, handlers and the map

- `stage(name, function)` is one part of the story. Several can run at once. Each runs once at a time.
- `on(name, function(who, how, value))` runs when anything fires the name: a trigger, a button, a multi_manager, a
  dying monster, or another script. No entity with that name is needed. `who` is the entity that caused it (often the
  player, but a relay or multi_manager passes on itself). If the function is still waiting from the last time, the new
  one is ignored.
- `fire(name)` works like a trigger in the map with that target. Everything that an entity can do when it is triggered,
  a script can start.
- To replace a multi_manager, `remove()` it and use `on()` with its name.

## Saving

A game can be saved at any moment, also in the middle of a stage. After loading, the stage goes on at the `wait` where
it was, with its local variables. For that, three rules:

1. What has to be known later or elsewhere goes into `state.<name>` (this map) or `campaign.<name>` (all maps).
   Both hold numbers, text, `true`, `false`; `state` also holds entities.
2. Locals at the top of the file are for things that never change. The console warns if a stage changes one.
3. Don't use entities or tables as keys of a table that you go through with `pairs`: their order is not always the same.

The way it works: the game notes what a stage did and what it was told, and after loading it runs the stage again from
its top with the noted answers, without doing anything twice. A stage that does more than 4000 things in one go is
too long for that. The console warns, and it would start from its top. Split long loops with `go()`.

## Functions

`who` is a targetname, which can mean several entities, or one entity. `place` is a name, an entity or `{x, y, z}`.

| Waiting | |
| --- | --- |
| `wait(seconds)` | |
| `wait_for(name, timeout)` | Until the name is fired. Returns who fired it, or `false` after the timeout. Timeouts are optional everywhere |
| `wait_until(function, timeout)` | Until the function returns true, looked at ten times a second. It may ask, but not change anything |
| `wait_dead(who, timeout)` | Until none of them lives. Also true when there never was one, so wait until they are spawned |
| `wait_near(who, range, timeout)` | Until the player is that close |

| Stages | |
| --- | --- |
| `go(stage)` | Ends this stage and starts another |
| `start(stage)`, `stop(stage)` | Another one, at the same time. Does nothing if it runs already |
| `running(stage)` | |

| Doing | |
| --- | --- |
| `fire(name, how, value)` | `how`: `"toggle"` (default), `"on"`, `"off"` or `"set"` |
| `spawn { class=, at=, name=, angle=, ... }` | Returns the entity. All other keys are the ones of the map editor |
| `remove(who)`, `kill(who)`, `hurt(who, amount)` | |
| `move(who, place)` | Also turns it when the place is an entity |
| `sound(file, who, volume)` | From that entity, or everywhere. `"!NAME"` plays a sentence |
| `text(message, seconds)` | On the screen |
| `shake(strength, seconds)`, `fade_out(seconds, hold)`, `fade_in(seconds)` | Without `hold` it stays black |
| `give(class)` | To the player |
| `print(...)` | In the console |

| Asking | |
| --- | --- |
| `alive(who)`, `count(who)`, `exists(who)` | How many live, how many there are, if there is one |
| `health(who)`, `class(who)`, `name(who)` | |
| `pos(who)` | Returns x, y, z |
| `distance(place, who)` | To the nearest |
| `find(name, number)` | One entity of that name, the first by default |
| `has(class)` | If the player has the weapon |
| `random(high)`, `random(low, high)`, `random()` | Whole numbers, or from 0 to 1 |
| `difficulty()` | 1 to 3 |
| `time()` | Seconds |
| `player`, `map` | The player entity and the name of the map |

All of them also work on an entity: `zombie:health()`, `zombie:kill()`.

At the top of the file:

- `include(name)` runs `HungerRedux/scripts/<name>.lua`, for functions that several maps share. Those can't be saved
  as globals either: define functions there, nothing that changes.
- `precache(class or file)` loads the models and sounds of something that is spawned later, so that the game does not
  stop for it.

## Scenes: actors and seats

A `cine_actor` is a model that a script moves and animates: a car, a door handle, a monster that is only there to be
looked at. It has no hull and no mind of its own. In the map or in `spawn` it takes `model`, `angles`, `sequencename`
and the keys below.

| Key | |
| --- | --- |
| `target`, `usable` | With a target it is something to use: it lights up when the player looks at it, and fires the target. It is hidden while `usable(who, false)`, so model it as a copy of the part that lies over the real one. Without a target it is never usable |
| `axles`, `rough` | For `drive`: distance of the axles, so that a car turns and pitches like one, and how much the road shakes it |
| `gauge` | Degrees of the first bone controller for each unit per second: a speedometer |
| `shelter` | `x0 y0 x1 y1 height`: keeps the rain out while the player sits in it |

| Function | |
| --- | --- |
| `anim(who, sequence, { speed = 1, layer = true })` | Plays it and returns how long it takes. `layer` plays it over the current one |
| `part(who, group, number)` | Which choice of a bodygroup is shown: lamps on, lamps off |
| `attach(who, parent, { forward, left, up }, { up, left, roll })` | Goes along with the parent from now on. `attach(who, nil)` lets go |
| `glide(who, place, seconds, turn, arc)` | Moves there, in the parent's space if it has one. `arc` is the height of a jump |
| `face(who, whom, degrees)` | Keeps turning towards someone, that many degrees per second |
| `path(name, { {x, y, z}, ... })` | At the top of the file: a road for `drive` |
| `drive(who, path, speed, acceleration, start)` | Along the path. `start` puts it at that distance |
| `driven(who)`, `wait_driven(who, distance, timeout)` | How far along the path it is |
| `motor(who, file, pitch, pitch at 500 units/s, volume)` | A looped sound that follows the speed. Without a file it stops |
| `silence(who, file)` | Stops a sound |
| `seat(who, { forward, left, up }, { side, up, down })` | The player sits in the actor and can look that many degrees around. `seat()` lets them out |
| `usable(who, yes)` | See `usable` above |
| `lightning()` | A flash in the sky |
| `bolt(from, to, width, seconds)` | A bolt of lightning between two places |
| `go_map(map, name, fire)` | Starts the other map at the entity of that name, without what the player carries. `fire`: names to fire there, separated by spaces |
| `fade_in(seconds, red, green, blue)` | From that color instead of black |

All of it is saved, so a scene continues after loading. The opening ride uses everything here: `tools/scenes/ride.lua`.
How its map, car and sounds are made is in `docs/scenes.md`.

## Finding mistakes

When a script is loaded, the console names every `fire`, `on`, `go`, `wait_for` ... whose name is written out and does not
exist in the map or the script. A mistake while running stops that stage only, and shows its line. A loop without a
`wait` is stopped, too.

With `sv_cheats 1`:

| Command | |
| --- | --- |
| `script_info` | What runs, at which line, what it waits for, and `state` |
| `script_stage <name>` | Starts a stage now |
| `script_run <lua>` | One line, for example `script_run spawn { class = "monster_zombie", at = "grave1" }` |
| `script_restart` | Forgets `state` and starts the script again. The map stays as it is |
| `script_reload` | Only needed for a script that did not exist when the map was loaded |

`python tools/regress.py script` tests the runtime with `tools/regress-script.lua`.
