# Trees

A tree of a map made in Blender is an object of the map, like a lamp or a crate: an entity `th_tree`. One can select, move, copy and
remove it in F10. Before December 2026 there were three systems next to each other (trees at old entities, a forest that the renderer
grew along painted walls by itself, a file `<map>.trees.json` with boxes for the trunks). They only remain for the original `.bsp` maps.

| Key | |
| --- | --- |
| `tree` | the kind: `conifer` or `broadleaf` (grown from `seed`), or a model of `rt/data/vegetation/models`: `pinetree`, `see_derewo`, `buzzer_tree`, `s_tree`, `s_tree2`, `hessi_zypresse`, `hil_baum01`, `hil_baum02`, `normal_tree` |
| `tall` | height in units. For a model only what F10 shows as its box |
| `scale` | size of a model |
| `seed` | the shape of a grown one |
| `trunk`, `trunkheight` | half of the width of the box that one bumps into, and its height. Without `trunk`, nobody can get there: then it is no entity in the running game and costs nothing |

Grass still grows by itself, on the textures listed in `vegetation.json`. `info_plants` with `only` = `grass` says which original map's rules are valid.

## Where they come from

- `mapsrc/<map>/trees.json` (private content repository): one line per tree, by area and measured from the origin of the area. `tools/trees.py <map>`
  wrote it once from what the renderer grew. It is the truth now; change it, or the map in F10.
- `tools/blender/kit.py`: `old_trees()` puts them into the map at each build. A tree that stands in a room of another area is left out.
- New places: `tree((x, y, z), 'pinetree', tall=600, trunk=20)`, and `cut_trees(lo, hi)` to make room.
- F10, *trees* in the library: `tools/trees.py --library` makes these entries (`assets/trees`).

## How it works

`mesh_edit.c` reads all `th_tree` of the map, adds what F10 changed, and gives the renderer a list (`RT_PlacedTrees`, one line per tree).
The renderer grows all of them into the geometry that does not move (`GenerateVegetation`, `PlacedTree`). This takes 0.3 seconds in the
finale and about 1.5 in episode3a, so it happens when something is let go, not while it is pulled. `sdk/dlls/tree_colliders.cpp` has the trunk.

`RTGL1_TREES_DUMP=<file>` lets the renderer write down what it grew.

## Open

The painted walls with trees on them (about 1,000 faces `{nm_tree_bkgd`) are still there. They are to become rows of real trees with something
simple and dark behind, closed as before. That belongs to the polish of the maps.
