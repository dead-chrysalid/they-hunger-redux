# Briefs for the agents that join a mega map

Common to all: work in `work/mesh-maps-src`, set `MEGA_CODE` to that folder. Read `docs/mega-maps.md` and the rules in
`docs/map-migration-plan.md`; look at the finished `mapsrc/valley` and `mapsrc/finale` (`notes.md`). Change only files in
`repos/content/.workspace/mapsrc/<name>/` and what `mega.py` makes. Commit nothing, build no game code, change no shared tool or
document: report what is wrong with them. Temporary files in an own folder in the scratchpad. Never start more than one `mega.py`
command with windows at a time beside `check`; three windows are shared by everybody. Keep `notes.md` in the map's folder up to
date after every step (decided, open, next), so that somebody else can go on. Straight, pointed Half-Life shapes. Everything as in the original;
add only what connects. Finished: `check` says ALL GOOD or every line is explained, `pairs` looked at for each area, walks through every
crossing in both directions the original allows, at least one with enemies, the big scenes at least started, `play` made and started once.

| Map | Layout (is there) | Special |
| --- | --- | --- |
| `episode1` | `they2` to `they14` | The valley (`they2` to `they5`) is finished: keep its walls, cuts and walks. `extra.py` is a copy of the valley's and does not run yet: that project had hand-made names (`they2 lake`), here it is `water of they2`, and the numbers behind names (`func_water.001`) can differ. Find these objects by place, compare with the valley's `facts.json`. All other crossings line up. `they14` to `they15` leaves the map (cutscene) |
| `episode2` | `they16` to `they29` | Hardest. `they19`-`they20`: road exact, the water way is 672 longer. `they23` 4 units off. In each other without being neighbours: 18/29, 20/25, 20/26, 23/24, 27/29: pull apart along a corridor. Look first whether 23/24 are the same rooms |
| `episode3a` | `they30a` to `they41` | Two ways between 30a/31, 32/33. Small overlap 30a/41. Leaves the map to `they30` and `they42` |
| `episode3b` | `they43` to `they47` | All line up. Leaves the map to `they42` and `they48` |
