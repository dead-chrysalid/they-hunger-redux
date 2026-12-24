"""Reads the original GoldSrc .mdl files into plain arrays (bind-pose world space)."""
import os
import sys

import numpy as np

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "viewmodels"))
import goldsrc_mdl as g  # noqa: E402

HERE = os.path.dirname(os.path.abspath(__file__))
CONTENT = os.path.normpath(os.environ.get("HUNGER_CONTENT") or os.path.join(HERE, "..", "..", "repos", "content"))      # a worktree has none of its own
SRC = os.path.join(CONTENT, ".workspace", "modelsrc", "mobs", "source")


def texture_rgb(tex):
    pal = np.frombuffer(tex.palette, np.uint8).reshape(256, 3)
    return pal[np.frombuffer(tex.pixels, np.uint8).reshape(tex.height, tex.width)]


class Source:
    def __init__(self, filename):
        path = os.path.join(SRC, filename)
        m = self.model = g.read_mdl(path)
        if not m.textures:  # textures live in <name>T.mdl
            t = g.read_mdl(path[:-4] + "T.mdl")
            m.textures, m.skinfamilies = t.textures, t.skinfamilies
        self.textures = [texture_rgb(t) for t in m.textures]
        self.bones = [b.name for b in m.bones]
        self.parents = [b.parent for b in m.bones]
        # corners, not welded: position in bone space, bone, uv, texture, part
        pos, bone, nrm, uv, tex, part = [], [], [], [], [], []
        for pi, bp in enumerate(m.bodyparts):
            for mesh in bp.models[0].meshes:
                ti = m.skinfamilies[0][mesh.skinref]
                T = m.textures[ti]
                for tri in mesh.triangles:
                    for v in tri:
                        pos.append(v.pos); bone.append(v.bone); nrm.append(v.normal)
                        uv.append((v.s / T.width, v.t / T.height))
                    tex.append(ti); part.append(pi)
        self.cpos, self.cbone = np.array(pos, float), np.array(bone)
        self.cnrm = np.array(nrm, float)
        self.uv = np.array(uv, float).reshape(-1, 3, 2)
        self.tex, self.part = np.array(tex), np.array(part)

    def world(self, seq=None, frame=0):
        pose = self.model.bind_pose() if seq is None else self.model.sequences[seq].frames[0][frame]
        return np.array(self.model.world_transforms(pose))

    def verts(self, world):
        M = world[self.cbone]
        return np.einsum("nij,nj->ni", M[:, :3, :3], self.cpos) + M[:, :3, 3]

    @property
    def tris(self):
        return np.arange(len(self.cpos)).reshape(-1, 3)

    def skeleton_lines(self, world, color=(90, 255, 120)):
        return [(world[p][:3, 3], world[i][:3, 3], color) for i, p in enumerate(self.parents) if p >= 0]
