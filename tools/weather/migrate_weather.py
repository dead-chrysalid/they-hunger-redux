"""Build rt/data/weather.json (the unified weather system) from the older pieces:

- rt/data/skies.json sky presets -> weathers; their sky-name / "map:" picks -> "skies" / "maps"
- the global fog cvars (rt_volume_*, from <runtime>/HungerRedux/rt.cfg) -> every weather's fog
- rt/data/scenes.json per-map sky / fog values -> that map's adjustments (so each map looks as it
  did), except fog values for maps on a storm weather (the weather's own fog is the point)
- an "original sky" weather (the map's skybox images) as the default for every other map
- the new weathers: "thunderstorm" (re-tuned), "rain", "fog"

usage: python migrate_weather.py <rt dir> <rt.cfg> [--force]
Refuses to overwrite an existing weather.json without --force.
"""
import copy, json, os, re, sys

STORMY = ('thunderstorm', 'rain', 'fog')


def load_jsonc(path):
    return json.loads(re.sub(r'//[^\n]*', '', open(path, encoding='utf-8').read()))


def cvars(cfg):
    out = {}
    for line in open(cfg, encoding='utf-8', errors='replace'):
        m = re.match(r'\s*(rt_\w+)\s+"([^"]*)"', line)
        if m:
            try:
                out[m.group(1)] = float(m.group(2))
            except ValueError:
                pass
    return out


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    force = '--force' in sys.argv
    rt, cfg = args[0], args[1]
    out_path = os.path.join(rt, 'data', 'weather.json')
    if os.path.exists(out_path) and not force:
        sys.exit(out_path + ' exists (use --force)')

    cv = cvars(cfg)
    scale = cv.get('rt_volume_noise_scale', 0.01) or 0.01
    base_fog = {
        'fogDensity': cv.get('rt_volume_scatter', 1.0),
        'fogReach': cv.get('rt_volume_far', 1000.0),
        'fogAmbient': [cv.get('rt_volume_ambient', 0.5)] * 3,
        'fogSkyLight': 0.0,
        'fogLight': cv.get('rt_volume_lintensity', 1.0),
        'fogGlow': cv.get('rt_volume_lassymetry', 0.75),
        'fogSunShafts': cv.get('rt_volume_sun', 1.0),
        'fogPatchiness': cv.get('rt_volume_noise', 0.5),
        'fogPatchSize': 1.0 / scale,
        'fogDrift': cv.get('rt_volume_noise_speed', 0.05) / scale,
        'fogGround': 0.0,
        'fogGroundHeight': 96.0,
        'fogIndoor': 1.0,
    }

    skies = load_jsonc(os.path.join(rt, 'data', 'skies.json'))
    presets = {p['name']: p for p in skies['presets']}
    weathers, sky_names, maps = [], {}, {}
    for p in skies['presets']:
        w = {k: v for k, v in p.items() if k != 'skies'}
        w.update(copy.deepcopy(base_fog))
        weathers.append(w)
        for s in p.get('skies', []):
            l = s.lower()
            if l.startswith('map:'):
                maps.setdefault(l[4:], {'weather': '', 'adjust': {}})['weather'] = p['name']
            else:
                sky_names[l] = p['name']

    # the map's own skybox, for every map no preset picks
    original = dict(copy.deepcopy(presets.get('cloudy night', skies['presets'][0])))
    original.pop('skies', None)
    original.update(copy.deepcopy(base_fog))
    original['name'] = 'original sky'
    original['skyMode'] = 'skybox'
    weathers.insert(0, original)

    def put(name, w):
        for i, x in enumerate(weathers):
            if x['name'] == name:
                weathers[i] = w
                return
        weathers.append(w)

    night = copy.deepcopy(presets.get('thunderstorm', original))
    night.pop('skies', None)

    storm = copy.deepcopy(night)
    storm.update({
        'name': 'thunderstorm', 'skyMode': 'procedural',
        'rain': 0.85, 'rainKind': 0.0, 'rainAngle': 18.0, 'rainLength': 1.0, 'rainBrightness': 1.0, 'rainWetness': 1.0, 'rainSplashes': 1.0,
        'rainRipples': 1.0, 'rainHaze': 0.8,
        'lightning': 0.6, 'lightningBrightness': 7.0, 'lightningColor': [0.72, 0.8, 1.0], 'stormWind': 0.8,
        'sunTint': [0.8, 0.86, 1.0], 'sunStrength': 0.55,
        'fogDensity': 1.3, 'fogReach': 2500.0, 'fogAmbient': [0.2, 0.21, 0.25], 'fogSkyLight': 10.0,
        'fogLight': 0.8, 'fogGlow': 0.6, 'fogSunShafts': 0.5, 'fogPatchiness': 0.55, 'fogPatchSize': 280.0,
        'fogDrift': 70.0, 'fogGround': 1.5, 'fogGroundHeight': 110.0, 'fogIndoor': 0.35,
        'fogHorizon': 1.0, 'fogZenith': 0.3, 'fogFade': 0.35,
    })
    put('thunderstorm', storm)

    rain = copy.deepcopy(storm)
    rain.update({
        'name': 'rain',
        'clouds': 0.9, 'cloudSpeed': 0.008, 'cloudStretch': 2.2, 'cloudColor': [0.02, 0.023, 0.028],
        'rain': 0.6, 'rainKind': 1.0, 'rainAngle': 8.0, 'rainHaze': 0.4, 'rainLength': 1.0,
        'lightning': 0.0, 'stormWind': 0.15,
        'sunStrength': 0.7, 'fogAmbient': [0.22, 0.23, 0.27],
        'fogDensity': 1.1, 'fogSkyLight': 10.0, 'fogPatchiness': 0.45, 'fogPatchSize': 350.0, 'fogDrift': 22.0,
        'fogGround': 1.0, 'fogGroundHeight': 90.0, 'fogIndoor': 0.4,
    })
    put('rain', rain)

    dz = copy.deepcopy(rain)
    dz.update({
        'name': 'drizzle', 'rainKind': 2.0, 'rainAngle': 12.0, 'rain': 0.8, 'rainHaze': 1.3, 'rainWetness': 0.6,
        'rainSplashes': 0.0, 'rainRipples': 0.8, 'stormWind': 0.08, 'sunStrength': 0.6, 'clouds': 1.0,
        'cloudSoftness': 0.7, 'fogDensity': 1.6, 'fogGround': 2.0, 'fogGroundHeight': 120.0, 'fogPatchiness': 0.55,
        'fogPatchSize': 400.0, 'fogDrift': 10.0,
    })
    put('drizzle', dz)

    fog = copy.deepcopy(night)
    fog.update({
        'name': 'fog', 'skyMode': 'procedural',
        'zenith': [0.012, 0.013, 0.016], 'horizon': [0.035, 0.037, 0.042], 'horizonSharpness': 0.35,
        'clouds': 1.0, 'cloudSpeed': 0.003, 'cloudColor': [0.025, 0.027, 0.032], 'cloudLit': [0.05, 0.055, 0.065],
        'cloudSoftness': 0.8, 'stars': 0.0, 'bodyIntensity': 0.4, 'bodyHalo': 2.5,
        'rain': 0.0, 'lightning': 0.0, 'stormWind': 0.05,
        'sunTint': [0.85, 0.9, 1.0], 'sunStrength': 0.45,
        'fogDensity': 2.2, 'fogReach': 2500.0, 'fogAmbient': [0.09, 0.095, 0.105], 'fogSkyLight': 7.0,
        'fogLight': 1.2, 'fogGlow': 0.8, 'fogSunShafts': 1.6, 'fogPatchiness': 0.75, 'fogPatchSize': 420.0,
        'fogDrift': 16.0, 'fogGround': 5.0, 'fogGroundHeight': 150.0, 'fogIndoor': 0.25,
        'fogHorizon': 1.0, 'fogZenith': 0.85, 'fogFade': 0.5,
    })
    put('fog', fog)

    # per-map sky / fog values -> adjustments
    scenes = load_jsonc(os.path.join(rt, 'data', 'scenes.json'))
    to_field = {
        'sky': 'skyIntensity', 'scatter': 'fogDensity', 'volumeFar': 'fogReach', 'volumeAssymetry': 'fogGlow',
        'volumeLightMultiplier': 'fogLight', 'volumeAmbient': 'fogAmbient',
    }
    for e in scenes.get('array', []):
        name = e.get('sceneName', '').lower()
        if not name:
            continue
        entry = maps.get(name, {'weather': '', 'adjust': {}})
        stormy = entry['weather'] in STORMY
        for k, f in to_field.items():
            if k not in e:
                continue
            if stormy and f != 'skyIntensity':
                continue
            v = e[k]
            entry['adjust'][f] = [float(x) for x in v] if isinstance(v, list) else [float(v)]
        if entry['weather'] or entry['adjust']:
            maps[name] = entry

    out = {
        'version': 1,
        'defaultWeather': 'original sky',
        'skies': dict(sorted(sky_names.items())),
        'maps': dict(sorted(maps.items(), key=lambda kv: (len(kv[0]), kv[0]))),
        'weathers': weathers,
    }
    with open(out_path, 'w', encoding='utf-8') as f:
        json.dump(out, f, indent=2)
    print('wrote', out_path, '-', len(weathers), 'weathers,', len(maps), 'maps')
    for n, m in out['maps'].items():
        if m['weather']:
            print(' ', n, '->', m['weather'], '(%d adjustments)' % len(m['adjust']))


if __name__ == '__main__':
    main()
