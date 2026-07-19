#pragma once

// The model path is also the client-side bullet identifier. Unlike the custom
// entity user fields, modelindex and angles are present in the stock entity
// delta, so trails do not require an engine protocol change.
#define BALLISTIC_BULLET_SPRITE "sprites/dot.spr"
#define BALLISTIC_TRAIL_SPRITE "sprites/laserbeam.spr"

#define BALLISTIC_COLOR_R 255
#define BALLISTIC_COLOR_G 220
#define BALLISTIC_COLOR_B 32
