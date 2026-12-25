# Making maps: how it is going to work

Started 2026-12-25. Neon's words: "i need to be able to select and move/rotate stuff. lets isolate this to just clutter and meshes, i will not be authoring main geometry or move entire maps.
this will allow me to quickly polish your work. … you need a toolset that is the best for you … this should be done at some point as well so you only use one unified tree system … ask the swamp guy for his feedback".

Who does what: a session builds places with a script, Neon moves and turns the small things in F10. Neither may undo the work of the other.

## 1. F10: take hold of everything that is an object (for Neon)

Today only things that were placed in F10 can be moved. What the maps already have can not.

- Click any object of the map (drum, table, lamp, crate, door, fence, `func_*` with a shape, item, corpse, tree): it is selected. Arrows move it, rings turn it, around all three axes. Copy, delete, undo as for things.
  Not: walls, ground, water, sky and triggers. The part `walls` of an area is never taken.
- How: **a list of moves by name** in `map.json`: `"moves": [{"object": "swamp drums", "zone": "they7", "pivot": [x,y,z], "shift": [x,y,z], "turn": [pitch,yaw,roll], "gone": 0}]`, all in units of the
  area. `mesh_map.c` applies it to the node when it reads `world.glb` (`Map_Transform`, for faces, origins, angles, lamps below it), so after a start everything is right whatever kind of object it is.
  While editing, `mesh_edit.c` does the same to what is in memory: faces of the world (and the collision of the area), the model and place of a `func_*`, the place and angles of anything else.
- The loader notes for each node: name, area, faces or model, class, middle and box (`map_layout_t.objects`). The entity gets `_object`, so that the running one is known.
- A click on a wall face finds its object by the face; one on a `func_*` by its model; items, bodies and lamps by their box.
- Things of the library get three angles, too (`turn`, one number is still read).
- Clutter must be **separate objects** in what the scripts write: one drum is one object, not "swamp drums" with 108 faces. The kit does that.

## 2. F10 changes stay when a map is built again

- The names of objects are stable (`area/name`), and each change keeps where the object was when it was taken.
- `mega.py keep <map>` reads `source/map.json` of the folder that Neon plays in and saves it as `mapsrc/<map>/edits.json`. `play`, `worlds.py --play` and `golive.py` do that by themselves before they
  overwrite a folder, and put the edits into the new one.
- An edit whose object is gone or stands more than 8 units elsewhere in the new version is not used but listed, so that nothing silently ends up in a wrong place.

## 3. The kit (for sessions): `tools/kit/`

One library for everybody instead of new helpers in each script (`swamp.py` 33 functions, `start.py` 11, `kit.py` 14; several do the same).

- Shapes with straight edges: wall with openings, floor, stairs, ramp, tunnel, beam, fence, boardwalk, rock face, rock, roof, window, door. Texture runs on around corners, in the right scale, both sides where one sees both.
- Things from the library by name, lamps with their light, entities, triggers, sounds.
- Rules in one place: size of the player, steps, ducking, slopes, how far a jump goes, texture scale, how strong which light is.
- A place has its own file and its own names; it can not disturb another one.

## 4. Quick previews

`preview <map> <place>`: only the areas around the place, without baking, from several cameras: from above as a plan, at eye level along the way of the player, bright and as in the game. Under 20 seconds.

## 5. Checks before Neon sees it

`mega.py check` finds at once: things in walls or in the air, stretched or wrongly scaled textures, faces with one side that one sees from behind, gaps, faces in the same plane, places where the player gets stuck or
that are too steep, lamps without a source, too strong light, names without a target.

## 6. A sketch first

A plan from above with a few lines about the idea and the way of the player. Neon says yes or no before it is built.

## 7. One kind of tree

See section 6 of [map-migration-plan.md](map-migration-plan.md). Every tree an object of the map with a solid trunk, placed by the kit or in F10. The forest edges are grown once by a tool and saved as such trees.

## 8. The window itself, at the end

Neon, 2026-12-25: "can you also organize the map editor window itself in the end, so that i only see what i need and it looks nice". One tool at a time, only the settings of what is selected, rarely used things folded away. Check with pictures.

## State

| Part | |
| --- | --- |
| 1 | done: click, arrows, rings, R, Ctrl+D, Del, put back, undo, several at once, what touches it. Saved by name (`moves`), test `edited_objects` in regress.py. Missing: small things that are part of the walls of the original maps |
| 2 | done: `tools/map_edits.py` keeps what was changed in F10 when a map is built again |
| 3 | done: `tools/blender/kit.py`, guide in [map-kit.md](map-kit.md) |
| 4 | done: `mega.py quick`, `open`, `look` |
| 5 | done: `tools/blender/checks.py`, runs at each build |
| 6 | done: `mega.py plan` draws the floor plan for a sketch |
| 7 | done for the trees: [trees.md](trees.md). The painted walls come with the polish of the maps |
| 8 | done: the library or what is selected, never both. Everything rare is behind *More*. It puts the other windows aside while it is open |
