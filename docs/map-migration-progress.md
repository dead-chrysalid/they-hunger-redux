# Progress of the map migration

For whoever goes on: read [the plan](map-migration-plan.md), then this. Newest state on top. Neon said "start" on 2026-12-24 at 02:00.

| Step | State |
| --- | --- |
| 1 Valley (`they2` to `they5`) into the live game | in work |
| 2 General joining tools, object limit | open |
| 3 Bug reports with `T` | open |
| 4 Trial: E (`they48` to `they53`) | open |
| 5 A, B, C, D | open |
| 6 Single maps | open |
| 7 Speed, loading in parts, whole game tested | open |
| Asset browser | open |
| After the migration, in the order of the plan | open |

## Where things are

- Projects and their scripts: private content repository, `.workspace/mapsrc` (`valley-channel.blend`, `join/`).
- Try-out copy of the valley: `work/valley-try`. Live game: `work/editor`, its code is on the branch `editor` and belongs to the editor session.
- Code of this work: branch `ride`, worktree `work/mesh-maps-src`. `info_current` (the current of the dive) is there and not deployed yet.
- Backup: `python tools/backup.py E:/TheyHungerRedux-backup`.

## Log

- 2026-12-24 02:00 Started. Corridor corner of `they5` above the tunnel angled in `join/polish2.py`, `tools/map_overlap.py` written.

## Questions for Neon

None yet.
