# Skeletal models (.glb)

New characters use glTF 2.0 binary files. Studio `.mdl` files are the legacy
format: they load and play exactly as before, but nothing new should be made
for them.

Set `pev->model` to a `.glb` like any other model. Entities, events, hitboxes,
bodygroups, ragdolls and dismemberment work the same way for both formats.

## How it works

| File | Job |
| --- | --- |
| `engine/common/mod_skel.c` | Compiles a `.glb` when it loads |
| `shared/skel.h` | The compiled format, shared with the game code |
| `common/skel_pose.c` | Samples clips: step, linear and cubic keys, blend grids, controllers |
| `ref/gl/gl_skel.c` | Client playback: cross-fades, overlay layers, springs |
| `ref/gl/gl_skel_debug.c` | `r_skel_debug`: joints and hitboxes over the picture |
| `ref/gl/gl_studio.c` | `R_StudioSamplePose` picks the sampler; the rest of the renderer is shared |

The compiled block begins with a normal `studiohdr_t`. Code that only reads
studio structures therefore needs no changes. What studio models cannot express
follows in a `skel_header_t`; `Skel_FromStudio( hdr )` returns it, or `NULL` for
a legacy model. The studio animation data in the block is empty, so use the
functions in `skel_pose.h` to sample a pose.

Compared with studio animation:

| | `.mdl` | `.glb` |
| --- | --- | --- |
| Skinning | One bone per vertex | Four weighted joints |
| Normals | Rebuilt by the renderer | Authored |
| Rotation | Euler angles at a fixed frame rate | Quaternion keys at any time |
| Sequence change | Linear fade of the old pose | Inertialised: keeps the old motion's speed |
| Layers | Player gait only | Any sequence, masked or additive |
| Secondary motion | None | Damped springs |

Sequences, activities, weights, events, ground speed, two-axis blending,
controllers, attachments, hitboxes, skins and bodygroups exist in both.

## From Blender into the game

1. Model in metres, facing -Y (Blender's front). Export as glTF Binary with the
   default options, into `HungerRedux/models/...`.
2. Load any map with `sv_cheats 1` and type `mob_view <model>`. It stands in
   front of you and plays its animations in turn. `mob_view <model> <animation>`
   repeats one.
3. Type `skel_new models/.../name.glb`. It writes `name.anim.json` beside the
   model, with hitboxes and what it can guess from the animation names.
4. Edit that file or export again. The game loads the change by itself, about a
   second after you save.

| Command | Does |
| --- | --- |
| `mob_view <model> [animation]` | Shows a model. Shots report the body part, events report themselves. `mob_anim`, `mob_layer`, `mob_remove` work on it |
| `r_skel_debug <sum>` | 1 joints, 2 hitboxes, 4 attachments, 8 names; 3 is joints and hitboxes |
| `skel_info <file> [joints]` | Checks a file and lists its size, materials, animations and joints. Works in the console without a map |
| `skel_new <file>` | Writes the first settings file, never over an existing one |
| `skel_reload [part of the name]` | Loads again at once |
| `skel_watch 0` | Stops looking for changed files |

A file with mistakes is not loaded: the console names the file and the line and
the game keeps the version it has. Misspelt settings are reported too.

Reloading replaces the model for everything that uses it. An entity keeps its
animation if one of that name still exists. It keeps the hull it was spawned
with, and a sound that a new event plays has to be precached: spawn it again or
restart the map for those.

The loader accepts what plain exports usually contain:

- An armature or skeleton in other units (Mixamo's centimetres under a scale of
  0.01). Only even scales: apply a stretched or mirrored one with Ctrl+A.
- Objects hung on a bone instead of weighted to it.
- PNG and JPEG images; a material without an image becomes its plain color.
- Animations that begin late (Blender counts from frame 1): the start is cut off.
  Times of events count from the first key.

glTF rules apply: metres, +Y up, facing +Z. The loader converts to game units
(1 unit = 1 inch, +X forward, +Z up). A texture is known to the renderer as
`#<model>/<material>.png` or `.jpg`.

Limits: 128 joints and `MAXSTUDIOVERTS` vertices for each bodygroup model. A
larger model without bodygroups is split by mesh. A file over a limit is refused
with a console error that names the problem. Sizes of joints and shape keys are
not animated.

Very low-poly surfaces show dark, triangle-shaped patches under ray traced
light, because whole faces turn away from a lamp that their smooth normals
face. Give round shapes enough triangles (`meshops.subdivide` does this).

### Wounds

The renderer pushes the surface inward around a wound. The optional vertex
attribute `_SINK` (three floats, glTF axes) says which way and at most how far,
in metres. Vertices that share a position must share it, also across
meshes, or the surface tears open. Make it short where the mesh is thin, such
as sleeves and collars, or the wound comes out on the other side. Without the
attribute the normal is used, which opens gaps along hard edges.

### The settings file

`name.anim.json` lies beside `name.glb` and is optional. It holds the model
settings below, and the settings of each animation under its name:

```json
{
	"scale": 1.1,
	"turn": 90,
	"offset": [0, 0, 1],
	"animations_from": ["biped.glb"],
	"hitboxes": [{"joint": "head", "group": 1, "min": [-5, -5, 0], "max": [6, 5, 12]}],
	"animations": {
		"Walk": {"activity": "ACT_WALK", "loop": true, "in_place": true},
		"Armature|mixamo.com|Layer0": {"name": "idle", "activity": "ACT_IDLE", "loop": true}
	}
}
```

The same settings may be inside the `.glb` as `extras`, which is what
`tools/mobs` writes. Where both have one, the settings file wins.

### Shared animations

`animations_from` lists files to borrow animations from: a bare name is in the
same folder, others are paths like `models/characters/biped.glb`. Joints are
matched by name, without regard to a prefix such as `mixamorig:`. A skeleton
with other proportions keeps its own bones. The rotations are taken as they are,
so both skeletons need the same rest pose and bone directions.

A borrowed file's own settings file describes its animations for everybody. The
model's settings can change them, and its own animation of the same name wins.

### Animations

Each glTF animation is one sequence with the same name. Its settings:

| Key | Default | Meaning |
| --- | --- | --- |
| `name` | as exported | Another name for it |
| `skip` | false | Leaves it out |
| `in_place` | false | Takes the forward motion out, because the game moves the entity, and uses it as `speed` |
| `activity`, `weight` | none, 1 | `"ACT_WALK"` and its chance among sequences with the same activity |
| `loop` | false | Repeats |
| `speed` | 0 | Ground speed in units per second |
| `duration`, `fps` | last key, 30 | Length in seconds; `fps` only sets how finely game code counts frames |
| `fade_in` | 0.2 | Seconds to take over from the previous sequence |
| `fade_out` | 0.2 | Seconds for a layer to leave |
| `snap` | false | Starts without a fade |
| `events` | none | `[{"time": 0.4, "event": 1, "options": ""}]` |
| `mask` | first mask | Joints it moves when played as a layer |
| `additive` | false | As a layer, adds its difference to the bind pose |
| `blend` | none | See below |

`blend` mixes clips with the entity's `blending[]` values:

```json
{"clips": ["fly_bank_left", "fly", "fly_bank_right"], "start": -30, "end": 30, "param": 0}
```

`param` picks `blending[0]` or `blending[1]`. A nested list is a grid of rows
and columns; `start` and `end` are then `[column, row]` pairs.

### Model settings

In the settings file, or in `extras.hunger_model` of the scene. Positions are
in game units and refer to joints by name.

| Key | Contents |
| --- | --- |
| `scale`, `turn`, `offset` | Corrects size, direction (degrees) and place without exporting again. Positions in joint space are not scaled along |
| `animations_from` | See above |
| `eye`, `hull`, `bounds` | Eye position, movement hull, visible bounds |
| `hitboxes` | `joint`, `group` (hitgroup), `min`, `max` |
| `attachments` | `name`, `joint`, `position` |
| `controllers` | `name`, `joint`, `axis`, `start`, `end` (degrees); the game drives them with `SetBoneController` |
| `masks` | `{"upper": ["spine"]}`: a joint brings everything below it |
| `springs` | `joint`, `stiffness`, `damping`, `gravity`, `limit` (degrees), `length` or `tip` |
| `bodygroups` | `name` and `models`: mesh names, or `null` for an empty choice |
| `lights` | Lamps on the model: `joint`, `position`, `direction`, `color`, `intensity` (as `_light` in maps), `inner` and `outer` (degrees, without them it shines all around), `radius`, `bodygroup` and `choice` (only lit while that choice is shown), up to 16 |
| `gore` | `parts_model` and `parts`, see the SDK's `docs/dismemberment.md` |

A file without these settings still loads as a plain animated model. Its
hitboxes are fitted to the vertices of each joint, and the hit body part is
guessed from names such as `head`, `spine`, `arm.L` or `RightLeg`.

## Layers

Game code calls `PlayLayer( sequence )` and `ClearLayer()` on a
`CBaseAnimating`. The layer plays over the base sequence, on the joints of its
mask, and ends by itself unless it loops. The enemies use it to flinch without
stopping.

It travels in two existing entity fields, so the network protocol and the DLL
interface versions are unchanged: `gaitsequence` (sequence + 1) and `fuser2`
(start time, modulo 1024 seconds). Both must be listed for `entity_state_t` in
`delta.lst`. Layers are visual only: they fire no events and do not move
hitboxes.

## Tools

`tools/mobs` in the orchestration repository builds the enemy models; its
README explains the workflow.
