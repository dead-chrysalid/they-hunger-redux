# Movement stamina and feedback

## Rules

- Sprint acceleration, viewmodel posture, bob, spread, and sprint-entry audio require
  `IN_RUN`, `IN_FORWARD`, and positive forward movement. Forward plus strafe remains valid.
- Ground jumps spend up to `sv_stamina_jump_cost` (default `200`). Any positive stamina
  permits one last jump and is consumed in full; prediction blocks only at zero. Takeoff
  uses a stronger two-degree camera kick, followed by the existing weighted landing nod.
- Leaving an active sprint starts `sv_stamina_sprint_cooldown` (default `0.35` seconds).
  The shared movement flag prevents speed, sprint bob, posture, and entry audio from
  restarting until the cooldown expires.
- Full submersion turns stamina into oxygen. The default
  `sv_stamina_underwater_seconds 12` matches Half-Life's original full-lung duration.
  Drowning begins at zero and retains the original escalating once-per-second damage and
  surface recovery behavior.
- The stamina HUD stays visible underwater, changes to blue, and labels the shared meter
  `O2`.

## Movement sound sources

The shipped files are mono, 16-bit, 22050 Hz PCM derivatives of CC0 sources from
OpenGameArt:

- `movement_jump.wav` and `movement_land.wav`: "Jump Landing" by Macro / Dan Knoflicek
  - https://opengameart.org/content/jump-landing
- `movement_sprint.wav`: "Air whoosh" by pyranostudios
  - https://opengameart.org/content/air-whoosh

The derivatives were trimmed, downmixed, resampled, normalized, and faded for short
GoldSrc movement cues. CC0 does not require attribution; the provenance is retained here
for maintainers.
