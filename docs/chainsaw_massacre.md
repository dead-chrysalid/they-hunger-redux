# Chainsaw Massacre

Retained in polish for user gameplay review; no release or promotion.

Use the existing weapon ability binding with chainsaw equipped, fuel available, full stamina, and no quick item or attack animation in progress. The action runs for 10 seconds from the button press. Reload sequence 6 plays once: its 60 fps animation reaches frame 30 at 0.5 seconds, enabling rage/audio/overlay/resistance. Attacks resume after the 94-frame reload finishes at 1.55 seconds. The reload rev sound starts at frame 26 (26/60 seconds). The four sideways slash attacks repeat automatically with normal fuel costs; fire buttons are ignored. Forward movement is forced only after the rev animation finishes at 1.55 seconds, when automatic swings begin at 294 units/sec (normal 210, sprint 325.5), with mouse steering retained and strafe/back/crouch/jump/use inputs suppressed. Each enemy kill during rage silently grants 10 fuel and 40 health, capped at normal maximums. A lethal final-fuel strike may replenish fuel; otherwise zero fuel cancels rage immediately, including any pending second damage tick.

The server scales all incoming damage by 0.2 before armor while rage is active. Switching (including automatic pickup/empty selection), dropping, sprinting and quick-item use are locked for the whole sequence. The stamina bar displays remaining duration; underwater oxygen retains priority. Normal stamina depletes with the timer, without draining oxygen at activation. Full submersion also immediately cancels Massacre (including its opening animation) and knife stealth; neither can activate underwater. Death/holster cancels the state and stops sound/overlay. Save/load cancels rage rather than restoring unpaired effects or resistance.

Assets in the matching content worktree:
- HungerRedux/sprites/HUD/effects/blood_rage.png: exact supplied image.
- HungerRedux/sound/weapons/chainsaw/chainsaw_massacre.wav: supplied mono PCM, first 9.5 seconds, 25ms fade-in and 500ms fade-out, original pitch.
- HungerRedux/sprites/HUD/abilities/massacre_off.png: user-selected exec-e7c5877a-a72f-4947-92ca-18aa196ff102.png.
- HungerRedux/sprites/HUD/abilities/massacre_on.png: user-selected exec-056b3a57-571c-4be4-9e7c-ebb47128c908.png.

Both icons are 400x400 RGBA, with exactly two pixel values: transparent (0,0,0,0) and white (255,255,255,255). Source designs were generated with the built-in image-generation tool and explicitly selected by the user. Prompts requested a minimal featureless human head for off, and a frontal stitched Leatherface mask for on, solid white on transparent, readable as a HUD icon with no text or gradients. The simplified mask variant was rejected in favor of the user's selected detailed mask.

Validation: unified feature build and content audit passed; all six SDK CTest tests passed, including frame-30 activation, end-time boundaries, countdown, damage multiplier and continuous periodic heartbeat. Pixel/alpha, overlay hash and audio format/duration checks passed. Interactive gameplay verification is left to the user.
