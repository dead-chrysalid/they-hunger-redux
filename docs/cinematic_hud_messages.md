# Cinematic HUD messages

Screen notifications no longer enter `HistoryResource`, which is reserved for pickup
toasts and the save-zombie feedback. `HudText` and `HUD_PRINTCENTER` now use
`CHudMessage`'s centered title-card renderer.

The renderer preserves `titles.txt` position and timing data while applying semantic
display/large/medium fonts, a translucent centered panel, expanding red rule, quick
type-on reveal, and restrained red/cyan separation during entry and exit. Long credit
blocks automatically use the medium role.

The previous client-generated per-map announcement was removed. Exact worldspawn HUD
messages equal to `They Hunger`, `They Hunger 2`, or `They Hunger 3` are also filtered.
Together these were why every campaign transition displayed episode branding regardless
of authored story/title events; all other `env_message` content still renders normally.
