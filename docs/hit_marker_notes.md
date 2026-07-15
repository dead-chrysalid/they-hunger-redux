# Hit Marker Notes

## Runtime controls

- `hit_markers 0/1` disables or enables hit-marker visuals. Default: `1`.
- `hit_markers_simple 0/1` selects the visual language. Default: `0`.
  - `0`: health-state mode. Red leaves become longer as the target's health falls;
    a yellow marker confirms a killing blow.
  - `1`: simple mode. Body shots use the normal non-lethal red and headshots use the
    normal death-marker yellow. Target health and killing blows do not change the marker.
- `hit_logs 0/1` prints the received health percentage, hit group, and flags for
  troubleshooting. Default: `0`.

Animation and geometry are also exposed as archived client cvars:

- `hit_markers_size 14`: base leaf size in pixels.
- `hit_markers_simple_length 14`: simple-mode leaf length in pixels, independent of
  the health-state marker size.
- `hit_markers_gap 7`: base distance from the crosshair center in pixels.
- `hit_markers_opacity 1.0`: overall opacity multiplier, clamped to `0..1`.
- `hit_markers_start_scale 0.8`: scale when the marker first appears.
- `hit_markers_peak_scale 1.0`: scale reached at the end of the pop phase.
- `hit_markers_end_scale 0.7`: scale reached as the marker disappears.
- `hit_markers_fade_in_time 0.025`: fade-in duration in seconds.
- `hit_markers_pop_time 0.05`: time in seconds to reach peak scale.
- `hit_markers_fade_out_time 0.28`: shrink and fade-out duration in seconds.

`fade_in_time` is limited to `pop_time` during rendering so the marker always reaches
full opacity before fading out. Scale values are safely clamped to `0..4`, time values
to `0..2` seconds, size to `1..128`, and gap to `0..128`.

The two visual controls are archived client cvars, so a player's selection persists.
Simple mode is presentation-only and does not require a different server message.

## Animation

With the defaults, every confirmed hit restarts a 330 ms, frame-rate-independent animation:

1. The marker fades in over 25 ms while popping from 80% toward full size.
2. It reaches 100% scale at 50 ms.
3. It then slides toward the crosshair and shrinks continuously to 70% scale.
4. Opacity eases from 100% to zero over the same 280 ms shrink phase.

Repeated automatic-fire or pellet hits restart the same response with the most recently
received hit classification.

## Data path

The server sends the existing three-byte `HitMarker` message:

1. hit group;
2. remaining target health percentage;
3. flags.

The client owns animation and presentation. Health-state mode selects one of the four
existing colored assets. Simple mode uses `hitmarker_neutral.png`, a tintable neutral
version of the medium marker leaf. Keeping one neutral leaf lets the renderer produce
both red and yellow variants without duplicated simple-mode art.
