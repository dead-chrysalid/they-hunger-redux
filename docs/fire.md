# Fire and the molotov

Fire burns in places of about 16 to 22 units. Each place burns for the time of its material, sets its neighbours
on fire, and leaves ash that does not burn again. The server decides all of it and saves it with the game; the
renderer only draws what it is told.

## Try it

`work/fire-try/StartGame.cmd` starts the test map with five bottles in the pocket. Take the bottle in the hand, hold
the attack button to light the rag, let go to throw. Holding it longer (up to 0.9 seconds more) throws further.

| Where in `firetest` | What |
|---|---|
| south-west | grass, three zombies, an executioner and a dog |
| north-west | wooden shed with crates; one block in it is protected by a `func_fire_zone` |
| south-east | garage with a puddle of fuel, a trickle leading to it and an exploding barrel |
| north-east | pond |
| walk east past the middle | a thunderstorm; walking back ends it |

Build the folder again after a change: `python tools/fire/try.py play` (needs the four programs built in this folder).

## What burns

**By texture.** `HungerRedux/fire_materials.txt` (in the content repository) is read when a map starts.

```
kind grass  5  1.0  0.08  36  22  0.35  0.7
texture nm_wood*     wood
texture {nm_bed*     cloth
texture nm_wood_wet  none
sound W wood
entity monster_turret none
```

- `kind`: name, seconds one place burns, tries a second to set a neighbour on fire, how much of that is lost with
  each place, height, radius, smoke 0 to 1, scorch 0 to 1. Existing kinds: `fuel grass wood cloth paper hay`.
- `texture`: `*` stands for anything. The last rule that fits wins. `none` never burns.
- `sound`: the letter of a texture in `sound/materials.txt`, for textures without a rule.
- `entity`: a class name; a kind makes it burn, `none` makes it fireproof.

**By object.** Every entity takes the key `flammable`: `1` (burns like its texture, or like wood), a kind, or `none`.
Wooden breakables that stay in flames break after about eleven seconds; explosive ones explode sooner.

**By area.** `func_fire_zone` is an invisible box; everything in it is of the kind in its key `flammable`, or `none`.
Spilled fuel burns there too, but nothing else catches fire from it.

**Puddles and fires.**

| Entity | Keys |
|---|---|
| `env_fuel` | `places`: size (14). Any flame lights it, using it does too |
| `env_fire` | `radius` (0: one flame), `burntime` in seconds (0: for ever), `flammable`: the kind it looks like, spawnflag 1: starts lit although it has a name. Using it switches it |

From code, `sdk/dlls/fire.h`: `Fire_Ignite`, `Fire_Spill`, `Fire_Extinguish`, `Fire_Blast`, `Fire_BurnEntity`,
`Fire_IsBurning`, `Fire_Scorch`, `Fire_CopyScorch`.

## Who burns

Monsters and the player catch fire in flames. The dead (zombies, skeletons, and the new `.glb` enemies fatty,
executioner and dog) walk at five eighths of their speed, come for the player if they see them, and strike as hard and
as fast as ever. The living, people and animals, panic and run. Both burn for ten seconds and turn black; the
scorch stays on the corpse and on severed limbs, for `.mdl` and `.glb` models. The player burns two seconds more after
leaving the flames; water ends it at once. Rain slows the spreading, and puts out what lies under the open sky
within a few seconds. Fire in water does not exist.
A burning monster does not set the player on fire with its blows: they already hurt, and nothing warns of it. The
grass it walks over burns, though.

## Settings

On the server (not saved in a file):

| Setting | Default | |
|---|---|---|
| `sv_fire` | 1 | 0: nothing burns |
| `sv_fire_cells` | 192 | places burning at the same time |
| `sv_fire_spread`, `sv_fire_time` | 1 | factors for spreading and burning |
| `sv_fire_damage` | 10 | a second, standing in flames |
| `sv_fire_player_time` | 2 | seconds the player goes on burning |
| `sv_fire_monster_time`, `sv_fire_monster_damage` | 10, 11 | seconds, damage a second |
| `sv_fire_panic` | 1 | 0: the living burn and fight on, too |
| `sv_fire_undead_speed` | 0.625 | how fast the burning dead walk, 0.25 to 1; steps of 1/16 so that their feet do not slide |
| `sv_fire_rain` | -1 | -1: rain of the weather, 0 to 1: fixed |

In the picture: `rt_fire` (0: no flames, still light), `rt_fire_bright` 1.6, `rt_fire_size`, `rt_fire_smoke`,
`rt_fire_steps` 56, `rt_fire_detail`, `rt_fire_haze`, `rt_fire_embers`, `rt_fire_ember_size`, `rt_fire_ember_bright`,
`rt_fire_light`, `rt_fire_lights` 6, `rt_fire_flicker`, and the colors `rt_fire_hot`, `rt_fire_mid`, `rt_fire_cool`
("red green blue"). These are kept in `rt.cfg`. Sound: `cl_fire_volume`.
The liquid in the bottle: `r_liquid_fill` 0.76, `r_liquid_speed`, `r_liquid_damping`, `r_liquid_strength`.

## Testing

With `sv_cheats 1`: `fire_test ignite|spill|fuel|out x y z [size]`, `fire_test here [n]`,
`fire_test burn <class name>`, `fire_test status`.
`python tools/fire/try.py test LABEL FILE [WIDTH HEIGHT] [--config]` runs a file with console lines in a hidden window.

## Cost

3440x1440, RX 9070 XT, FSR as in the player's settings, difference between `rt_fire 1` and `0`, three measurements each:

| View | Flames, smoke and sparks |
|---|---|
| puddle of a molotov, 240 units away | 0.17 ms |
| the same, 100 units away | 0.29 ms |
| burning meadow, up to 192 places | 1.1 to 1.3 ms |

The light sources and the marks on the ground are not in these numbers, they are there in both cases.

## How it works

`sdk/dlls/fire.cpp` holds the places and sends changes; `sdk/cl_dll/fire_fx.cpp` smooths them, plays the sounds and
calls `Fire_Frame` in `ref_gl` (`shared/fire_fx.h`). `engine/ref/gl/gl_fire.c` makes flames of places and of the
hitboxes of burning models, joins them into a few lights and lays the marks on the ground. RayTracedGL1 draws them in
`FirePass.cpp`: `CmFireField.comp` writes the smooth shape of the flames into a 3D texture, `CmFireMarch.comp` goes
through it at half resolution and cuts tongues out of it with rising noise, `CmFireComposite.comp` puts it over the
picture, `CmFireEmbers.comp` adds the sparks. Scorch on models is in `HitInfo.inl` (`applyScorch`).

The bottle is made by `tools/viewmodels/molotov.py`, sounds and pictures by `tools/fire/make_sounds.py` and
`make_textures.py`, the test map by `tools/fire/room.py`. `gl_liquid.c` cuts the liquid of the model off at a plane
that swings like a pendulum and always keeps the same volume.
