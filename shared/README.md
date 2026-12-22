# Shared headers

Used by more than one of `engine`, `sdk` and `rtgl1`. A header belongs here
instead of being copied between them.

Only our own code goes in here, under the MIT licence in the root `LICENSE`: the
engine is under the GPL and the game code under Valve's SDK licence, so code
taken from either cannot be shared freely with the other. That is also why the
engine and the game code keep their own versions of the old Half-Life headers.

| Header | Contents |
| --- | --- |
| `skel.h` | The compiled form of `.glb` characters |
