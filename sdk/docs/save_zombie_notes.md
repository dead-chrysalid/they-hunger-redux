# Save zombie HUD animation

The engine's successful-save `GAMESAVED` HUD message remains the authoritative
trigger for manual, quick, and automatic saves. `HistoryResource::AddHudText`
intercepts the save message before it can enter the HUD v6 toast queue and
restarts a dedicated 15-frame animation in the lower-right corner.

The animation displays each supplied frame once across `hud_save_zombie_duration`
and fades during the final `hud_save_zombie_fade_out` seconds. F9 also exposes
enable, right/bottom offsets, size, and opacity. Repeated save events restart the
animation from frame one.
