"""What can be found out about new places without the game, at the end of every build (join_areas.py) and for any project:

    blender -b work/maps/<map>/joined.blend -P tools/blender/checks.py -- [beginning of names]

Rays from where the player can stand find holes, faces seen from behind and what floats; the rest compares numbers. `made`: the names of the
objects that a script has made. Only these are looked at, the old maps have their own mistakes."""
import collections, time
from kit import *
import kit
FOLIAGE = re.compile(r'leaves|moss|reeds|grass|pads|trees?\b|vine|cable|wire|fence|decal|web|egg|poison', re.I)
GROUND = re.compile(r' (walls|sky|ground|banks|land|cliff|rock|passage|tunnel|channel|strip|invisible walls)\b', re.I)
SHOWN = ('func_wall', 'func_illusionary', 'func_breakable', 'func_door', 'func_door_rotating', 'func_wall_toggle', 'func_detail', 'func_button', 'func_rot_button', 'func_lever', 'func_pushable', 'func_itemslot', 'func_train', 'func_rotating')
WALKERS = re.compile(r'^monster_(?!.*(leech|mosquito|generic|furniture|dead|bat|snark|ichthyosaur|controller|flyer|apache|osprey|barnacle|turret|sentry|miniturret|tripmine|satchel))')
SWITCHES = {'killtarget', 'targetname', 'globalname', 'master'}


def shape(o): return o.type == 'MESH' and len(o.data.polygons) > 0
def seen(o): return shape(o) and o.parent and (not o.get('classname') or o['classname'] in SHOWN)


class Checks:
    def __init__(self, made, ways=(), eyes=(), fine=()):
        self.made = [o for o in OB if o.name in made]; self.found = collections.OrderedDict(); self.fine = list(fine); self.ways = list(ways); self.eyes = [v3(e) for e in eyes]
        P = [v for o in self.made if shape(o) for v in (verts(o).min(0), verts(o).max(0))]; self.lo, self.hi = (np.min(P, 0) - 700, np.max(P, 0) + 700) if P else (np.zeros(3), np.zeros(3))
        self.names = {o.name for o in self.made}; V, F, self.who, self.mat = [], [], [], []; self.polys = {}
        for o in OB:
            if not seen(o): continue
            v = verts(o)
            if (v.max(0) < self.lo).any() or (v.min(0) > self.hi).any(): continue
            self.polys[o.name] = read(o)
            for q in self.polys[o.name]:
                if (q.p.max(0) < self.lo).any() or (q.p.min(0) > self.hi).any() or q.mat in ('null', 'clip', 'aaatrigger', 'trigger'): continue
                k = len(V); V += q.p.tolist(); F.append(list(range(k, k + len(q.p)))); self.who.append(o.name); self.mat.append(q.mat)
        self.all = BVHTree.FromPolygons(V, F) if F else None
        self.floor, _ = tree_of([o for o in OB if o.name in self.polys and o.get('solid', 1) != 0 and o.get('classname', '') not in ('func_illusionary',)])
        self.lakes = [(verts(o).min(0), verts(o).max(0)) for o in OB if o.get('classname') == 'func_water' and shape(o)]

        self.box = {n: (np.min([f.p.min(0) for f in q], 0), np.max([f.p.max(0) for f in q], 0)) for n, q in self.polys.items() if q}

    def say(self, what, text): self.found.setdefault(what, []).append(text)

    # what one sees ---------------------------------------------------------------------------------------------------------
    def places(self):
        """eyes: along the ways, over info_nodes, and on a grid over the new ground"""
        r = list(self.eyes) + [p + UP * 64 for _, w in self.ways for a, b in zip(w, w[1:]) for p in np.linspace(a, b, max(2, int(np.linalg.norm(b - a) / 64)))]
        r += [G(np.array(o.matrix_world.translation)) + UP * 28 for o in self.made if o.get('classname') in ('info_node', 'info_player_start')]
        if not r: return []
        hi = np.max(r, 0)[2] + 40; lo = np.min(r, 0)[2] - 200; near = []
        for o in self.made:                           # new ground nobody has named: only where it is close to a known place and open to it
            if not seen(o): continue
            for q in self.polys.get(o.name, ()):
                c = q.p.mean(0)
                if q.n[2] > .8 and lo < c[2] < hi: near.append(c + UP * 64)
        random.seed(1); random.shuffle(near); known = [Vector(x) for x in r]
        for e in near[:400]:
            for k in sorted(known, key=lambda x: (x - Vector(e)).length)[:3]:
                d = Vector(e) - k
                if 40 < d.length < 700 and self.all.ray_cast(k, d.normalized(), d.length)[0] is None: r.append(e); break
        return r

    def look(self, rays=120000):
        eyes = self.places()
        if not eyes: self.say('no way', 'no way(...) and no info_node: nobody has looked at the place from inside'); return
        g = np.random.default_rng(1); n = max(60, rays // len(eyes)); out, back = collections.Counter(), collections.Counter(); at = {}
        for e in eyes:
            d = g.normal(size=(n, 3)); d[:, 2] *= .7; d /= np.linalg.norm(d, axis=1)[:, None]; s = Vector(e)
            for x in d:
                w = Vector(x); hit, normal, i, _ = self.all.ray_cast(s, w)
                if hit is None:
                    end = v3(*(s + w * 200)); out[tuple(np.round(e).astype(int))] += 1; at.setdefault(tuple(np.round(e).astype(int)), x)
                elif normal.dot(w) > .02 and self.who[i] in self.names and not self.mat[i].startswith(('{', 'sky')):
                    back[self.who[i], self.mat[i]] += 1; at.setdefault((self.who[i], self.mat[i]), hit[:])
        self.rays = n * len(eyes); self.looked = len(eyes)
        for e, k in out.most_common(8): self.say('hole', f'from {e} one sees out of the map, {k} of {n} rays, for example towards {np.round(at[e], 2).tolist()}')
        for (o, m), k in back.most_common(14): self.say('seen from behind', f'{o}, {m}: {k} rays, at {np.round(at[o, m]).astype(int).tolist()}')

    # shapes ----------------------------------------------------------------------------------------------------------------
    def allowed(self, a, b):
        return any((a.startswith(x) and (y == '*' or b.startswith(y))) or (b.startswith(x) and (y == '*' or a.startswith(y))) for x, y in self.fine)

    def crossing(self):
        """things that go into other things. A post in the ground is fine, a sign in a tree is not"""
        T, box = {}, {}
        for o in self.made:
            if o.name in self.polys and not GROUND.search(o.name):
                q = self.polys[o.name]; V, F = [], []
                for f in q: k = len(V); V += f.p.tolist(); F.append(list(range(k, k + len(f.p))))
                T[o.name] = BVHTree.FromPolygons(V, F); a = np.array(V); box[o.name] = a.min(0), a.max(0)
        names = list(T); r = []
        for i, a in enumerate(names):
            for b in names[i + 1:]:
                if (box[a][1] < box[b][0] + 2).any() or (box[b][1] < box[a][0] + 2).any() or self.allowed(a, b) or (FOLIAGE.search(a) and FOLIAGE.search(b)): continue
                pairs = T[a].overlap(T[b])
                if not pairs: continue
                # how deep: corners of the one inside of the other
                deep = 0; where = None
                for x, y in ((a, b), (b, a)):
                    for q in self.polys[x]:
                        for p in q.p:
                            if (p < box[y][0]).any() or (p > box[y][1]).any(): continue
                            near, normal, _, dist = T[y].find_nearest(Vector(p))
                            if dist is not None and (Vector(p) - near).dot(normal) < 0 and dist > deep and T[y].ray_cast(Vector(p), Vector((.13, .21, .97)))[0] is not None and T[y].ray_cast(Vector(p), Vector((.13, .21, -.97)))[0] is not None: deep, where = dist, p
                if deep > 3: r.append((deep, f'{a} is {deep:.0f} units inside of {b} at {np.round(where).astype(int).tolist()}' if where is not None else ''))
        for _, t in sorted(r, reverse=True)[:16]: self.say('goes into', t)
        if len(r) > 16: self.say('goes into', f'... and {len(r) - 16} more')

    def floating(self):
        """a solid thing that touches nothing"""
        for o in self.made:
            if o.name not in self.box or FOLIAGE.search(o.name) or o.get('classname') in ('func_door', 'func_door_rotating', 'func_train', 'func_wall_toggle') or GROUND.search(o.name): continue
            P = np.concatenate([q.p for q in self.polys[o.name]]); lo, hi = P.min(0) - 3, P.max(0) + 3; others = [k for k in self.box if k != o.name]; touch = False
            for k in others:
                if (self.box[k][1] < lo).any() or (self.box[k][0] > hi).any(): continue
                for q in self.polys[k]:
                    if (q.p.max(0) > lo).all() and (q.p.min(0) < hi).all(): touch = True; break
                if touch: break
            if not touch: self.say('floats', f'{o.name} at {np.round(P.mean(0)).astype(int).tolist()} touches nothing')
            elif o.get('solid', 1) != 0:
                low = P[P[:, 2] < P[:, 2].min() + 2]; d = [self.below(p) for p in low]; d = [x for x in d if x is not None]; near = any(self.near(p, o.name) < 4 for p in P[:: max(1, len(P) // 200)])
                if d and min(d) > 4 and not near: self.say('floats', f'{o.name}: {min(d):.0f} units above the ground at {np.round(low.mean(0)).astype(int).tolist()}')

    def near(self, p, name):
        best = 99
        for hit, _, i, dist in self.all.find_nearest_range(Vector(p), 5):
            if self.who[i] != name: best = min(best, dist)
        return best

    def below(self, p):
        hit = self.floor.ray_cast(Vector(p) + Vector((0, 0, .5)), Vector((0, 0, -1)))[0]; return None if hit is None else p[2] - hit[2]

    def textures(self):
        """a picture that jumps at an edge between two faces that lie almost flat, or is stretched"""
        for o in self.made:
            if o.name not in self.polys or re.search('sky|strip', o.name): continue
            edges, jumps, stretched, total = {}, 0, collections.Counter(), 0; at = None
            for q in self.polys[o.name]:
                if q.mat.startswith('{') or q.mat in ('null', 'clip', 'black', 'sky'): continue
                w = SIZE.get(q.mat, (128, 128)); a = q.uv * w; N = len(q.p); n = q.n
                for i in range(N):
                    j = (i + 1) % N; key = tuple(sorted((tuple(np.round(q.p[i] * 2).astype(int)), tuple(np.round(q.p[j] * 2).astype(int))))); flip = tuple(np.round(q.p[i] * 2).astype(int)) != key[0]
                    edges.setdefault((q.mat, key), []).append((n, a[[j, i]] if flip else a[[i, j]], w))
                e = q.p[1:] - q.p[0]; g = a[1:] - a[0]; M = np.linalg.lstsq(e, g, rcond=None)[0]; s = np.linalg.svd(M, compute_uv=False)[:2]; area = np.linalg.norm(np.cross(q.p, np.roll(q.p, -1, 0)).sum(0)) / 2
                if area > 900 and s[1] > 1e-6 and s[0] / s[1] > 3: stretched[q.mat] += area
            for (m, key), e in edges.items():
                if len(e) != 2 or e[0][0] @ e[1][0] < .82 or np.linalg.norm(np.subtract(*key)) / 2 < 24: continue
                total += 1; d = (e[0][1] - e[1][1]) / e[0][2]; d = np.abs(d - np.round(d)) * e[0][2]
                if d.max() > 5: jumps += 1; at = np.mean(key, 0) / 2
            if jumps > 2 and jumps > total * .1: self.say('picture jumps', f'{o.name}: at {jumps} of {total} edges, for example {np.round(at).astype(int).tolist()}')
            for m, a in stretched.items(): self.say('picture stretched', f'{o.name}, {m}: {a:.0f} square units')

    # who and what ----------------------------------------------------------------------------------------------------------
    def free(self, p, half, low, high, own=''):
        for z in np.linspace(low, high, 4):
            for a in np.arange(8) * np.pi / 4:
                hit, _, _, d = self.floor.ray_cast(Vector(p) + Vector((0, 0, z)), Vector((np.cos(a), np.sin(a), 0)), half)
                if hit is not None: return d, z
        return None

    def entities(self):
        have = collections.Counter(o['targetname'] for o in OB if o.get('targetname')); asked = collections.Counter(str(v).split('#')[0] for o in OB for k, v in o.items() if isinstance(v, str) and k != 'targetname'); asked.update(k.split('#')[0] for o in OB if o.get('classname') == 'multi_manager' for k in o.keys())
        P = [v for o in OB if shape(o) and root(o) == (root(self.made[0]) if self.made else '') for v in (verts(o).min(0), verts(o).max(0))]; lo, hi = (np.min(P, 0) - 100, np.max(P, 0) + 100) if P else (self.lo, self.hi)
        for o in self.made:
            c = o.get('classname'); p = kit.number(o); spot = np.round(p).astype(int).tolist()
            if (p < lo).any() or (p > hi).any(): self.say('outside', f'{o.name} at {spot} lies outside of its area')
            if not c: continue
            if WALKERS.match(c) or c == 'scripted_sequence':
                z = [self.below(p + v3(x, y, 20)) for x in (-15, 0, 15) for y in (-15, 0, 15)]
                if None in z: self.say('monster', f'{o.name} at {spot}: no ground below'); continue
                z = np.array(z) - 20
                if WALKERS.match(c):
                    if np.ptp(z) > 6: self.say('monster', f'{o.name} at {spot}: the ground is not flat, {np.ptp(z):.0f} units. Walking monsters get stuck there')
                    if z.min() < 0: self.say('monster', f'{o.name} at {spot}: stands {-z.min():.0f} units in the ground')
                    if z.max() > 40: self.say('monster', f'{o.name} at {spot}: falls {z.max():.0f} units')
                f = self.free(p, 24, 18, 60)
                if f: self.say('monster', f'{o.name} at {spot}: only {f[0]:.0f} units free, {f[1]:.0f} above its feet')
                for a, b in self.lakes:
                    if (p[:2] > a[:2]).all() and (p[:2] < b[:2]).all() and a[2] < p[2] + 60 < b[2]: self.say('monster', f'{o.name} at {spot}: its eyes are under water, it sees nobody on land'); break
            if c.startswith(('trigger_multiple',)) and not o.get('killtarget') and not (o.get('targetname') and asked[o['targetname']]) and not o.get('master'): self.say('never ends', f'{o.name} at {spot}: fires {o.get("target")} again and again, and nothing switches it off')
            if c in ('func_button', 'func_rot_button', 'func_lever') and not float(o.get('speed', 0) or 0) : self.say('button', f'{o.name} at {spot} does not move')
            if c == 'func_button' and int(float(o.get('spawnflags', 0) or 0)) & 1: self.say('button', f'{o.name} at {spot} does not move (flag 1)')
            if c == 'multi_manager':
                n = sum(1 for k in o.keys() if k not in ('classname', 'targetname', 'spawnflags', 'wait', 'angles', 'origin') and not k.startswith('_'))
                if n > 16: self.say('too much', f'{o.name} has {n} targets, the game takes 16')
            if o.get('target') and not have[o['target']] and c != 'info_current': self.say('nobody', f'{o.name} at {spot} calls {o["target"]}, and nobody has that name')
        loud = [(kit.number(o), o) for o in OB if o.get('classname') == 'ambient_generic' and not int(float(o.get('spawnflags', 0) or 0)) & 16]; reach = {1: 400, 2: 700, 4: 1300, 8: 1e6}
        for _, w in self.ways:
            for p in w:
                n = [o.name for q, o in loud if np.linalg.norm(q - p) < max([r for f, r in reach.items() if int(float(o.get('spawnflags', 0) or 0)) & f] or [700])]
                if len(n) > 6: self.say('loud', f'{len(n)} sounds at once at {np.round(p).astype(int).tolist()}'); break

    def lamps(self):
        L = [(o, kit.number(o)) for o in self.made if o.type == 'LIGHT' and o.data.type != 'SUN' and not o.get('_fill')]; bright = re.compile(r'glass5|light|lamp|lite|tube|fire|lava|neon|bulb|screen|window|\+0|~', re.I)
        old = [o.data.energy for o in OB if o.type == 'LIGHT' and o.data.type == 'POINT' and o.parent and o.name not in self.names and not o.get('_fill')]; usual = np.percentile(old, 90) if len(old) > 4 else 40
        fixture = [(q.p.mean(0)) for n in self.polys for q in self.polys[n] if bright.search(q.mat)]; fixture = np.array(fixture) if fixture else np.zeros((0, 3))
        sprites = np.array([kit.number(o) for o in OB if o.get('classname', '').startswith(('env_sprite', 'env_glow', 'env_fire', 'th_buglamp', 'env_beam'))] or np.zeros((0, 3))).reshape(-1, 3)
        for o, p in L:
            if o.data.energy > max(60, usual * 2): self.say('lamp', f'{o.name} at {np.round(p).astype(int).tolist()}: {o.data.energy:.0f} W, nine of ten lamps of the old areas have less than {usual:.0f} W')
            if not ((np.linalg.norm(fixture - p, axis=1) < 56).any() or (np.linalg.norm(sprites - p, axis=1) < 56).any()): self.say('lamp', f'{o.name} at {np.round(p).astype(int).tolist()}: nothing there that could shine')

    # the way ---------------------------------------------------------------------------------------------------------------
    def walk(self):
        """the player's box along the ways, 32 wide, 72 high, steps up to 18"""
        for name, w in self.ways:
            z = w[0][2]
            for a, b in zip(w, w[1:]):
                L = np.linalg.norm((b - a)[:2])
                if L < 1: z = b[2]; continue
                stop = None
                for t in np.arange(0, L + 1, 8) / L:
                    p = a + (b - a) * min(t, 1); g = []
                    for x in (-14, 0, 14):
                        for y in (-14, 0, 14):
                            h = self.floor.ray_cast(Vector((p[0] + x, p[1] + y, z + 34)), Vector((0, 0, -1)))[0]; g.append(-1e9 if h is None else h[2])
                    f = max(g)
                    if f > z + 18.5: stop = f'a step of {f - z:.0f}'
                    elif f < z - 120: stop = 'a deep fall' if f > -1e8 else 'no ground'
                    else:
                        for x, y in ((-15, -15), (15, -15), (15, 15), (-15, 15), (0, 0)):
                            h = self.floor.ray_cast(Vector((p[0] + x, p[1] + y, f + 19)), Vector((0, 0, 1)), 52)
                            if h[0] is not None: stop = f'{self.thing_at(h[0])} {h[0][2] - f:.0f} units above the floor'
                    if stop: self.say('way blocked', f'{name}: {stop} at {np.round(p).astype(int).tolist()} on the way to {np.round(b).astype(int).tolist()}'); break
                    z = f
                z = b[2] if stop else z

    def thing_at(self, p): i = self.all.find_nearest(p)[2]; return self.who[i] if i is not None else 'something'

    def run(self):
        t = time.time()
        if not self.all or not self.made: return self
        for f in (self.walk, self.look, self.crossing, self.floating, self.textures, self.entities, self.lamps): s = time.time(); f(); self.found.setdefault('_', []).append(f'{f.__name__} {time.time() - s:.1f}')
        times = self.found.pop('_'); n = sum(len(x) for x in self.found.values()); lib.say(f'CHECK {len(self.made)} new objects, {getattr(self, "rays", 0)} rays from {getattr(self, "looked", 0)} places: {n or "no"} findings, {time.time() - t:.0f} s ({", ".join(times)})')
        for k, x in self.found.items():
            groups = collections.OrderedDict()
            for i in x: groups.setdefault(re.sub(r'-?\d+', '#', i.split(':')[0].split(' at ')[0]), []).append(i)
            for g in groups.values():
                for i in g[:3]: lib.say(f'CHECK {k}: {i}')
                if len(g) > 3: lib.say(f'CHECK {k}: ... and {len(g) - 3} more like this')
        return self


if __name__ == '__main__':
    begins = sys.argv[sys.argv.index('--') + 1:]; lib.start(); Checks({o.name for o in OB if o.parent and o.name.startswith(tuple(begins))}).run()
