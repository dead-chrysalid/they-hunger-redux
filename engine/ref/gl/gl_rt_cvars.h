// Renderer cvars of ref_gl, defined once.
//
// RT_CVAR( name, default, description )
// RT_CVAR_UI( name, default, description, category, label, type, minimum, maximum, step, format )
//   type: BOOL, INT, FLOAT or VEC3 ("r g b" string). Entries with UI metadata appear in the
//   developer mode windows by category: "Rendering / *" in Rendering, "Volumetrics" (the look: now set by the map's weather, rt/data/weather.json; not shown),
//   "Look / *" in Look, anything else in Game tuning.
//
// Users: gl_local.h (rt_cvars_t), gl_opengl.c (registration), gl_context.c (developer mode).
// Names starting with "_" are not archived.

#define RT_CVAR_LIST( RT_CVAR, RT_CVAR_UI ) \
	RT_CVAR( rt_classic, "0", "enable classic lightmapped renderer" ) \
	RT_CVAR( rt_classic_white, "3.0", "white point for classic renderer" ) \
	RT_CVAR( rt_vsync, "1", "vertical synchronization to prevent tearing" ) \
	RT_CVAR( rt_renderscale, "0", "[20, 100] resolution scale" ) \
	RT_CVAR( rt_upscale_dlss, "0", "0 - off, 1 - quality, 2 - balanced, 3 - perf, 4 - ultra perf, 5 - DLSS with rt_renderscale" ) \
	RT_CVAR( rt_upscale_fsr2, "2", "AMD FSR (4 if supported, else 3/2): 0 - off, 1 - quality, 2 - balanced, 3 - perf, 4 - ultra perf, 5 - native AA / rt_renderscale" ) \
	RT_CVAR( rt_framegen, "0", "AMD FSR frame generation (needs FSR upscaling or native AA; takes effect on the next frame)" ) \
	RT_CVAR( rt_denoiser, "1", "0 - SVGF, 1 - NVIDIA NRD ReLAX" ) \
	RT_CVAR( rt_sharpen, "0", "image sharpening" ) \
	RT_CVAR_UI( rt_sharpen_intensity, "0.5", "upscaler / CAS sharpening strength (0 - off, 1 - max)", "Rendering / Upscaling", "Sharpness", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_shadowrays, "2", "max depth of shadow ray casts", "Rendering / Lighting", "Shadow ray depth", INT, 0.0f, 8.0f, 0.05f, NULL ) \
	RT_CVAR_UI( rt_indir2bounces, "1", "2 bounces for indirect", "Rendering / Lighting", "Second indirect bounce", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_retro, "1", "path traced, albedo-only look: sharp texels, PBR maps only on glass/mirrors/water", "Rendering / Retro", "Retro look (albedo-only, sharp texels)", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_retro_texel_light, "0", "with rt_retro: shade at texel centers (lighting in texel-sized steps)", "Rendering / Retro", "Texel-snapped lighting", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_retro_roughness, "0.68", "with rt_retro: roughness of surfaces without kept PBR maps", "Rendering / Retro", "Roughness", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_light_direct_mult, "1", "look dev: direct diffuse multiplier (NRD path)", "Rendering / Lighting", "Direct diffuse multiplier", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_light_indirect_mult, "1", "look dev: indirect diffuse multiplier (NRD path)", "Rendering / Lighting", "Indirect diffuse multiplier", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_retro_texel_normal, "4", "with rt_retro: pixel relief strength from texture brightness, 0 disables", "Rendering / Retro", "Texel relief strength", FLOAT, 0.0f, 16.0f, 0.05f, "%.2f" ) \
	RT_CVAR_UI( rt_retro_texel_shade, "0.3", "with rt_retro: darken sloped texel borders in the albedo (noise-free relief)", "Rendering / Retro", "Texel border shading", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_ao, "1", "stylized contact occlusion strength, 0 disables", "Rendering / Ambient occlusion", "Strength", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_ao_radius, "10", "contact occlusion distance (units)", "Rendering / Ambient occlusion", "Radius", FLOAT, 1.0f, 128.0f, 0.25f, "%.1f u" ) \
	RT_CVAR_UI( rt_light_poly_spot, "2", "how much polygonal (texture) lights act like spotlights", "Rendering / Lighting", "Texture lights spot factor", FLOAT, 0.0f, 8.0f, 0.05f, "%.2f" ) \
	RT_CVAR( rt_debug_show, "0", "debug view bits: 32 direct only, 128 indirect only, 512 white albedo, 1024 normals" ) \
	RT_CVAR_UI( rt_hybrid, "0", "hybrid lighting: deterministic shadowed direct light + lightmap / flat indirect, no denoiser", "Rendering / Hybrid lighting", "Enable", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_hybrid_lights, "4", "hybrid: strongest lights per pixel that get a shadow ray (0-8)", "Rendering / Hybrid lighting", "Shadowed lights per pixel", FLOAT, 0.0f, 8.0f, 1.0f, "%.0f" ) \
	RT_CVAR_UI( rt_hybrid_light_share, "0.03", "hybrid: a light gets its own shadow ray only above this share of the pixel's light", "Rendering / Hybrid lighting", "Min light share for a shadow ray", FLOAT, 0.0f, 0.5f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_hybrid_quarter_rays, "1", "hybrid: shadow / AO rays for one pixel of each 2x2 block per frame", "Rendering / Hybrid lighting", "Quarter-rate shadow rays", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_hybrid_baked_shadows, "1", "hybrid: use baked static shadow maps for static point / spot lights", "Rendering / Hybrid lighting", "Baked static shadow maps", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_draw_distance, "8000", "beyond this distance (units) only the map is drawn: no monsters, items, corpses, effects. Large things are seen from farther away. 0 = no limit", "Rendering / Distance", "Draw distance", FLOAT, 0.0f, 32000.0f, 100.0f, "%.0f u" ) \
	RT_CVAR_UI( rt_light_distance, "12000", "lamps of the map fade out from this distance (units) to half as much more; needs a baked lightmap, which stays as it is. 0 = no limit", "Rendering / Distance", "Lamp distance", FLOAT, 0.0f, 48000.0f, 100.0f, "%.0f u" ) \
	RT_CVAR( rt_cull_distant_studio, "1", "skip skinning and dynamic RT upload for studio models far outside 360-degree Fat-PVS" ) \
	RT_CVAR_UI( rt_hybrid_fill, "1", "hybrid: the untraced lights, shadowed by the traced lights' average visibility, times this", "Rendering / Hybrid lighting", "Untraced lights", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_hybrid_shadow_samples, "1", "hybrid: shadow rays per traced light, to different points of the light (soft shadows, 1-4)", "Rendering / Hybrid lighting", "Shadow samples per light", FLOAT, 1.0f, 4.0f, 1.0f, "%.0f" ) \
	RT_CVAR_UI( rt_hybrid_temporal, "8", "hybrid: frames the shadow / AO patterns are accumulated over (0 - fixed patterns)", "Rendering / Hybrid lighting", "Temporal frames", INT, 0.0f, 32.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_hybrid_light_size, "1", "hybrid: light size multiplier for soft shadows (penumbra width)", "Rendering / Hybrid lighting", "Light size (softness)", FLOAT, 0.0f, 8.0f, 0.05f, "%.2f" ) \
	RT_CVAR_UI( rt_grass_wind, "3", "grass wind: tip sway in units per 14 units of blade height, 0 = still", "Rendering / Vegetation", "Grass wind strength", FLOAT, 0.0f, 12.0f, 0.1f, "%.1f" ) \
	RT_CVAR_UI( rt_grass_wind_speed, "1.6", "grass wind: wave speed (radians per second)", "Rendering / Vegetation", "Grass wind speed", FLOAT, 0.0f, 8.0f, 0.05f, "%.2f" ) \
	RT_CVAR_UI( rt_grass_wind_dir, "30", "grass wind: direction in degrees (0 = +X)", "Rendering / Vegetation", "Grass wind direction", FLOAT, 0.0f, 360.0f, 1.0f, "%.0f" ) \
	RT_CVAR_UI( rt_grass_wind_gust, "0.5", "grass wind: gust front modulation 0..1", "Rendering / Vegetation", "Grass wind gusts", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_grass_push, "1", "grass: how far blades bend away from the player and monsters walking through (0 = off)", "Rendering / Vegetation", "Grass parts around characters", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_grass_translucency, "0.6", "grass: light coming through the blades when it is behind them", "Rendering / Vegetation", "Grass translucency", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_tree_sway, "0.8", "trees: crown sway in degrees (direction and speed of the grass wind)", "Rendering / Vegetation", "Tree sway", FLOAT, 0.0f, 4.0f, 0.05f, "%.2f" ) \
	RT_CVAR_UI( rt_tree_shadow_opacity, "0.9", "trees: how dark crown shadows are", "Rendering / Vegetation", "Crown shadow opacity", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_sky_procedural, "1", "procedural sky (rt/data/skies.json, by the map's sky name) instead of the original skybox", "Look / Sky", "Procedural sky", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_ground_blend, "24", "ground: how far (units) one floor texture reaches into its neighbour; 0 = hard edges", "Rendering / Vegetation", "Ground texture blending", FLOAT, 0.0f, 128.0f, 1.0f, "%.0f" ) \
	RT_CVAR_UI( rt_ground_dither, "2", "ground: size (units) of the dither pixels the blend border breaks into; 0 = smooth border", "Rendering / Vegetation", "Ground blend dither size", FLOAT, 0.0f, 16.0f, 0.5f, "%.1f" ) \
	RT_CVAR_UI( rt_tree_shadow_soft, "0.1", "trees: how soft crown shadows are", "Rendering / Vegetation", "Crown shadow softness", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_lightstyle_lerp, "1", "interpolate all animated lightstyles (0: only the ones the map marks, original stepping)", "Rendering / Lighting", "Smooth lightstyles", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_hybrid_indirect, "1", "hybrid: indirect light source, 0 flat ambient, 1 GoldSrc lightmap, 2 baked lightmap of the rt scene (flat ambient where none)", "Rendering / Hybrid lighting", "Indirect source (0 flat, 1 GoldSrc, 2 baked)", FLOAT, 0.0f, 2.0f, 1.0f, "%.0f" ) \
	RT_CVAR_UI( rt_lightmap_bake, "0", "hybrid: 1 bakes the indirect light of the rt scene (restarts when set again), saved when done", "Rendering / Hybrid lighting", "Bake lightmap", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_lightmap_samples, "512", "hybrid: samples per texel of a lightmap bake", "Rendering / Hybrid lighting", "Bake samples", FLOAT, 16.0f, 4096.0f, 16.0f, "%.0f" ) \
	RT_CVAR_UI( rt_hybrid_lm_scale, "0.5", "hybrid: lightmap brightness", "Rendering / Hybrid lighting", "Lightmap scale", FLOAT, 0.0f, 8.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_hybrid_ambient, "0.02 0.02 0.02", "hybrid: flat ambient \"r g b\" (linear)", "Rendering / Hybrid lighting", "Flat ambient (r g b)", VEC3, 0.0f, 1.0f, 0.001f, "%.3f" ) \
	RT_CVAR_UI( rt_hybrid_ao_rays, "2", "hybrid: contact occlusion rays per pixel (rt_ao, rt_ao_radius), 0 disables", "Rendering / Hybrid lighting", "AO rays per pixel", FLOAT, 0.0f, 16.0f, 1.0f, "%.0f" ) \
	RT_CVAR_UI( rt_hybrid_spec_ambient, "0", "hybrid: indirect specular as the indirect diffuse times this", "Rendering / Hybrid lighting", "Ambient specular", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_sharc, "0", "NVIDIA SHaRC radiance cache for multi-bounce indirect light", "Rendering / Lighting", "SHaRC radiance cache", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_normalmap_stren, "1", "normal map influence", "Rendering / Lighting", "Normal map strength", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_normalmap_stren_water, "1", "normal map influence for water", "Rendering / Water", "Water normal map strength", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_emis_mapboost, "100", "indirect illumination emissiveness", "Rendering / Lighting", "Emissive map boost (indirect)", FLOAT, 0.0f, 500.0f, 0.5f, "%.1f" ) \
	RT_CVAR_UI( rt_emis_maxscrcolor, "16", "burn on-screen emissive colors", "Rendering / Lighting", "Emissive screen burn", FLOAT, 0.0f, 64.0f, 0.1f, "%.1f" ) \
	RT_CVAR( rt_emis_additive_dflt, "0.01", "" ) \
	RT_CVAR( rt_emis_hologram, "0.2", "" ) \
	RT_CVAR( rt_interact_outline_enabled, "1", "draw interaction outlines" ) \
	RT_CVAR( rt_interact_outline_width, "3.0", "nearby interaction outline width in pixels" ) \
	RT_CVAR( rt_interact_outline_selected_width, "16.0", "selected interaction outline width in pixels" ) \
	RT_CVAR( rt_interact_outline_core_width, "1.25", "nearby interaction outline white core width in pixels" ) \
	RT_CVAR( rt_interact_outline_selected_core_width, "1.75", "selected interaction outline white core width in pixels" ) \
	RT_CVAR( rt_interact_outline_core_intensity, "1.40", "interaction outline white core intensity" ) \
	RT_CVAR( rt_interact_outline_halo_falloff, "2.0", "interaction outline analytic halo falloff" ) \
	RT_CVAR( rt_interact_outline_core_r, "255", "interaction outline core red" ) \
	RT_CVAR( rt_interact_outline_core_g, "255", "interaction outline core green" ) \
	RT_CVAR( rt_interact_outline_core_b, "255", "interaction outline core blue" ) \
	RT_CVAR( rt_interact_outline_diagnostic_view, "0", "interaction outline diagnostic view" ) \
	RT_CVAR( rt_interact_outline_opacity, "0.78", "nearby interaction outline opacity" ) \
	RT_CVAR( rt_interact_outline_selected_opacity, "0.96", "selected interaction outline opacity" ) \
	RT_CVAR( rt_interact_outline_pulse_period, "1.20", "interaction outline pulse period" ) \
	RT_CVAR( rt_interact_outline_pulse_amount, "0.12", "interaction outline pulse strength" ) \
	RT_CVAR( rt_interact_outline_items_xray, "0", "draw item outlines through solid geometry" ) \
	RT_CVAR( rt_interact_outline_enemies_xray, "0", "draw enemy outlines through solid geometry" ) \
	RT_CVAR( rt_interact_outline_friendlies_xray, "0", "draw friendly NPC outlines through solid geometry" ) \
	RT_CVAR( rt_interact_outline_item_r, "96", "item outline red" ) \
	RT_CVAR( rt_interact_outline_item_g, "190", "item outline green" ) \
	RT_CVAR( rt_interact_outline_item_b, "255", "item outline blue" ) \
	RT_CVAR( rt_interact_outline_use_r, "245", "usable outline red" ) \
	RT_CVAR( rt_interact_outline_use_g, "199", "usable outline green" ) \
	RT_CVAR( rt_interact_outline_use_b, "82", "usable outline blue" ) \
	RT_CVAR( rt_interact_outline_medkit_r, "100", "medical outline red" ) \
	RT_CVAR( rt_interact_outline_medkit_g, "235", "medical outline green" ) \
	RT_CVAR( rt_interact_outline_medkit_b, "145", "medical outline blue" ) \
	RT_CVAR( rt_interact_outline_enemy_r, "255", "enemy outline red" ) \
	RT_CVAR( rt_interact_outline_enemy_g, "80", "enemy outline green" ) \
	RT_CVAR( rt_interact_outline_enemy_b, "70", "enemy outline blue" ) \
	RT_CVAR( rt_interact_outline_friendly_r, "92", "friendly NPC outline red" ) \
	RT_CVAR( rt_interact_outline_friendly_g, "230", "friendly NPC outline green" ) \
	RT_CVAR( rt_interact_outline_friendly_b, "128", "friendly NPC outline blue" ) \
	RT_CVAR( rt_interact_outline_selected_r, "255", "selected outline red" ) \
	RT_CVAR( rt_interact_outline_selected_g, "238", "selected outline green" ) \
	RT_CVAR( rt_interact_outline_selected_b, "174", "selected outline blue" ) \
	RT_CVAR( rt_interact_outline_debug, "0", "log interaction outline submissions" ) \
	RT_CVAR_UI( rt_tnmp_ev100_min, "0", "min brightness for auto-exposure", "Look / Exposure and LPM", "EV100 min", FLOAT, -3.0f, 16.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_tnmp_ev100_max, "7.7", "max brightness for auto-exposure", "Look / Exposure and LPM", "EV100 max", FLOAT, -3.0f, 16.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_tnmp_saturation_r, "0", "-1 desaturate, +1 over saturate", "Look / Exposure and LPM", "LPM saturation red", FLOAT, -1.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_tnmp_saturation_g, "0", "-1 desaturate, +1 over saturate", "Look / Exposure and LPM", "LPM saturation green", FLOAT, -1.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_tnmp_saturation_b, "0", "-1 desaturate, +1 over saturate", "Look / Exposure and LPM", "LPM saturation blue", FLOAT, -1.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_tnmp_crosstalk_r, "0.75", "set one channel to 1.0, others to <= 1.0", "Look / Exposure and LPM", "LPM crosstalk red", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_tnmp_crosstalk_g, "1", "set one channel to 1.0, others to <= 1.0", "Look / Exposure and LPM", "LPM crosstalk green", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_tnmp_crosstalk_b, "1", "set one channel to 1.0, others to <= 1.0", "Look / Exposure and LPM", "LPM crosstalk blue", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_sky, "100", "sky intensity", "Rendering / Lighting", "Sky intensity", FLOAT, 0.0f, 1000.0f, 0.5f, "%.1f" ) \
	RT_CVAR_UI( rt_sky_saturation, "1", "sky saturation", "Rendering / Lighting", "Sky saturation", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_sun, "7000", "sun intensity", "Rendering / Lighting", "Sun intensity", FLOAT, 0.0f, 20000.0f, 10.0f, "%.0f" ) \
	RT_CVAR_UI( rt_sun_diameter, "0.5", "sun angular diameter in degrees", "Rendering / Lighting", "Sun diameter", FLOAT, 0.0f, 5.0f, 0.01f, "%.2f deg" ) \
	RT_CVAR_UI( rt_flsh, "800", "flashlight intensity", "Rendering / Flashlight", "Intensity", FLOAT, 0.0f, 5000.0f, 2.0f, "%.0f" ) \
	RT_CVAR_UI( rt_flsh_radius, "0.02", "flashlight source disk radius in meters", "Rendering / Flashlight", "Source radius", FLOAT, 0.0f, 0.5f, 0.001f, "%.3f m" ) \
	RT_CVAR_UI( rt_flsh_angle, "20", "flashlight outer cone angle in degrees", "Rendering / Flashlight", "Outer cone", FLOAT, 1.0f, 90.0f, 0.1f, "%.1f deg" ) \
	RT_CVAR_UI( rt_flsh_angle_inner, "0", "flashlight inner cone angle in degrees", "Rendering / Flashlight", "Inner cone", FLOAT, 0.0f, 90.0f, 0.1f, "%.1f deg" ) \
	RT_CVAR_UI( rt_flsh_r, "-0.2", "flashlight position offset - right", "Rendering / Flashlight", "Offset right", FLOAT, -2.0f, 2.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_flsh_u, "-0.3", "flashlight position offset - up", "Rendering / Flashlight", "Offset up", FLOAT, -2.0f, 2.0f, 0.005f, "%.3f" ) \
	RT_CVAR( _rt_flsh_key, "-1", "internal variable; d-light key of the player's flashlight" ) \
	RT_CVAR_UI( rt_light_d, "1000", "dlight intensity (explosions, other dynamic lights)", "Rendering / Lighting", "Dynamic lights intensity", FLOAT, 0.0f, 10000.0f, 5.0f, "%.0f" ) \
	RT_CVAR_UI( rt_light_s, "1000", "map lights intensity (lights defined by a map)", "Rendering / Lighting", "Map lights intensity", FLOAT, 0.0f, 10000.0f, 5.0f, "%.0f" ) \
	RT_CVAR( rt_light_p, "10", "particle lights intensity (gauss)" ) \
	RT_CVAR( rt_light_b, "1000", "beam lights intensity (egon)" ) \
	RT_CVAR( rt_light_tram, "5", "intro tram interior light intensity" ) \
	RT_CVAR( rt_light_tram_h, "400", "intro tram headlights intensity" ) \
	RT_CVAR( rt_light_tram_ao, "45", "intro tram headlights outer angle" ) \
	RT_CVAR( rt_light_tram_ai, "30", "intro tram headlights inner angle" ) \
	RT_CVAR_UI( rt_light_radius, "0.02", "default radius for original lights (in meters)", "Rendering / Lighting", "Map light radius", FLOAT, 0.0f, 0.5f, 0.001f, "%.3f m" ) \
	RT_CVAR_UI( rt_reflrefr_depth, "6", "max depth of reflect/refract", "Rendering / Lighting", "Reflection/refraction depth", INT, 0.0f, 16.0f, 0.05f, NULL ) \
	RT_CVAR_UI( rt_refr_glass, "1.52", "glass index of refraction", "Rendering / Lighting", "Glass IOR", FLOAT, 1.0f, 3.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_refr_water, "1.33", "water index of refraction", "Rendering / Water", "Water IOR", FLOAT, 1.0f, 3.0f, 0.005f, "%.3f" ) \
	RT_CVAR( rt_refr_thinwidth, "0.0", "approx. width of thin media, e.g. thin glass (in meters)" ) \
	RT_CVAR_UI( rt_mzlflash, "1", "muzzle flash light intensity multiplier; 0 disables", "Rendering / Muzzle flash", "Intensity", FLOAT, 0.0f, 10.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_mzlflash_life, "0.2", "how long muzzle flash light should exist", "Rendering / Muzzle flash", "Lifetime", FLOAT, 0.0f, 2.0f, 0.005f, "%.3f s" ) \
	RT_CVAR_UI( rt_mzlflash_f, "1.7", "muzzle flash light offset - forward", "Rendering / Muzzle flash", "Offset forward", FLOAT, -10.0f, 10.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_mzlflash_u, "0.0", "muzzle flash light offset - up", "Rendering / Muzzle flash", "Offset up", FLOAT, -10.0f, 10.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_mzlflash_size, "1", "additional muzzle flash light size", "Rendering / Muzzle flash", "Size", FLOAT, 0.0f, 10.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_mzlflash_decay, "1", "how fast muzzle flash light size should decrease", "Rendering / Muzzle flash", "Decay", FLOAT, 0.0f, 10.0f, 0.01f, "%.2f" ) \
	RT_CVAR( rt_norms_studio, "1", "use original normals for studio models" ) \
	RT_CVAR( rt_norms_brush, "1", "use original normals for brushes" ) \
	RT_CVAR( rt_tent_life, "1", "lifetime multiplier for tempentities" ) \
	RT_CVAR( rt_texture_nearest, "1", "nearest texture filter for the world" ) \
	RT_CVAR( rt_particles_notex, "0", "don't use texture for particles" ) \
	RT_CVAR_UI( rt_volume_type, "1", "0 - none, 1 - volumetric, 2 - distance based", "Rendering / Volumetrics", "Mode (0 off, 1 volumetric, 2 distance)", INT, 0.0f, 2.0f, 0.05f, NULL ) \
	RT_CVAR_UI( rt_volume_far, "1000", "max distance of scattering volume", "Volumetrics", "Distance", FLOAT, 100.0f, 8000.0f, 5.0f, "%.0f u" ) \
	RT_CVAR_UI( rt_volume_scatter, "1", "density of media", "Volumetrics", "Density", FLOAT, 0.0f, 10.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_volume_ambient, "0.5", "ambient term", "Volumetrics", "Ambient", FLOAT, 0.0f, 4.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_volume_lintensity, "1", "intensity of lights for scattering", "Volumetrics", "Light intensity", FLOAT, 0.0f, 10.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_volume_lassymetry, "0.75", "scaterring phase function assymetry", "Volumetrics", "Phase asymmetry", FLOAT, -1.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_volume_illumgrid, "0", "light rasterized particles from the scattering light volume (needs rt_volume_lights > 0)", "Rendering / Volumetrics", "Light particles from the volume", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_volume_flashes, "0", "muzzle and impact flashes and the flashlight scatter in the volume (with rt_volume_lights > 0)", "Rendering / Volumetrics", "Flashes and flashlight scatter", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_volume_lights, "2", "scattering light samples per froxel per frame from all lights, 0 - only one volumetric light", "Rendering / Volumetrics", "Light samples per froxel (0 = one light)", INT, 0.0f, 8.0f, 0.05f, NULL ) \
	RT_CVAR_UI( rt_volume_noise, "0.5", "[0..1] drifting density variation of the media", "Volumetrics", "Density noise", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_volume_noise_scale, "0.01", "density noise frequency (1/units)", "Volumetrics", "Noise frequency", FLOAT, 0.0005f, 0.1f, 0.0002f, "%.4f" ) \
	RT_CVAR_UI( rt_look, "0", "film look: grade, filmic curve and print artifacts below; replaces the scenes.json color grade / grain", "Look / Film look", "Enabled (replaces scenes.json grade and grain)", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_look_tonemapper, "1", "with rt_look: 0 - LPM (rt_tnmp_*), 1 - filmic curve", "Look / Film look", "Tonemapper (0 LPM, 1 filmic)", INT, 0.0f, 1.0f, 0.05f, NULL ) \
	RT_CVAR_UI( rt_look_contrast, "1.35", "filmic curve contrast", "Look / Film look", "Contrast", FLOAT, 0.5f, 3.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_look_hdrmax, "16", "filmic curve: scene value mapped to white", "Look / Film look", "White point", FLOAT, 1.0f, 64.0f, 0.1f, "%.1f" ) \
	RT_CVAR_UI( rt_look_midgrey, "0.18", "filmic curve: display-linear output of mid grey", "Look / Film look", "Mid grey output", FLOAT, 0.02f, 0.6f, 0.001f, "%.3f" ) \
	RT_CVAR_UI( rt_look_inset, "0.15", "[0..1] bright saturated colors roll off to white", "Look / Film look", "Highlight desaturation (inset)", FLOAT, 0.0f, 0.95f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_look_outset, "0.1", "[0..inset] saturation restored after the curve", "Look / Film look", "Saturation restore (outset)", FLOAT, 0.0f, 0.95f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_look_saturation, "1", "scene-linear saturation multiplier", "Look / Film look", "Saturation", FLOAT, 0.0f, 2.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_look_wb, "0 0 0", "white balance, EV per channel \"r g b\"", "Look / Film look", "White balance (EV r g b)", VEC3, -1.0f, 1.0f, 0.002f, "%.3f" ) \
	RT_CVAR_UI( rt_look_shadows, "0 0 0", "shadow tint, EV per channel \"r g b\"", "Look / Film look", "Shadow tint (EV r g b)", VEC3, -1.0f, 1.0f, 0.002f, "%.3f" ) \
	RT_CVAR_UI( rt_look_highlights, "0 0 0", "highlight tint, EV per channel \"r g b\"", "Look / Film look", "Highlight tint (EV r g b)", VEC3, -1.0f, 1.0f, 0.002f, "%.3f" ) \
	RT_CVAR_UI( rt_look_lift, "0", "display black level (faded print blacks)", "Look / Film look", "Black level", FLOAT, 0.0f, 0.3f, 0.001f, "%.3f" ) \
	RT_CVAR_UI( rt_look_clip, "1", "display white level", "Look / Film look", "White level", FLOAT, 0.5f, 1.0f, 0.001f, "%.3f" ) \
	RT_CVAR_UI( rt_look_fade, "0", "[0..1] desaturate in display space", "Look / Film look", "Fade", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_look_vignette, "0", "[0..1] darkened corners", "Look / Film look", "Vignette", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_look_posterize, "0", "levels per channel, 0 disables", "Look / Film look", "Posterize levels (0 off)", INT, 0.0f, 64.0f, 0.05f, NULL ) \
	RT_CVAR_UI( rt_look_dither, "1", "[0..1] ordered dither for posterize", "Look / Film look", "Posterize dither", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_look_grain, "0", "[0..1] film grain", "Look / Film look", "Grain", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_look_grain_size, "1.5", "grain size in pixels", "Look / Film look", "Grain size", FLOAT, 0.5f, 8.0f, 0.01f, "%.2f px" ) \
	RT_CVAR_UI( rt_look_grain_shadows, "0", "0 - grain in midtones (film), 1 - in shadows (video)", "Look / Film look", "Grain in shadows (0 film, 1 video)", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_look_weave, "0", "gate weave in pixels", "Look / Film look", "Gate weave", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f px" ) \
	RT_CVAR_UI( rt_look_flicker, "0", "[0..1] projector flicker", "Look / Film look", "Flicker", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_look_halation, "1 1 1", "bloom tint \"r g b\"; warm values give film halation", "Look / Film look", "Halation / bloom tint (r g b)", VEC3, 0.0f, 3.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_volume_sun, "1", "sun / moon shafts: own shadow ray per froxel, times this (0 - sampled with the other lights; needs rt_volume_lights > 0)", "Look / Light shafts", "Fog shafts (volumetric)", FLOAT, 0.0f, 20.0f, 0.05f, "%.2f" ) \
	RT_CVAR_UI( rt_volume_noise_speed, "0.05", "density noise drift speed", "Volumetrics", "Noise drift speed", FLOAT, 0.0f, 1.0f, 0.002f, "%.3f" ) \
	RT_CVAR_UI( rt_volume_history, "8", "max history length for scaterring accumulation (in frames)", "Rendering / Volumetrics", "Screen history (frames)", FLOAT, 0.0f, 32.0f, 0.1f, "%.1f" ) \
	RT_CVAR_UI( rt_me_water_r, "200", "water tint Red: what is left of red light after 1 m of water (0..255)", "Rendering / Water", "Water tint red", FLOAT, 0.0f, 255.0f, 1.0f, "%.0f" ) \
	RT_CVAR_UI( rt_me_water_g, "205", "water tint Green: what is left of green light after 1 m of water (0..255)", "Rendering / Water", "Water tint green", FLOAT, 0.0f, 255.0f, 1.0f, "%.0f" ) \
	RT_CVAR_UI( rt_me_water_b, "210", "water tint Blue: what is left of blue light after 1 m of water (0..255)", "Rendering / Water", "Water tint blue", FLOAT, 0.0f, 255.0f, 1.0f, "%.0f" ) \
	RT_CVAR_UI( rt_water_refr_distort, "0.25", "how much the waves bend the view through water (0 flat, 1 as strong as the reflection)", "Rendering / Water", "Refraction wave distortion", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_water_refr_bend, "0.15", "how much the water surface shifts what is under it (0 straight through so aim matches, 1 physical)", "Rendering / Water", "Refraction bend", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_bloom, "1", "enable bloom", "Look / Bloom", "Enabled", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_bloom_intensity, "0.35", "bloom intensity for world / lit surfaces", "Look / Bloom", "World intensity", FLOAT, 0.0f, 1.0f, 0.001f, "%.3f" ) \
	RT_CVAR_UI( rt_bloom_threshold, "1.5", "bloom threshold for world / lit surfaces", "Look / Bloom", "World threshold", FLOAT, 0.0f, 32.0f, 0.05f, "%.2f" ) \
	RT_CVAR_UI( rt_bloom_lamp_intensity, "0.45", "bloom intensity for lamps and emissive surfaces", "Look / Bloom", "Lamps intensity", FLOAT, 0.0f, 1.0f, 0.001f, "%.3f" ) \
	RT_CVAR_UI( rt_bloom_lamp_threshold, "1.0", "bloom threshold for lamps and emissive surfaces", "Look / Bloom", "Lamps threshold", FLOAT, 0.0f, 32.0f, 0.05f, "%.2f" ) \
	RT_CVAR_UI( rt_bloom_emis_mult, "10", "emissive brightness boost for lamp bloom", "Look / Bloom", "Lamps emissive boost", FLOAT, 0.0f, 32.0f, 0.05f, "%.2f" ) \
	RT_CVAR_UI( rt_bloom_sun_intensity, "0.2", "bloom intensity for sun / moon / sky", "Look / Bloom", "Sun / moon intensity", FLOAT, 0.0f, 1.0f, 0.001f, "%.3f" ) \
	RT_CVAR_UI( rt_bloom_sun_threshold, "4", "bloom threshold for sun / moon / sky", "Look / Bloom", "Sun / moon threshold", FLOAT, 0.0f, 32.0f, 0.05f, "%.2f" ) \
	RT_CVAR_UI( rt_bloom_volumetric, "0.35", "how much volumetric fog / shafts contribute to bloom (0 - none, 1 - full)", "Look / Bloom", "Volumetric bloom", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_sky_clouds, "0.5", "stylized sky: drifting cloud layer coverage (0 - off)", "Look / Sky", "Clouds", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_sky_cloud_speed, "0.02", "stylized sky: cloud drift speed", "Look / Sky", "Cloud speed", FLOAT, -0.5f, 0.5f, 0.001f, "%.3f" ) \
	RT_CVAR_UI( rt_sky_stars, "1", "stylized sky: twinkling stars where the sky is dark (0 - off)", "Look / Sky", "Stars", FLOAT, 0.0f, 8.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_sky_glow, "0.5", "stylized sky: halo around the sun / moon (0 - off)", "Look / Sky", "Sun / moon halo", FLOAT, 0.0f, 8.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_shafts, "0.3", "screen-space light shafts towards the sun / moon (0 - off)", "Look / Light shafts", "Screen shafts strength", FLOAT, 0.0f, 8.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_shafts_length, "0.6", "screen-space light shafts: fraction of the way to the sun", "Look / Light shafts", "Screen shafts length", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_bloom_dirt, "2", "lens dirt intensity", "Look / Bloom", "Lens dirt intensity", FLOAT, 0.0f, 10.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_bloom_dirt_enable, "1", "lens dirt enable", "Look / Bloom", "Lens dirt", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_ef_crt, "0", "CRT-monitor filter", "Look / Effects", "CRT filter", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_ef_chraber, "0.1", "chromatic aberration intensity", "Look / Effects", "Chromatic aberration", FLOAT, 0.0f, 2.0f, 0.005f, "%.3f" ) \
	RT_CVAR( _rt_stealth_chraber, "0", "internal knife stealth chromatic aberration intensity" ) \
	RT_CVAR( _rt_vision_selective, "0", "internal stealth and sight selective-color state" ) \
	RT_CVAR_UI( rt_ef_vintage, "0", "[0, 4] vintage effects, disabled if rt_renderscale>0", "Look / Effects", "Vintage effect (0-4)", INT, 0.0f, 4.0f, 0.05f, NULL ) \
	RT_CVAR_UI( rt_ef_water, "1", "warp screen while under water", "Look / Effects", "Underwater warp", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR( _rt_menu_blur, "0", "internal menu background blur" ) \
	RT_CVAR_UI( rt_vhs_game_intensity, "0", "VHS in game: strength", "Screen effects / VHS in game", "Strength", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_scanlines, "0.1", "VHS in game: scanlines", "Screen effects / VHS in game", "Scanlines", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_lines, "480", "VHS in game: line count", "Screen effects / VHS in game", "Line count", FLOAT, 120.0f, 1080.0f, 10.0f, "%.0f" ) \
	RT_CVAR_UI( rt_vhs_game_noise, "0.015", "VHS in game: snow", "Screen effects / VHS in game", "Snow", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_vhs_game_noise_edge, "0.03", "VHS in game: snow at the edges", "Screen effects / VHS in game", "Snow at the edges", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_vhs_game_noise_size, "1.2", "VHS in game: snow grain (px)", "Screen effects / VHS in game", "Snow grain (px)", FLOAT, 0.5f, 6.0f, 0.1f, "%.1f" ) \
	RT_CVAR_UI( rt_vhs_game_tracking, "0", "VHS in game: tracking band", "Screen effects / VHS in game", "Tracking band", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_tracking_speed, "0.05", "VHS in game: band speed", "Screen effects / VHS in game", "Band speed", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f /s" ) \
	RT_CVAR_UI( rt_vhs_game_tracking_height, "0.06", "VHS in game: band height", "Screen effects / VHS in game", "Band height", FLOAT, 0.005f, 0.5f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_vhs_game_jitter, "0.15", "VHS in game: line jitter", "Screen effects / VHS in game", "Line jitter", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_distortion, "0.15", "VHS in game: edge wave", "Screen effects / VHS in game", "Edge wave", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_chroma, "0.25", "VHS in game: colour fringes", "Screen effects / VHS in game", "Colour fringes", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_bleed, "0.35", "VHS in game: colour bleed", "Screen effects / VHS in game", "Colour bleed", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_vignette, "0.2", "VHS in game: vignette", "Screen effects / VHS in game", "Vignette", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_vignette_radius, "0.45", "VHS in game: vignette radius", "Screen effects / VHS in game", "Vignette radius", FLOAT, 0.0f, 1.5f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_desaturate, "0", "VHS in game: desaturate", "Screen effects / VHS in game", "Desaturate", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_brightness, "1", "VHS in game: brightness", "Screen effects / VHS in game", "Brightness", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_blur, "0.3", "VHS in game: softness", "Screen effects / VHS in game", "Softness", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_head_switch, "0.15", "VHS in game: head switching tear", "Screen effects / VHS in game", "Head switching tear", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_center, "1", "VHS in game: strength in the centre", "Screen effects / VHS in game", "Strength in the centre", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_center_radius, "0.4", "VHS in game: centre radius", "Screen effects / VHS in game", "Centre radius", FLOAT, 0.0f, 1.5f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_dropouts, "0", "VHS in game: dropout dashes", "Screen effects / VHS in game", "Dropout dashes", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_tear, "0", "VHS in game: tear", "Screen effects / VHS in game", "Tear", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_tear_speed, "0.08", "VHS in game: tear speed", "Screen effects / VHS in game", "Tear speed", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f /s" ) \
	RT_CVAR_UI( rt_vhs_game_ringing, "0.2", "VHS in game: ringing", "Screen effects / VHS in game", "Ringing", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_flagging, "0", "VHS in game: flagging (top bend)", "Screen effects / VHS in game", "Flagging (top bend)", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_roll, "0", "VHS in game: vertical hold slips", "Screen effects / VHS in game", "Vertical hold slips", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_game_hum, "0", "VHS in game: hum bar", "Screen effects / VHS in game", "Hum bar", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_intensity, "1", "VHS inventory: strength", "Screen effects / VHS inventory", "Strength", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_scanlines, "0.15", "VHS inventory: scanlines", "Screen effects / VHS inventory", "Scanlines", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_lines, "420", "VHS inventory: line count", "Screen effects / VHS inventory", "Line count", FLOAT, 120.0f, 1080.0f, 10.0f, "%.0f" ) \
	RT_CVAR_UI( rt_vhs_inv_noise, "0.035", "VHS inventory: snow", "Screen effects / VHS inventory", "Snow", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_vhs_inv_noise_edge, "0.08", "VHS inventory: snow at the edges", "Screen effects / VHS inventory", "Snow at the edges", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_vhs_inv_noise_size, "1.2", "VHS inventory: snow grain (px)", "Screen effects / VHS inventory", "Snow grain (px)", FLOAT, 0.5f, 6.0f, 0.1f, "%.1f" ) \
	RT_CVAR_UI( rt_vhs_inv_tracking, "0.2", "VHS inventory: tracking band", "Screen effects / VHS inventory", "Tracking band", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_tracking_speed, "0.06", "VHS inventory: band speed", "Screen effects / VHS inventory", "Band speed", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f /s" ) \
	RT_CVAR_UI( rt_vhs_inv_tracking_height, "0.06", "VHS inventory: band height", "Screen effects / VHS inventory", "Band height", FLOAT, 0.005f, 0.5f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_vhs_inv_jitter, "0.25", "VHS inventory: line jitter", "Screen effects / VHS inventory", "Line jitter", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_distortion, "0.25", "VHS inventory: edge wave", "Screen effects / VHS inventory", "Edge wave", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_chroma, "0.45", "VHS inventory: colour fringes", "Screen effects / VHS inventory", "Colour fringes", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_bleed, "0.45", "VHS inventory: colour bleed", "Screen effects / VHS inventory", "Colour bleed", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_vignette, "0.4", "VHS inventory: vignette", "Screen effects / VHS inventory", "Vignette", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_vignette_radius, "0.35", "VHS inventory: vignette radius", "Screen effects / VHS inventory", "Vignette radius", FLOAT, 0.0f, 1.5f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_desaturate, "0.3", "VHS inventory: desaturate", "Screen effects / VHS inventory", "Desaturate", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_brightness, "0.95", "VHS inventory: brightness", "Screen effects / VHS inventory", "Brightness", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_blur, "0.45", "VHS inventory: softness", "Screen effects / VHS inventory", "Softness", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_head_switch, "0.25", "VHS inventory: head switching tear", "Screen effects / VHS inventory", "Head switching tear", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_center, "0.6", "VHS inventory: strength in the centre", "Screen effects / VHS inventory", "Strength in the centre", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_center_radius, "0.35", "VHS inventory: centre radius", "Screen effects / VHS inventory", "Centre radius", FLOAT, 0.0f, 1.5f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_dropouts, "0", "VHS inventory: dropout dashes", "Screen effects / VHS inventory", "Dropout dashes", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_tear, "0.3", "VHS inventory: tear", "Screen effects / VHS inventory", "Tear", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_tear_speed, "0.08", "VHS inventory: tear speed", "Screen effects / VHS inventory", "Tear speed", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f /s" ) \
	RT_CVAR_UI( rt_vhs_inv_ringing, "0.3", "VHS inventory: ringing", "Screen effects / VHS inventory", "Ringing", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_flagging, "0.3", "VHS inventory: flagging (top bend)", "Screen effects / VHS inventory", "Flagging (top bend)", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_roll, "0", "VHS inventory: vertical hold slips", "Screen effects / VHS inventory", "Vertical hold slips", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_inv_hum, "0.3", "VHS inventory: hum bar", "Screen effects / VHS inventory", "Hum bar", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_intensity, "1", "VHS pause menu: strength", "Screen effects / VHS pause menu", "Strength", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_scanlines, "0.15", "VHS pause menu: scanlines", "Screen effects / VHS pause menu", "Scanlines", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_lines, "420", "VHS pause menu: line count", "Screen effects / VHS pause menu", "Line count", FLOAT, 120.0f, 1080.0f, 10.0f, "%.0f" ) \
	RT_CVAR_UI( rt_vhs_pause_noise, "0.035", "VHS pause menu: snow", "Screen effects / VHS pause menu", "Snow", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_vhs_pause_noise_edge, "0.08", "VHS pause menu: snow at the edges", "Screen effects / VHS pause menu", "Snow at the edges", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_vhs_pause_noise_size, "1.2", "VHS pause menu: snow grain (px)", "Screen effects / VHS pause menu", "Snow grain (px)", FLOAT, 0.5f, 6.0f, 0.1f, "%.1f" ) \
	RT_CVAR_UI( rt_vhs_pause_tracking, "0.15", "VHS pause menu: tracking band", "Screen effects / VHS pause menu", "Tracking band", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_tracking_speed, "0.05", "VHS pause menu: band speed", "Screen effects / VHS pause menu", "Band speed", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f /s" ) \
	RT_CVAR_UI( rt_vhs_pause_tracking_height, "0.06", "VHS pause menu: band height", "Screen effects / VHS pause menu", "Band height", FLOAT, 0.005f, 0.5f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_vhs_pause_jitter, "0.25", "VHS pause menu: line jitter", "Screen effects / VHS pause menu", "Line jitter", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_distortion, "0.25", "VHS pause menu: edge wave", "Screen effects / VHS pause menu", "Edge wave", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_chroma, "0.45", "VHS pause menu: colour fringes", "Screen effects / VHS pause menu", "Colour fringes", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_bleed, "0.45", "VHS pause menu: colour bleed", "Screen effects / VHS pause menu", "Colour bleed", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_vignette, "0.45", "VHS pause menu: vignette", "Screen effects / VHS pause menu", "Vignette", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_vignette_radius, "0.35", "VHS pause menu: vignette radius", "Screen effects / VHS pause menu", "Vignette radius", FLOAT, 0.0f, 1.5f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_desaturate, "0.45", "VHS pause menu: desaturate", "Screen effects / VHS pause menu", "Desaturate", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_brightness, "0.85", "VHS pause menu: brightness", "Screen effects / VHS pause menu", "Brightness", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_blur, "0.5", "VHS pause menu: softness", "Screen effects / VHS pause menu", "Softness", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_head_switch, "0.25", "VHS pause menu: head switching tear", "Screen effects / VHS pause menu", "Head switching tear", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_center, "0.7", "VHS pause menu: strength in the centre", "Screen effects / VHS pause menu", "Strength in the centre", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_center_radius, "0.35", "VHS pause menu: centre radius", "Screen effects / VHS pause menu", "Centre radius", FLOAT, 0.0f, 1.5f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_dropouts, "0", "VHS pause menu: dropout dashes", "Screen effects / VHS pause menu", "Dropout dashes", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_tear, "0.3", "VHS pause menu: tear", "Screen effects / VHS pause menu", "Tear", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_tear_speed, "0.08", "VHS pause menu: tear speed", "Screen effects / VHS pause menu", "Tear speed", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f /s" ) \
	RT_CVAR_UI( rt_vhs_pause_ringing, "0.3", "VHS pause menu: ringing", "Screen effects / VHS pause menu", "Ringing", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_flagging, "0.3", "VHS pause menu: flagging (top bend)", "Screen effects / VHS pause menu", "Flagging (top bend)", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_roll, "0", "VHS pause menu: vertical hold slips", "Screen effects / VHS pause menu", "Vertical hold slips", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pause_hum, "0.3", "VHS pause menu: hum bar", "Screen effects / VHS pause menu", "Hum bar", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_intensity, "1", "VHS main menu: strength", "Screen effects / VHS main menu", "Strength", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_scanlines, "0.22", "VHS main menu: scanlines", "Screen effects / VHS main menu", "Scanlines", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_lines, "360", "VHS main menu: line count", "Screen effects / VHS main menu", "Line count", FLOAT, 120.0f, 1080.0f, 10.0f, "%.0f" ) \
	RT_CVAR_UI( rt_vhs_main_noise, "0.1", "VHS main menu: snow", "Screen effects / VHS main menu", "Snow", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_vhs_main_noise_edge, "0.12", "VHS main menu: snow at the edges", "Screen effects / VHS main menu", "Snow at the edges", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_vhs_main_noise_size, "1.5", "VHS main menu: snow grain (px)", "Screen effects / VHS main menu", "Snow grain (px)", FLOAT, 0.5f, 6.0f, 0.1f, "%.1f" ) \
	RT_CVAR_UI( rt_vhs_main_tracking, "0.3", "VHS main menu: tracking band", "Screen effects / VHS main menu", "Tracking band", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_tracking_speed, "0.05", "VHS main menu: band speed", "Screen effects / VHS main menu", "Band speed", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f /s" ) \
	RT_CVAR_UI( rt_vhs_main_tracking_height, "0.08", "VHS main menu: band height", "Screen effects / VHS main menu", "Band height", FLOAT, 0.005f, 0.5f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_vhs_main_jitter, "0.35", "VHS main menu: line jitter", "Screen effects / VHS main menu", "Line jitter", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_distortion, "0.4", "VHS main menu: edge wave", "Screen effects / VHS main menu", "Edge wave", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_chroma, "0.55", "VHS main menu: colour fringes", "Screen effects / VHS main menu", "Colour fringes", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_bleed, "0.55", "VHS main menu: colour bleed", "Screen effects / VHS main menu", "Colour bleed", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_vignette, "0.5", "VHS main menu: vignette", "Screen effects / VHS main menu", "Vignette", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_vignette_radius, "0.3", "VHS main menu: vignette radius", "Screen effects / VHS main menu", "Vignette radius", FLOAT, 0.0f, 1.5f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_desaturate, "0.5", "VHS main menu: desaturate", "Screen effects / VHS main menu", "Desaturate", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_brightness, "0.95", "VHS main menu: brightness", "Screen effects / VHS main menu", "Brightness", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_blur, "0.6", "VHS main menu: softness", "Screen effects / VHS main menu", "Softness", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_head_switch, "0.45", "VHS main menu: head switching tear", "Screen effects / VHS main menu", "Head switching tear", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_center, "1", "VHS main menu: strength in the centre", "Screen effects / VHS main menu", "Strength in the centre", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_center_radius, "0.4", "VHS main menu: centre radius", "Screen effects / VHS main menu", "Centre radius", FLOAT, 0.0f, 1.5f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_dropouts, "0", "VHS main menu: dropout dashes", "Screen effects / VHS main menu", "Dropout dashes", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_tear, "0.5", "VHS main menu: tear", "Screen effects / VHS main menu", "Tear", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_tear_speed, "0.1", "VHS main menu: tear speed", "Screen effects / VHS main menu", "Tear speed", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f /s" ) \
	RT_CVAR_UI( rt_vhs_main_ringing, "0.4", "VHS main menu: ringing", "Screen effects / VHS main menu", "Ringing", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_flagging, "0.5", "VHS main menu: flagging (top bend)", "Screen effects / VHS main menu", "Flagging (top bend)", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_roll, "0.3", "VHS main menu: vertical hold slips", "Screen effects / VHS main menu", "Vertical hold slips", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_main_hum, "0.5", "VHS main menu: hum bar", "Screen effects / VHS main menu", "Hum bar", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_intensity, "1", "VHS damage pulse: strength", "Screen effects / VHS damage pulse", "Strength", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_scanlines, "0.12", "VHS damage pulse: scanlines", "Screen effects / VHS damage pulse", "Scanlines", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_lines, "420", "VHS damage pulse: line count", "Screen effects / VHS damage pulse", "Line count", FLOAT, 120.0f, 1080.0f, 10.0f, "%.0f" ) \
	RT_CVAR_UI( rt_vhs_pulse_noise, "0.03", "VHS damage pulse: snow", "Screen effects / VHS damage pulse", "Snow", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_vhs_pulse_noise_edge, "0.06", "VHS damage pulse: snow at the edges", "Screen effects / VHS damage pulse", "Snow at the edges", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_vhs_pulse_noise_size, "1.2", "VHS damage pulse: snow grain (px)", "Screen effects / VHS damage pulse", "Snow grain (px)", FLOAT, 0.5f, 6.0f, 0.1f, "%.1f" ) \
	RT_CVAR_UI( rt_vhs_pulse_tracking, "0.25", "VHS damage pulse: tracking band", "Screen effects / VHS damage pulse", "Tracking band", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_tracking_speed, "0.45", "VHS damage pulse: band speed", "Screen effects / VHS damage pulse", "Band speed", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f /s" ) \
	RT_CVAR_UI( rt_vhs_pulse_tracking_height, "0.07", "VHS damage pulse: band height", "Screen effects / VHS damage pulse", "Band height", FLOAT, 0.005f, 0.5f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_vhs_pulse_jitter, "0.4", "VHS damage pulse: line jitter", "Screen effects / VHS damage pulse", "Line jitter", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_distortion, "0.5", "VHS damage pulse: edge wave", "Screen effects / VHS damage pulse", "Edge wave", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_chroma, "0.6", "VHS damage pulse: colour fringes", "Screen effects / VHS damage pulse", "Colour fringes", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_bleed, "0.45", "VHS damage pulse: colour bleed", "Screen effects / VHS damage pulse", "Colour bleed", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_vignette, "0.3", "VHS damage pulse: vignette", "Screen effects / VHS damage pulse", "Vignette", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_vignette_radius, "0.3", "VHS damage pulse: vignette radius", "Screen effects / VHS damage pulse", "Vignette radius", FLOAT, 0.0f, 1.5f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_desaturate, "0.15", "VHS damage pulse: desaturate", "Screen effects / VHS damage pulse", "Desaturate", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_brightness, "1", "VHS damage pulse: brightness", "Screen effects / VHS damage pulse", "Brightness", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_blur, "0.45", "VHS damage pulse: softness", "Screen effects / VHS damage pulse", "Softness", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_head_switch, "0.25", "VHS damage pulse: head switching tear", "Screen effects / VHS damage pulse", "Head switching tear", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_center, "0.5", "VHS damage pulse: strength in the centre", "Screen effects / VHS damage pulse", "Strength in the centre", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_center_radius, "0.3", "VHS damage pulse: centre radius", "Screen effects / VHS damage pulse", "Centre radius", FLOAT, 0.0f, 1.5f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_dropouts, "0", "VHS damage pulse: dropout dashes", "Screen effects / VHS damage pulse", "Dropout dashes", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_tear, "0.5", "VHS damage pulse: tear", "Screen effects / VHS damage pulse", "Tear", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_tear_speed, "0.15", "VHS damage pulse: tear speed", "Screen effects / VHS damage pulse", "Tear speed", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f /s" ) \
	RT_CVAR_UI( rt_vhs_pulse_ringing, "0.3", "VHS damage pulse: ringing", "Screen effects / VHS damage pulse", "Ringing", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_flagging, "0.6", "VHS damage pulse: flagging (top bend)", "Screen effects / VHS damage pulse", "Flagging (top bend)", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_roll, "0", "VHS damage pulse: vertical hold slips", "Screen effects / VHS damage pulse", "Vertical hold slips", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_vhs_pulse_hum, "0", "VHS damage pulse: hum bar", "Screen effects / VHS damage pulse", "Hum bar", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( _rt_fx_force_inventory, "0", "screen effect debug: force vhs inventory look on", "Screen effects / Debug: force on", "VHS inventory look", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( _rt_fx_force_pause, "0", "screen effect debug: force vhs pause-menu look on", "Screen effects / Debug: force on", "VHS pause-menu look", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( _rt_fx_force_main, "0", "screen effect debug: force vhs main-menu look on", "Screen effects / Debug: force on", "VHS main-menu look", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( _rt_fx_force_pulse, "0", "screen effect debug: force damage pulse (repeats) on", "Screen effects / Debug: force on", "Damage pulse (repeats)", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( _rt_fx_force_blood, "0", "screen effect debug: force blood: all three kinds (repeats) on", "Screen effects / Debug: force on", "Blood: all three kinds (repeats)", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( _rt_fx_force_breath, "0", "screen effect debug: force out of breath (o2) on", "Screen effects / Debug: force on", "Out of breath (O2)", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( _rt_fx_force_heartbeat, "0", "screen effect debug: force exhaustion heartbeat on", "Screen effects / Debug: force on", "Exhaustion heartbeat", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( _rt_fx_force_danger, "0", "screen effect debug: force danger vignette on", "Screen effects / Debug: force on", "Danger vignette", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( _rt_fx_force_heal, "0", "screen effect debug: force heal wave (repeats) on", "Screen effects / Debug: force on", "Heal wave (repeats)", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_vhs_pulse_time, "0.35", "damage pulse length in seconds", "Screen effects / VHS damage pulse", "Length", FLOAT, 0.0f, 3.0f, 0.01f, "%.2f s" ) \
	RT_CVAR_UI( rt_vhs_pulse_glitch, "0.4", "damage pulse: picture slip and line tearing", "Screen effects / VHS damage pulse", "Slip and tearing", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_fx_blood, "1", "blood on the lens: overall strength", "Screen effects / Blood", "Strength", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_fx_blood_opacity, "0.92", "blood on the lens: opacity of a thick film", "Screen effects / Blood", "Opacity", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_fx_blood_size, "1.6", "blood on the lens: size of every splash", "Screen effects / Blood", "Size", FLOAT, 0.3f, 3.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_fx_blood_drip, "1", "blood on the lens: how fast drops slide down", "Screen effects / Blood", "Drip speed", FLOAT, 0.0f, 4.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_fx_blood_general, "0.8", "blood: general hits (blunt, explosions, bites)", "Screen effects / Blood", "General hits", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_fx_blood_claw, "1", "blood: claws and slashes", "Screen effects / Blood", "Claws", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_fx_blood_bullet, "1", "blood: bullets", "Screen effects / Blood", "Bullets", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_fx_breath, "1", "running out of breath (O2): strength", "Screen effects / Body", "Out of breath", FLOAT, 0.0f, 1.5f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_fx_exhaust, "1", "exhaustion (stamina): heartbeat strength", "Screen effects / Body", "Exhaustion heartbeat", FLOAT, 0.0f, 1.5f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_fx_danger, "0.5", "Danger health: heartbeat vignette strength", "Screen effects / Body", "Danger vignette", FLOAT, 0.0f, 1.5f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_fx_danger_rate, "1.25", "Danger health: heartbeats per second", "Screen effects / Body", "Heartbeat rate", FLOAT, 0.3f, 3.0f, 0.01f, "%.2f /s" ) \
	RT_CVAR_UI( rt_fx_heal, "1", "health restored: strength", "Screen effects / Body", "Heal wave", FLOAT, 0.0f, 2.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_fx_heal_time, "1.2", "health restored: length in seconds", "Screen effects / Body", "Heal length", FLOAT, 0.1f, 4.0f, 0.01f, "%.2f s" ) \
	RT_CVAR( _rt_fx, "", "internal screen effect state from the client" ) \
	RT_CVAR( _rt_menu_fx, "0", "internal menu channel: 1 main menu, 2 pause menu" ) \
	RT_CVAR( _rt_menu_overlay, "0", "internal sharp menu overlay layer" ) \
	RT_CVAR( rt_killfx_distortion, "1", "enable the kill effect lens pulse" ) \
	RT_CVAR_UI( rt_killfx_lens_strength, "0.12", "kill effect fisheye zoom strength", "Kill Effects", "Lens pulse strength", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_killfx_distortion_duration, "0.08", "kill effect distortion hold time in seconds", "Kill Effects", "Lens pulse hold", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f s" ) \
	RT_CVAR_UI( rt_killfx_distortion_fade_in, "0.025", "kill effect distortion fade-in time in seconds", "Kill Effects", "Lens pulse fade-in", FLOAT, 0.0f, 1.0f, 0.005f, "%.3f s" ) \
	RT_CVAR_UI( rt_killfx_distortion_fade_out, "0.28", "kill effect distortion fade-out time in seconds", "Kill Effects", "Lens pulse fade-out", FLOAT, 0.0f, 2.0f, 0.005f, "%.3f s" ) \
	RT_CVAR( _rt_labcoat, "0", "internal variable; 0 - use default model, 1 - use labcoat (without HEV suit)" ) \
	RT_CVAR( rt_labcoat_force, "0", "1 - force labcoat player model, 2 - force HEV, 0 - auto" ) \
	RT_CVAR( rt_labcoat_model, "rt/valve/models_rt/gordon_scientist.mdl", "path to Gordon's model without the HEV suit" ) \
	RT_CVAR( rt_forcecvars, "1", "force original cvars to be set to be compatible with RT mode: disable culling, no lightmaps" ) \
	RT_CVAR( _rt_chapter, "", "chapter logo name; checking folder: rt/mat/resource/ch/" ) \
	RT_CVAR( _rt_chaptershow, "0", "show chapter logo" ) \
	RT_CVAR( _rt_skipframe, "0", "skip frame for level change" ) \
	RT_CVAR( _rt_dlss_available, "0", "internal variable; for menu" ) \

