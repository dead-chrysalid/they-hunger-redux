// Renderer cvars of ref_gl, defined once.
//
// RT_CVAR( name, default, description )
// RT_CVAR_UI( name, default, description, category, label, type, minimum, maximum, step, format )
//   type: BOOL, INT, FLOAT or VEC3 ("r g b" string). Entries with UI metadata appear in the
//   developer mode windows by category: "Rendering / *" in Rendering, "Volumetrics" in Atmosphere,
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
	RT_CVAR_UI( rt_volume_type, "1", "0 - none, 1 - volumetric, 2 - distance based", "Volumetrics", "Mode (0 off, 1 volumetric, 2 distance)", INT, 0.0f, 2.0f, 0.05f, NULL ) \
	RT_CVAR_UI( rt_volume_far, "1000", "max distance of scattering volume", "Volumetrics", "Distance", FLOAT, 100.0f, 8000.0f, 5.0f, "%.0f u" ) \
	RT_CVAR_UI( rt_volume_scatter, "1", "density of media", "Volumetrics", "Density", FLOAT, 0.0f, 10.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_volume_ambient, "0.5", "ambient term", "Volumetrics", "Ambient", FLOAT, 0.0f, 4.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_volume_lintensity, "1", "intensity of lights for scattering", "Volumetrics", "Light intensity", FLOAT, 0.0f, 10.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_volume_lassymetry, "0.75", "scaterring phase function assymetry", "Volumetrics", "Phase asymmetry", FLOAT, -1.0f, 1.0f, 0.005f, "%.3f" ) \
	RT_CVAR_UI( rt_volume_illumgrid, "0", "light rasterized particles from the scattering light volume (needs rt_volume_lights > 0)", "Volumetrics", "Light particles from the volume", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_volume_flashes, "0", "muzzle and impact flashes and the flashlight scatter in the volume (with rt_volume_lights > 0)", "Volumetrics", "Flashes and flashlight scatter", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_volume_lights, "2", "scattering light samples per froxel per frame from all lights, 0 - only one volumetric light", "Volumetrics", "Light samples per froxel (0 = one light)", INT, 0.0f, 8.0f, 0.05f, NULL ) \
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
	RT_CVAR_UI( rt_volume_history, "8", "max history length for scaterring accumulation (in frames)", "Volumetrics", "Screen history (frames)", FLOAT, 0.0f, 32.0f, 0.1f, "%.1f" ) \
	RT_CVAR_UI( rt_me_water_r, "200", "water tint Red: what is left of red light after 1 m of water (0..255)", "Rendering / Water", "Water tint red", FLOAT, 0.0f, 255.0f, 1.0f, "%.0f" ) \
	RT_CVAR_UI( rt_me_water_g, "205", "water tint Green: what is left of green light after 1 m of water (0..255)", "Rendering / Water", "Water tint green", FLOAT, 0.0f, 255.0f, 1.0f, "%.0f" ) \
	RT_CVAR_UI( rt_me_water_b, "210", "water tint Blue: what is left of blue light after 1 m of water (0..255)", "Rendering / Water", "Water tint blue", FLOAT, 0.0f, 255.0f, 1.0f, "%.0f" ) \
	RT_CVAR_UI( rt_water_refr_distort, "0.25", "how much the waves bend the view through water (0 flat, 1 as strong as the reflection)", "Rendering / Water", "Refraction wave distortion", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_water_refr_bend, "0.15", "how much the water surface shifts what is under it (0 straight through so aim matches, 1 physical)", "Rendering / Water", "Refraction bend", FLOAT, 0.0f, 1.0f, 0.01f, "%.2f" ) \
	RT_CVAR_UI( rt_bloom, "1", "enable bloom", "Look / Bloom", "Enabled", BOOL, 0.0f, 1.0f, 1.0f, NULL ) \
	RT_CVAR_UI( rt_bloom_intensity, "0.05", "bloom intensity", "Look / Bloom", "Intensity", FLOAT, 0.0f, 1.0f, 0.001f, "%.3f" ) \
	RT_CVAR_UI( rt_bloom_threshold, "4", "bloom threshold", "Look / Bloom", "Threshold", FLOAT, 0.0f, 32.0f, 0.05f, "%.2f" ) \
	RT_CVAR_UI( rt_bloom_emis_mult, "9", "bloom multiplier for emissive", "Look / Bloom", "Emissive multiplier", FLOAT, 0.0f, 32.0f, 0.05f, "%.2f" ) \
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

