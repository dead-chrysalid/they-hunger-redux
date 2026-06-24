# HUD Image Sprite API

This note is for client-DLL work.

## Requirements

- Rebuild the client DLL against the current engine headers.
- `CLDLL_INTERFACE_VERSION` is `10`.

## Supported Loads

For non-map HUD/client sprites, `SPR_Load` can now load:

- `bmp`
- `tga`
- `png`
- `dds`
- `lmp`

Example:

```c
HSPRITE h = gEngfuncs.pfnSPR_Load( "sprites/HUD/cross.tga" );
```

## Main Draw Function

Use this for migrated HUD images:

```c
void pfnSPR_DrawTrans(
	HSPRITE hPic,
	int frame,
	int x,
	int y,
	int width,
	int height,
	const wrect_t *prc,
	int flags,
	int r,
	int g,
	int b,
	int a );
```

## Parameters

- `hPic`: sprite handle returned by `pfnSPR_Load`
- `frame`: sprite frame, usually `0` for image-backed HUD sprites
- `x`, `y`: HUD position
- `width`, `height`: draw size
- `prc`: optional source sub-rect, use `NULL` for the whole image
- `flags`: rotation/mirroring flags
- `r`, `g`, `b`, `a`: tint and opacity

## Size Rules

- `width <= 0` or `height <= 0` means use the sprite's native size.
- HUD screen scaling still applies after this.

## Flags

```c
HUDSPR_ROT_0
HUDSPR_ROT_90
HUDSPR_ROT_180
HUDSPR_ROT_270
HUDSPR_FLIP_X
HUDSPR_FLIP_Y
```

Notes:

- Rotation is clockwise.
- Flags can be combined with `|`.

## Examples

Basic draw:

```c
gEngfuncs.pfnSPR_DrawTrans( h, 0, 32, 32, 0, 0, NULL, 0, 255, 255, 255, 255 );
```

Tinted and semi-transparent:

```c
gEngfuncs.pfnSPR_DrawTrans( h, 0, 32, 32, 0, 0, NULL, 0, 255, 64, 64, 128 );
```

Scaled:

```c
gEngfuncs.pfnSPR_DrawTrans( h, 0, 32, 32, 64, 64, NULL, 0, 255, 255, 255, 255 );
```

Rotated:

```c
gEngfuncs.pfnSPR_DrawTrans( h, 0, 32, 32, 0, 0, NULL, HUDSPR_ROT_90, 255, 255, 255, 255 );
```

Mirrored:

```c
gEngfuncs.pfnSPR_DrawTrans( h, 0, 32, 32, 0, 0, NULL, HUDSPR_FLIP_X, 255, 255, 255, 255 );
```

Rotated and mirrored:

```c
gEngfuncs.pfnSPR_DrawTrans( h, 0, 32, 32, 0, 0, NULL, HUDSPR_ROT_90 | HUDSPR_FLIP_X, 255, 255, 255, 255 );
```

Sub-rect:

```c
wrect_t rc = { 0, 0, 32, 32 };
gEngfuncs.pfnSPR_DrawTrans( h, 0, 32, 32, 0, 0, &rc, 0, 255, 255, 255, 255 );
```

## Useful Helpers

Query loaded size:

```c
int w = gEngfuncs.pfnSPR_Width( h, 0 );
int hgt = gEngfuncs.pfnSPR_Height( h, 0 );
```

Get sprite model for custom rendering:

```c
model_s *mdl = (model_s *)gEngfuncs.GetSpritePointer( h );
```

## Notes

- `pfnSPR_DrawTrans` is the preferred draw path for migrated HUD images.
- It replaces the old split between `SPR_Draw`, `SPR_DrawHoles`, and `SPR_DrawAdditive` for normal image-backed HUD rendering.
- Transparency comes from the source image alpha channel. Black RGB pixels are not transparent by themselves.
- This path is only used when the client loads a real image path through `SPR_Load`. Old `hud.txt` atlas names do not automatically use it.


## `hud.json` Manifest Format

The preferred manifest format is now an object.

Shared HUD assets can be top-level keys:

```json
{
  "cross": {
    "path": "sprites/HUD/cross.tga",
    "logical_width": 32,
    "logical_height": 32,
    "preserve_color": true
  }
}
```

Weapon HUD assets live under a nested `weapons` object:

```json
{
  "weapons": {
    "weapon_einar1": {
      "icon": {
        "path": "sprites/HUD/einar1_icon.png",
        "preserve_color": true
      },
      "zoom": {
        "path": "sprites/HUD/einar1_zoom.png"
      }
    }
  }
}
```

Supported weapon asset names:

- `icon`
- `crosshair`
- `autoaim`
- `zoom`
- `zoom_autoaim`
- `weapon`
- `weapon_s`
- `ammo`
- `ammo2`

Fields inside each asset object:

- `path`: file loaded through `SPR_Load`
- `logical_width`, `logical_height`: optional default HUD-space size for widgets that want legacy-style layout sizing
- `preserve_color`: when `true`, shared HUD helpers draw with white tint so the source image colors stay unchanged

Legacy compatibility:

- old flat array manifests are still accepted
- flat ids such as `weapon/weapon_einar1/icon` are still accepted if present
- nested `weapons` entries are now the preferred format

What is no longer in the manifest:

- no `draw_mode`
- no per-entry opacity
- no per-entry transform settings

Opacity, tint, cropping, and final draw size should be controlled by widget code through `pfnSPR_DrawTrans`.

## Notes

- This path is for HUD/client image assets, not map sprites.
- Source transparency must exist in the image itself.
- `pfnSPR_DrawTrans` is the default endpoint for migrated HUD images going forward.
