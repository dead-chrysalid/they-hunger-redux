"""Decides which map a place comes from when original maps are put together. Used by bsp-to-glb.py.

Around a level change both maps have the same place, and each closes it off a bit further on. The space is divided into cells.
Where the maps are different, cells that touch belong together, and the map that has more to show there gets them: so an end
wall loses against the way on. Where the maps are the same it doesn't matter, and there one can go over into the other.
"""
import numpy as np

SIZE = 16           # of a cell
BLOCK = 4           # where nothing differs, this many cells in each direction go together: that makes straight seams
FIRST, SECOND = 1, 2


class Grid:
    def __init__(self, low, high):
        self.low = np.floor(np.asarray(low) / (SIZE * BLOCK)).astype(int) * BLOCK - BLOCK
        top = np.ceil(np.asarray(high) / (SIZE * BLOCK)).astype(int) * BLOCK + BLOCK
        self.count = top - self.low

    def centres(self, x):
        """The middle of all cells of one layer."""
        yz = np.stack(np.meshgrid(np.arange(self.count[1]), np.arange(self.count[2]), indexing='ij'), -1).reshape(-1, 2)
        return (np.column_stack([np.full(len(yz), x), yz]) + self.low + 0.5) * SIZE

    def cells(self, points):
        return np.floor(np.asarray(points, float) / SIZE + 1e-6).astype(int) - self.low

    def within(self, cells):
        return ((cells >= 0) & (cells < self.count)).all(axis=1)

    def look(self, field, points, other=0):
        """The value of a field at these points."""
        cells = self.cells(points)
        fine = self.within(cells)
        out = np.full(len(cells), other, field.dtype)
        out[fine] = field[tuple(cells[fine].T)]
        return out


def grow(mask):
    """With the cells around it, also at the corners."""
    for axis in range(3):
        wide = mask.copy()
        a, b = [slice(None)] * 3, [slice(None)] * 3
        a[axis], b[axis] = slice(1, None), slice(None, -1)
        wide[tuple(a)] |= mask[tuple(b)]
        wide[tuple(b)] |= mask[tuple(a)]
        mask = wide
    return mask


def groups(mask):
    """Numbers for cells that touch, also at the corners: (cells, number of each)"""
    cells = np.argwhere(mask)
    if not len(cells):
        return cells, np.zeros(0, int)
    index = np.full(mask.shape, -1, np.int32)
    index[tuple(cells.T)] = np.arange(len(cells))
    links = []
    for step in [(x, y, z) for x in (-1, 0, 1) for y in (-1, 0, 1) for z in (0, 1) if (z, y, x) > (0, 0, 0)]:
        there = cells + step
        fine = ((there >= 0) & (there < mask.shape)).all(axis=1)
        j = index[tuple(there[fine].T)]
        links.append(np.column_stack([np.nonzero(fine)[0][j >= 0], j[j >= 0]]))
    links = np.concatenate(links)
    label = np.arange(len(cells))
    while True:
        a, b = label[links[:, 0]], label[links[:, 1]]
        differ = a != b
        if not differ.any():
            break
        links, a, b = links[differ], a[differ], b[differ]
        np.minimum.at(label, np.maximum(a, b), np.minimum(a, b))
        while True:
            next_ = label[label]
            if (next_ == label).all():
                break
            label = next_
    return cells, np.unique(label, return_inverse=True)[1]


def spread(field, steps=None):
    """Cells without a value get that of a neighbour."""
    done = 0
    while (field == 0).any() and (steps is None or done < steps):
        before = field
        for axis in range(3):
            for way in (1, -1):
                a, b = [slice(None)] * 3, [slice(None)] * 3
                a[axis], b[axis] = (slice(1, None), slice(None, -1))[::way]
                empty = (field[tuple(a)] == 0) & (before[tuple(b)] != 0)
                if empty.any():
                    if field is before:
                        field = field.copy()
                    field[tuple(a)][empty] = before[tuple(b)][empty]
        if field is before:
            break
        done += 1
    return field


class Seam:
    """grid, owner: a field with FIRST or SECOND. same: where both are open and look the same. clashes: [(how many cells, corner, corner)] where the maps are in each other's
    way, so that something is seen from behind or closed off"""


def sides(mask):
    """How many of the six neighbours are in the mask."""
    count = np.zeros(mask.shape, np.uint8)
    for axis in range(3):
        a, b = [slice(None)] * 3, [slice(None)] * 3
        a[axis], b[axis] = slice(1, None), slice(None, -1)
        count[tuple(a)] += mask[tuple(b)]
        count[tuple(b)] += mask[tuple(a)]
    return count


def walked(grid, stand, seeds):
    """The cells where a player can be. stand: function of points, does the player fit there? seeds: places where someone is."""
    fits = np.zeros(grid.count, bool)
    for x in range(grid.count[0]):
        fits[x] = stand(grid.centres(x)).reshape(grid.count[1:])
    ground = ~fits
    low = np.zeros(grid.count, bool)        # not higher than a jump over the ground
    for k in range(1, 5):
        low[:, :, k:] |= ground[:, :, :-k]
    low &= fits
    there = np.zeros(grid.count, bool)
    cells = grid.cells(np.concatenate([np.asarray(seeds, float).reshape(-1, 3) + (0, 0, up) for up in (0, 18, 36)]))
    cells = cells[grid.within(cells)]
    there[tuple(cells.T)] = True
    there &= low
    cells, group = groups(low)
    if not len(cells):
        return there
    alive = np.bincount(group, there[tuple(cells.T)]) > 0
    there[tuple(cells[alive[group]].T)] = True
    for k in range(3):                      # down to the feet, and up to the eyes
        there[:, :, :-1] |= there[:, :, 1:]
    return there


def decide(low, high, first, second, differing, walk=None):
    """low, high: where both maps are. first, second: functions of points, is it open there? differing: points in front of
    surfaces that only one of them has. walk: ((stand, seeds) of the first map, the same of the second one), see walked"""
    s = Seam()
    s.grid = g = Grid(low, high)
    a, b = np.zeros(g.count, bool), np.zeros(g.count, bool)
    for x in range(g.count[0]):
        points = g.centres(x)
        a[x], b[x] = first(points).reshape(g.count[1:]), second(points).reshape(g.count[1:])
    only_a, only_b, both = a & ~b, b & ~a, a & b
    owner = np.zeros(g.count, np.uint8)
    owner[only_a], owner[only_b] = FIRST, SECOND
    # with the first map's walls these places would be cut off from what only the second one has, and the other way around
    beside_a, beside_b = sides(only_a), sides(only_b)
    differ = np.zeros(g.count, bool)
    cells = g.cells(differing)
    cells = cells[g.within(cells)]
    differ[tuple(cells.T)] = True
    differ |= (beside_a > 0) | (beside_b > 0)
    differ &= both
    cells, group = groups(differ)
    here = [walked(g, *w) for w in walk] if walk else None
    if len(cells):
        at = tuple(cells.T)
        for_a, for_b = np.bincount(group, beside_a[at]), np.bincount(group, beside_b[at])
        gets_a = for_a >= for_b
        if walk:                            # where a player can walk counts more than what is only seen from afar
            on_a, on_b = (np.bincount(group, (w & both)[at]) for w in here)
            gets_a = np.where(np.maximum(on_a, on_b) >= 4, on_a >= on_b, gets_a)
        owner[at] = np.where(gets_a, FIRST, SECOND)[group]
        if walk:
            # both have ground there: each place comes from the map whose player gets nearer to it
            shared = (np.minimum(on_a, on_b) >= 4)[group]
            if shared.any():
                half = lambda f: f.reshape(g.count[0] // 2, 2, g.count[1] // 2, 2, g.count[2] // 2, 2).any(axis=(1, 3, 5))
                a_, b_ = half(here[0] & ~here[1]), half(here[1] & ~here[0])
                near = spread(np.where(a_ & ~b_, FIRST, np.where(b_ & ~a_, SECOND, 0)).astype(np.uint8), 60)
                place = near[tuple((cells[shared] // 2).T)]
                known = place != 0
                owner[tuple(cells[shared][known].T)] = place[known]
    # what is left of a map between the other one's walls, cut off from the rest of it
    for mine, me, them in ((a, FIRST, SECOND), (b, SECOND, FIRST)):
        cells, group = groups(mine & (owner != them))
        if len(cells):
            size = np.bincount(group)
            edge = ((cells == 0) | (cells == g.count - 1)).any(axis=1)      # goes on outside of the grid
            stays = (np.bincount(group, edge) > 0) | (size >= 4000) | (size == size.max())
            theirs = sides((b if me == FIRST else a) & (owner == them))
            stays |= np.bincount(group, theirs[tuple(cells.T)]) == 0                    # a room of its own
            owner[tuple(cells[~stays[group]].T)] = them
    s.clashes = []
    bad = both & (((owner == FIRST) & (beside_b > 0)) | ((owner == SECOND) & (beside_a > 0)))
    if walk:                                # behind the scenery nobody minds
        bad &= grow(grow((here[0] & (owner != SECOND)) | (here[1] & (owner != FIRST))))
    cells, group = groups(bad)
    if len(cells):
        for i in np.argsort(-np.bincount(group)):
            mine = cells[group == i]
            if len(mine) >= 3:
                s.clashes.append((len(mine), ((mine.min(axis=0) + g.low) * SIZE).tolist(), ((mine.max(axis=0) + g.low + 1) * SIZE).tolist()))
            if len(s.clashes) == 20:
                break
    s.both, s.bad = int(both.sum()), int(bad.sum())
    s.same = both & ~differ
    # everything else is the same in both maps, or closed: in blocks, from the nearest place where they differ
    small = owner.reshape(g.count[0] // BLOCK, BLOCK, g.count[1] // BLOCK, BLOCK, g.count[2] // BLOCK, BLOCK)
    count_a, count_b = (small == FIRST).sum(axis=(1, 3, 5)), (small == SECOND).sum(axis=(1, 3, 5))
    blocks = np.where(count_a + count_b == 0, 0, np.where(count_a >= count_b, FIRST, SECOND)).astype(np.uint8)
    mixed = (count_a > 0) & (count_b > 0)
    wide = lambda f: f.repeat(BLOCK, 0).repeat(BLOCK, 1).repeat(BLOCK, 2)
    full = wide(spread(blocks))
    if mixed.any():                     # cell by cell
        near = spread(owner, BLOCK * 2)
        inside = wide(mixed) & (near != 0)
        full[inside] = near[inside]
    full[owner != 0] = owner[owner != 0]
    s.owner = full
    return s
