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
| `engine/skel.h` | The compiled format, shared with the game code (keep the SDK copy identical) |
| `common/skel_pose.c` | Samples clips: step, linear and cubic keys, blend grids, controllers |
| `ref/gl/gl_skel.c` | Client playback: cross-fades, overlay layers, springs |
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

## Making a file

glTF rules apply: metres, +Y up, facing +Z. The loader converts to game units
(1 unit = 1 inch, +X forward, +Z up). Textures are embedded PNGs. A texture is
known to the renderer as `#<model>/<material>.png`.

Limits: 128 joints and `MAXSTUDIOVERTS` vertices for each bodygroup model. A
file over a limit is refused with a console error that names the problem.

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

### Animations

Each glTF animation is one sequence with the same name. Its `extras`:

| Key | Default | Meaning |
| --- | --- | --- |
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

These are in `extras.hunger_model` of the scene. Positions are in game units
and refer to joints by name.

| Key | Contents |
| --- | --- |
| `eye`, `hull`, `bounds` | Eye position, movement hull, visible bounds |
| `hitboxes` | `joint`, `group` (hitgroup), `min`, `max` |
| `attachments` | `name`, `joint`, `position` |
| `controllers` | `name`, `joint`, `axis`, `start`, `end` (degrees); the game drives them with `SetBoneController` |
| `masks` | `{"upper": ["spine"]}`: a joint brings everything below it |
| `springs` | `joint`, `stiffness`, `damping`, `gravity`, `limit` (degrees), `length` or `tip` |
| `bodygroups` | `name` and `models`: mesh names, or `null` for an empty choice |
| `gore` | `parts_model` and `parts`, see the SDK's `docs/dismemberment.md` |

A file without these settings still loads as a plain animated model.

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
