# HUD Image Sprite Quickstart

This note covers the new HUD image path from the client side.

## Supported Files

For ordinary client/HUD sprite loads, the engine now accepts:

- `bmp`
- `tga`
- `png`
- `dds`
- `lmp`

Example:

```c
HSPRITE cross = gEngfuncs.pfnSPR_Load( "sprites/HUD/cross.tga" );
```

The loaded image is exposed to the client as an `HSPRITE`.

## Preferred Draw API

Use the new endpoint for migrated HUD image assets:

```c
void pfnSPR_DrawTrans(
	HSPRITE hPic,
	int frame,
	int x,
	int y,
	int width,
	int height,
	const wrect_t *prc,
	int r,
	int g,
	int b,
	int a );
```

Client usage:

```c
gEngfuncs.pfnSPR_DrawTrans( cross, 0, 32, 32, 0, 0, NULL, 255, 255, 255, 255 );
```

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

## Parameters

- `hPic`: sprite handle returned by `SPR_Load`
- `frame`: sprite frame, usually `0` for image-backed HUD assets
- `x`, `y`: screen position
- `width`, `height`: output size
- `prc`: source sub-rect, or `NULL` for the whole image
- `r`, `g`, `b`, `a`: final tint and opacity

Size rule:

- pass `0, 0` to use the source image size
- pass explicit `width, height` to scale during draw

## Basic Examples

Solid:

```c
gEngfuncs.pfnSPR_DrawTrans( cross, 0, 32, 32, 0, 0, NULL, 255, 255, 255, 255 );
```

Tinted:

```c
gEngfuncs.pfnSPR_DrawTrans( cross, 0, 32, 32, 0, 0, NULL, 255, 64, 64, 255 );
```

Half opacity:

```c
gEngfuncs.pfnSPR_DrawTrans( cross, 0, 32, 32, 0, 0, NULL, 255, 255, 255, 128 );
```

Scaled:

```c
gEngfuncs.pfnSPR_DrawTrans( cross, 0, 32, 32, 64, 64, NULL, 255, 255, 255, 255 );
```

Cropped:

```c
wrect_t rc = { 0, 0, 32, 32 };
gEngfuncs.pfnSPR_DrawTrans( cross, 0, 32, 32, 32, 32, &rc, 255, 255, 255, 255 );
```

## Notes

- This path is for HUD/client image assets, not map sprites.
- Source transparency must exist in the image itself.
- `pfnSPR_DrawTrans` is the default endpoint for migrated HUD images going forward.
