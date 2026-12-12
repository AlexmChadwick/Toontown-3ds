#!/usr/bin/env python3
"""Bake all supported streets and playgrounds to self-contained .tz files.

.venv/bin/python -I tools/pipeline/bake_street.py [--zone 2100|2000|all] [--preview]
Outputs: sdmc-out/3ds/toontown3ds/data/zones/{2100,2000}.tz + budget JSON.
No source assets or existing pipeline files are modified. Use <=4 encoder threads.
"""
import argparse
import json
import math
import os
from pathlib import Path
import sys
sys.dont_write_bytecode = True
import tempfile

os.environ['TT_ETC1_THREADS'] = '3'
os.environ['OPENBLAS_NUM_THREADS'] = '1'
os.environ['OMP_NUM_THREADS'] = '1'
os.environ['VECLIB_MAXIMUM_THREADS'] = '1'
os.environ['MKL_NUM_THREADS'] = '1'
HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
ROOT = HERE.parent.parent
import sign_text


# Near atlas matches source/render/quality.h: sharp ground and props up close.
# The far LOD is a coarse vertex-coloured mesh. Alpha-cut hill cards keep their
# texture: a corner sample of those is a flat green quad. Playground vis
# (--distance 760) plus a 78-unit margin covers the New 3DS draw distance.
# --grid-size is a floor; the baker raises it until the far view fits DRAW_CAP.
# Cog HQs still use the shared 64px atlas (street_atlas.build).
SHARED_NEAR_ATLAS = dict(tile=64, gutter=8, standalone_size=256, mip_levels=3, large_ground=True)
# NEAR_SHARPEN opts a zone into a bounded unsharp mask on resampled near tiles
# (radius px, percent, threshold, clamp). The clamp uses the local range of a
# bilinear resample (QA-20261119-84). TTC keeps a two-texel margin around cutout
# edges. Donald's Dock and TTC recover prop detail under QA-20261119-168.
# TT_ATLAS_SHARPEN=r,p[,t[,c[,cutout]]] overrides the per-zone tile setting.
# 0,0 turns off both the tile and standalone ground filters.
NEAR_ATLAS = dict(density=0.5, gutter=8, standalone_size=256, mip_levels=4, large_ground=True)
NEAR_SHARPEN = {1000: (1.0, 400.0, 0.0, 1.0),
                2000: (1.0, 400.0, 0.0, 1.0, 2),
                2100: (1.0, 150.0, 0.0, 1.0)}
NEAR_GROUND_SHARPEN = {2000: (1.0, 150.0, 0.0, 1.0)}


def near_sharpen(zone_id):
    if os.environ.get('TT_ATLAS_SHARPEN'):
        return tuple(map(float, os.environ['TT_ATLAS_SHARPEN'].split(',')))
    return NEAR_SHARPEN.get(zone_id)


OLD_LOD_NEAR = 160.0
NEW_LOD_NEAR = 260.0
# render/quality.h lodMust (Old, New): upgraded first, still inside DRAW_CAP.
LOD_MUST = {OLD_LOD_NEAR: 48.0, NEW_LOD_NEAR: 64.0}


# Sizes the baker may raise a playground or Cog HQ to. --grid-size is the floor:
# a zone whose far view exceeds the draw cap is rebinned until it fits.
GRID_LADDER = (96, 128, 160, 192, 256, 320, 384, 512)


class FarBudgetError(ValueError):
    def __init__(self, tris, draws):
        super().__init__(f'far LOD cannot meet budgets: {tris} triangles, {draws} draws')
        self.tris = tris
        self.draws = draws


def grid_ladder(start):
    """Grid sizes to try, beginning at start and then the coarser rungs above it."""
    start = float(start)
    sizes = [float(s) for s in GRID_LADDER if s >= start - 1e-3]
    if not sizes or abs(sizes[0] - start) > 1e-3:
        sizes = [start] + [float(s) for s in GRID_LADDER if s > start + 1e-3]
    return sizes


def _far_draws(batches):
    """Draws after far batches that share a texture, blend and cull are merged."""
    return len({(b.texture, b.blend, b.two_sided) for b in batches})


# A silhouette card piece spans at least this many texels of its 32px sample.
CARD_TEXELS = 4


def _silhouette_card(image, verts, wrap_u=False):
    """A backdrop hill card: one alpha-cut picture stretched over a huge quad.

    Sampling a corner texel paints the whole quad, and the alpha test then cuts
    a straight edge through it. That is the flat bright-green slab. The real
    texture has to stay. A card made of a strip of quads (Acorn Acres' rock and
    hedge backdrops) has pieces spanning a fifth of the picture; each piece is
    tested on its own, so it only has to span CARD_TEXELS of the 32px sample.
    Tested against half the picture, those pieces went flat grey: a spike on the
    rock behind the Donald's Dock tunnel and a gap where the corners were clear.
    With `wrap_u` (the source texture repeats in u) an upright strip may repeat
    along u: Bossbot HQ's CogHedgeFar2 hedges (u up to 15 repeats, 30 to 80 units
    tall) have clear sky above the leaves, so as vertex colour they became opaque
    black slabs over the far hedge line.
    """
    import numpy as np
    alpha = image[:, :, 3]
    if int(alpha.min()) > 16:
        return False
    uv = verts[:, 3:5]
    if float(uv[:, 1].min()) < -0.05 or float(uv[:, 1].max()) > 1.05:
        return False
    if float(uv[:, 0].min()) < -0.05 or float(uv[:, 0].max()) > 1.05:
        if not wrap_u:
            return False
        tri = verts.reshape(-1, 3, 9)[:, :, :3]
        n = np.cross(tri[:, 1] - tri[:, 0], tri[:, 2] - tri[:, 0])
        length = np.linalg.norm(n, axis=1)
        if np.any(length < 1e-9) or np.any(np.abs(n[:, 2]) / length > 0.5):
            return False  # ground-like: stays coloured
    if float(np.ptp(uv, axis=0).max()) * max(alpha.shape) < CARD_TEXELS:
        return False
    tri = verts.reshape(-1, 3, 9)
    edges = np.linalg.norm(np.stack((tri[:, 1, :3] - tri[:, 0, :3], tri[:, 2, :3] - tri[:, 1, :3],
                                     tri[:, 0, :3] - tri[:, 2, :3])), axis=2)
    return float(edges.max()) >= 32.0


def _shadow_card(image):
    """A blended drop shadow: every texel that shows is near black.

    The far mesh has no blending (its detail page is alpha tested), so a shadow
    there is a solid black patch or nothing. Ground shadows (alpha 0.5) already
    vanished; Toon HQ's shadow under the hat brim (hqTT shadow/o92_1, full alpha)
    sits behind the arch, and voxel-snapped in front of it, it was a black wedge
    across the HEAD QUARTERS sign. Past lodNear a shadow is dropped instead.
    """
    import numpy as np
    if image is None:
        return False
    shown = image[:, :, 3] > 64
    return bool(shown.any()) and int(image[:, :, :3][shown].max()) < 48


def _far_image(sources, cache, index, images):
    if index in cache:
        return cache[index]
    if images is not None and index in images:
        cache[index] = images[index]
        return cache[index]
    import street_atlas
    image, _, _ = street_atlas.texture_pixels(sources[index], 32)
    cache[index] = image
    return image


def _far_texel(image, uv, mips_cache, key):
    """Per-vertex colour that reads like the near mesh seen from far away.

    The corner texel of a big face is often its border (the TTC tunnel rock went
    flat beige). Each vertex samples bilinearly, with wrap, a quarter of the way
    toward the triangle's UV centroid, on the mip where the triangle spans about
    four texels. A coarser mip mixed in the neighbouring art of a palette page
    and the far tunnel rock went brown.
    """
    import numpy as np
    if key not in mips_cache:
        levels = [image.astype(np.float64)]
        while min(levels[-1].shape[:2]) > 1:
            a = levels[-1]
            h, w = a.shape[0] // 2 * 2, a.shape[1] // 2 * 2
            a = a[:h, :w]
            levels.append((a[0::2, 0::2] + a[1::2, 0::2] + a[0::2, 1::2] + a[1::2, 1::2]) / 4)
        mips_cache[key] = levels
    levels = mips_cache[key]
    extent = float(np.ptp(uv, axis=0).max()) * max(image.shape[:2])
    level = int(np.clip(np.floor(np.log2(max(extent / 4.0, 1.0))), 0, len(levels) - 1))
    uv = uv.mean(axis=0) + (uv - uv.mean(axis=0)) * 0.75
    img = levels[level]
    h, w = img.shape[:2]
    out = np.empty((len(uv), 4))
    for k, (u, v) in enumerate(uv):
        x = (u % 1.0) * w - 0.5
        y = (1.0 - (v % 1.0)) * h - 0.5
        x0, y0 = int(np.floor(x)), int(np.floor(y))
        fx, fy = x - x0, y - y0
        c = 0.0
        for dy, wy in ((0, 1 - fy), (1, fy)):
            for dx, wx in ((0, 1 - fx), (1, fx)):
                c = c + img[(y0 + dy) % h, (x0 + dx) % w] * (wx * wy)
        out[k] = c
    return out


# A repeating far cutout gets its own wrapping copy (build_far_atlas), so repeats
# cost no triangles; this cap only bounds how hard a 32px copy is minified. The TTC
# fence (wall_fence_wood, 2 to 12 repeats per face, alpha test) went flat salmon as
# vertex colour on Old 3DS past 160, and hedges lost their leafy top edge.
FAR_DETAIL_REPEATS = 32


def _far_detail(image, b, tri, sources=None):
    """A far triangle that must keep its texture: an alpha cutout or a decal.

    A corner texel of a cutout (balloons, flowers, leaves) is usually clear, so a
    vertex-coloured copy vanishes under the alpha test. A decal (window, door,
    shop sign) sampled at its corners is a flat frame-coloured patch. Unit UVs
    qualify. A wall-like alpha-tested or blended face that repeats does too (fences,
    hedges): it keeps a wrapping texture. Ground-like faces stay coloured (big and
    flat at range); repeating decals are dropped (a flat patch would cover the wall).
    """
    import numpy as np
    import ttm
    import street_atlas
    if image is None:
        return False
    uv = tri[:, 3:5]
    if float(uv.min()) >= -0.01 and float(uv.max()) <= 1.01:
        return bool(b.layer) or (b.blend != ttm.BLEND_OPAQUE and int(image[:, :, 3].min()) <= 16)
    if b.layer or b.blend == ttm.BLEND_OPAQUE or sources is None or not isinstance(sources, (list, tuple)):
        return False
    p = tri[:, :3]
    n = np.cross(p[1] - p[0], p[2] - p[0])
    length = float(np.linalg.norm(n))
    if length < 1e-9 or abs(n[2]) / length > 0.8:
        return False
    xr, yr = street_atlas.tile_ranges(tri, sources[b.texture])
    return len(xr) * len(yr) <= FAR_DETAIL_REPEATS


# An up-facing far face smaller than this (square units) still keeps its texture:
# Toon HQ's hat brim (red / yellow stripes) went flat orange as vertex colour.
FAR_BODY_FLAT_AREA = 40.0

# Repeat copies (u x v) a far body face may span: its tile holds that many copies of
# the texture (build_far_bodies), so the face keeps its own triangles and draw.
# Lawbot HQ's window facades (2 x 2) and marble ledges (14 x 1) were dark slabs.
# Those tiles take FAR_UNROLL_DENSITY of the far body texel density: at full density
# Lawbot's yard-wide view held 4.4 MB of far pages, over FAR_BODY_TEXTURE_CAP.
FAR_BODY_REPEATS = 16
FAR_UNROLL_DENSITY = 0.5


def _far_body(sources, image, b, tri, repeats=FAR_BODY_REPEATS):
    """A far wall, roof or landmark face that keeps a small cropped texture.

    Vertex colour turned the TTC tunnel rock, Toon Hall and the shop fronts into
    flat patches on Old 3DS past 160. Ground-like faces (|normal z| > 0.8) stay
    coloured: they are big and already flat at that range. A face may cross up to
    FAR_BODY_REPEATS texture repeats: its tile unrolls them (clipping the repeats
    instead pushed TTC past the far triangle budget). Small up-facing faces (brims,
    awning tops) are not ground.
    """
    import numpy as np
    import ttm
    import street_atlas
    if image is None or sources is None or not isinstance(sources, (list, tuple)) or b.layer:
        return False
    if b.blend == ttm.BLEND_ALPHA:
        return False
    if b.blend == ttm.BLEND_ALPHA_TEST and int(image[:, :, 3].min()) <= 16:
        return False
    p = tri[:, :3]
    n = np.cross(p[1] - p[0], p[2] - p[0])
    length = float(np.linalg.norm(n))
    if length < 1e-9 or (abs(n[2]) / length > 0.8 and length > 2 * FAR_BODY_FLAT_AREA):
        return False
    return _unroll_key(sources[b.texture], tri, repeats) is not None


def _unroll_key(tex, tri, repeats=FAR_BODY_REPEATS):
    """(first u copy, first v copy, u copies, v copies) of a far body face, or None
    when it spans more than `repeats` copies or leaves a clamped texture."""
    import street_atlas
    xr, yr = street_atlas.tile_ranges(tri, tex)
    for r, wrap in ((xr, tex.getWrapU()), (yr, tex.getWrapV())):
        if wrap != tex.WM_repeat and len(r) != 1:
            return None
    if len(xr) * len(yr) > repeats:
        return None
    return xr.start, yr.start, len(xr), len(yr)


class _Unrolled:
    """A far body source holding u x v copies of a repeating texture (clamped)."""
    from panda3d.core import SamplerState as _S
    WM_repeat = _S.WM_repeat

    def __init__(self, tex, nu, nv, image):
        self.this, self.image, self.density = 0, image, FAR_UNROLL_DENSITY
        self.name = f'{tex.getName()}_x{nu}x{nv}'

    def getWrapU(self):
        return self._S.WM_clamp

    getWrapV = getWrapU

    def getName(self):
        return self.name


def _unroll_far_bodies(sources, chunks):
    """Sources and chunks where each far body face that crosses texture repeats points
    at an unrolled copy of its texture (_Unrolled), its UVs moved into 0..1."""
    import numpy as np
    import ttm
    import street_atlas
    from PIL import Image
    extra, index, cache = [], {}, street_atlas._SourceCache(sources)
    out = []
    for batches in chunks:
        groups = {}
        for b in batches:
            tris = np.asarray(b.verts, dtype=np.float64)[np.asarray(b.indices, dtype=np.int64)].reshape(-1, 3, 9)
            for tri in tris:
                u0, v0, nu, nv = _unroll_key(sources[b.texture], tri)
                tex = b.texture
                if nu > 1 or nv > 1:
                    key = (b.texture, nu, nv)
                    if key not in index:
                        src = cache.get(b.texture)
                        h, w = src.shape[:2]
                        cw, ch = max(8, min(w, 1024 // nu)), max(8, min(h, 1024 // nv))
                        one = src if (cw, ch) == (w, h) else np.asarray(
                            Image.fromarray(src, 'RGBA').resize((cw, ch), Image.BOX))
                        index[key] = len(sources) + len(extra)
                        extra.append(_Unrolled(sources[b.texture], nu, nv, np.tile(one, (nv, nu, 1))))
                    tex = index[key]
                    tri = tri.copy()
                    tri[:, 3] = (tri[:, 3] - u0) / nu
                    tri[:, 4] = (tri[:, 4] - v0) / nv
                groups.setdefault((tex, bool(b.two_sided)), []).append(tri)
        out.append([ttm.Batch(tex, ttm.BLEND_OPAQUE, two, 0, 0, np.concatenate(parts).reshape(-1, 9),
                              np.arange(3 * len(parts), dtype=np.int64))
                    for (tex, two), parts in sorted(groups.items())])
    return list(sources) + extra, out


# Far body pages: past lodNear (160 on Old 3DS) a texel per two screen pixels is
# 0.5 * 384 / 160 = 1.2 texels per world unit. Two mips stop minified tiles from
# shimmering; one opaque ETC1 page per chunk costs about one draw.
FAR_BODY_ATLAS = dict(density=0.5, gutter=2, mip_levels=2, view_near=160.0, view_far=160.0,
                      large_ground=False, pages=((64, 64), (128, 64), (128, 128), (256, 128), (256, 256),
                                                 (512, 256), (512, 512)), name='far_body')


def build_far_bodies(sources, chunks):
    """Per-chunk opaque pages for the textured far faces (_far_body), and each page's
    white texel (page, u, v) or None."""
    import street_atlas
    if not any(chunks):
        return [[] for _ in chunks], [[] for _ in chunks], [None for _ in chunks]
    sources, chunks = _unroll_far_bodies(sources, chunks)
    textures, batches, stats = street_atlas.build_local(sources, chunks, white=True, **FAR_BODY_ATLAS)
    return textures, batches, [s['white'] for s in stats]


def merge_white(colored, bodies, whites):
    """Move each chunk's vertex-coloured opaque one-sided far faces onto its body page's
    white texel, so textured far bodies cost no draw of their own. Lawbot HQ, Bossbot
    HQ and Acorn Acres sat at the draw cap, so their far buildings were flat colour."""
    import numpy as np
    import ttm
    out_c, out_b = [], []
    for batches, body, white in zip(colored, bodies, whites):
        if white is None:
            out_c.append(batches)
            out_b.append(body)
            continue
        page, u, v = white
        flat = [b for b in batches if b.texture is None and b.blend == ttm.BLEND_OPAQUE and not b.two_sided]
        if not flat:
            out_c.append(batches)
            out_b.append(body)
            continue
        parts = []
        for b in flat:
            vs = np.asarray(b.verts, dtype=np.float64)[np.asarray(b.indices, dtype=np.int64)].copy()
            vs[:, 3], vs[:, 4] = u, v
            parts.append(vs)
        rest = [b for b in body if (b.texture, b.blend, bool(b.two_sided)) == (page, ttm.BLEND_OPAQUE, False)]
        for b in rest:
            parts.append(np.asarray(b.verts, dtype=np.float64)[np.asarray(b.indices, dtype=np.int64)])
        block = np.concatenate(parts)
        merged = [b for b in body if b not in rest]
        for start in range(0, len(block), ttm.MAX_BATCH_VERTS):
            vs = block[start:start + ttm.MAX_BATCH_VERTS]
            merged.append(ttm.Batch(page, ttm.BLEND_OPAQUE, False, 0, 0, vs, np.arange(len(vs), dtype=np.int64)))
        out_c.append([b for b in batches if not any(b is f for f in flat)])
        out_b.append(merged)
    return out_c, out_b


# Far body pages a worst view may hold when bodies are kept without decals (bytes).
# Old 3DS retains 6 MiB of zone textures; the near meshes in view need the rest.
FAR_BODY_TEXTURE_CAP = 3 << 20


def far_texture_worst(chunks, pages):
    """The largest sum of per-chunk far page bytes over any vis set."""
    sizes = [sum(len(t.data) for t in p) for p in pages]
    return max((sum(sizes[j] for j in c['vis']) for c in chunks), default=0)


def _colorize_far(sources, chunks, images=None, details=False, with_bodies=False, bodies_only=False,
                 repeats=FAR_BODY_REPEATS):
    """Bake far triangles to vertex colour, but keep alpha-cut hill cards textured.

    Everything else samples the texel at the corner (32px) and drops the page.
    With details, cutouts and decals with unit UVs stay textured instead, as
    batches on their source texture ids for build_far_atlas; other decals drop.
    Without it decals are already gone. `images` injects arrays in tests; keys are
    texture ids. Kept cards still carry the source texture id. encode_far_pages
    remaps it. Returns (chunks, kept card triangles, per-chunk detail batches).
    bodies_only keeps the far bodies but no cutout or decal pages.
    """
    import numpy as np
    import ttm
    import street_atlas
    from panda3d.core import SamplerState
    cache = {}
    mips_cache = {}
    result = []
    extra = []
    bodies = []
    kept = 0
    for batches in chunks:
        groups = {}
        cards = {}
        detail = {}
        body = {}
        for b in batches:
            if b.indices is None or len(b.indices) < 3:
                continue
            if b.blend == ttm.BLEND_ALPHA and b.texture is not None and _shadow_card(
                    _far_image(sources, cache, b.texture, images)):
                continue
            tris = np.asarray(b.verts, dtype=np.float64)[np.asarray(b.indices, dtype=np.int64)]
            tris = tris.reshape(-1, 3, 9)
            image = _far_image(sources, cache, b.texture, images) if b.texture is not None else None
            wrap_u = (image is not None and isinstance(sources, (list, tuple))
                      and getattr(sources[b.texture], 'getWrapU', lambda: None)() == SamplerState.WM_repeat)
            colored = []
            for tri in tris:
                if (image is not None and b.blend == ttm.BLEND_ALPHA_TEST
                        and _silhouette_card(image, tri.reshape(-1, 9))):
                    cards.setdefault((b.texture, bool(b.two_sided), ttm.BLEND_ALPHA_TEST), []).append(tri.copy())
                    continue
                if (details and b.blend == ttm.BLEND_ALPHA and not b.layer
                        and _soft_card(image, tri[:, 3:5])):
                    cards.setdefault((b.texture, bool(b.two_sided), ttm.BLEND_ALPHA), []).append(tri.copy())
                    continue
                if details and not bodies_only and _far_detail(image, b, tri.reshape(-1, 9), sources):
                    detail.setdefault((b.texture, b.blend, bool(b.two_sided), int(b.layer)), []).append(tri.copy())
                    continue
                if details and _far_body(sources, image, b, tri, repeats):
                    body.setdefault((b.texture, bool(b.two_sided)), []).append(tri.copy())
                    continue
                # Only what would otherwise go flat: the detail page already wraps
                # repeating fences and hedges without a draw of its own.
                if (wrap_u and b.blend == ttm.BLEND_ALPHA_TEST
                        and _silhouette_card(image, tri.reshape(-1, 9), wrap_u)):
                    cards.setdefault((b.texture, bool(b.two_sided), ttm.BLEND_ALPHA_TEST), []).append(tri.copy())
                    continue
                if b.layer:
                    continue  # a repeating decal: a flat patch would cover its wall
                verts = tri.reshape(-1, 9).copy()
                if image is not None:
                    verts[:, 5:9] *= _far_texel(image, verts[:, 3:5], mips_cache, b.texture) / 255.0
                verts[:, 3:5] = 0.0
                np.clip(verts[:, 5:9], 0.0, 1.0, out=verts[:, 5:9])
                colored.append(verts)
            blend = b.blend
            if colored and blend == ttm.BLEND_ALPHA_TEST:
                # A coloured alpha-test triangle is a solid patch or nothing: under the
                # 0.5 test it shows where its corners are opaque. As opaque it shares
                # the opaque draw instead of costing one more.
                tri_alpha = np.stack(colored).reshape(-1, 3, 9)[:, :, 8].mean(axis=1)
                colored = [v for v, a in zip(colored, tri_alpha) if a >= 0.5]
                for v in colored:
                    v[:, 8] = 1.0
                blend = ttm.BLEND_OPAQUE
            if colored:
                groups.setdefault((blend, bool(b.two_sided)), []).extend(colored)
        # Like the near atlas. A plain far mesh folds too: a separate two-sided draw per
        # chunk put Lawbot HQ and Acorn Acres one draw over the cap at every finer voxel.
        street_atlas.fold_two_sided(groups, 1)
        merged = []
        for (blend, two), parts in sorted(groups.items(), key=lambda kv: (kv[0][0], kv[0][1])):
            block = np.concatenate(parts)
            for start in range(0, len(block), ttm.MAX_BATCH_VERTS):
                vs = block[start:start + ttm.MAX_BATCH_VERTS]
                merged.append(ttm.Batch(None, blend, two, 0, 0, vs, np.arange(len(vs), dtype=np.int64)))
        for (tex, two, blend), parts in sorted(cards.items()):
            block = np.concatenate([p.reshape(-1, 9) for p in parts])
            kept += len(block) // 3
            for start in range(0, len(block), ttm.MAX_BATCH_VERTS):
                vs = block[start:start + ttm.MAX_BATCH_VERTS]
                merged.append(ttm.Batch(tex, blend, two, 0, 0, vs,
                                        np.arange(len(vs), dtype=np.int64)))
        result.append(merged)
        extra.append([ttm.Batch(tex, blend, two, 0, layer, np.concatenate([p.reshape(-1, 9) for p in parts]),
                                np.arange(3 * len(parts), dtype=np.int64))
                      for (tex, blend, two, layer), parts in sorted(detail.items())])
        bodies.append([ttm.Batch(tex, ttm.BLEND_OPAQUE, two, 0, 0, np.concatenate([p.reshape(-1, 9) for p in parts]),
                                 np.arange(3 * len(parts), dtype=np.int64))
                       for (tex, two), parts in sorted(body.items())])
    if with_bodies:
        return result, kept, extra, bodies
    return result, kept, extra


# Far detail atlas: one small page per chunk. Past lodNear (160 Old, 260 New) a
# 10-unit shop sign covers about 14 px of the top screen, so a 16px tile holds all
# the detail it can show; two mips stop minified tiles from shimmering. Far pages
# stay resident with every planned chunk, so they must stay small: a 256px page
# per chunk kept Old 3DS from fitting Toon Hall's near mesh in its retain budget.
FAR_ATLAS = dict(tile=16, gutter=2, mip_levels=2)
FAR_PAGES = (64, 128, 256)


# A blended far triangle stays a blended card when under this share of the visible
# texels in its UV box is opaque: soft clouds and glass. Antialiased cutouts and decals
# (a third to a half opaque at the 32px sample) stay on the alpha-tested detail page.
FAR_SOFT_OPAQUE = 0.2


def _soft_card(image, uv):
    """A blended triangle (unit UVs) whose visible texels are mostly partial alpha.

    Dreamland's prop_DL_clouds (0.12 opaque): on the alpha-tested far detail page the
    wisps became a hard grey cloud-shaped slab in the sky, and a 16px tile of it a
    blurred box. It stays on its own texture, blended, like a hill card.
    """
    import numpy as np
    if image is None or float(uv.min()) < -0.01 or float(uv.max()) > 1.01:
        return False
    alpha = image[:, :, 3].astype(np.int32)
    h, w = alpha.shape
    x0, x1 = int(np.floor(uv[:, 0].min() * w)), int(np.ceil(uv[:, 0].max() * w))
    y0, y1 = int(np.floor((1.0 - uv[:, 1].max()) * h)), int(np.ceil((1.0 - uv[:, 1].min()) * h))
    crop = alpha[max(y0, 0):max(y1, y0 + 1), max(x0, 0):max(x1, x0 + 1)]
    shown = crop[crop > 24]
    return bool(shown.size) and float((shown > 232).mean()) < FAR_SOFT_OPAQUE


# A far tile holds only the UV rectangle its triangles sample. Toontown props sample
# small parts of shared 256-512px palettes, and a whole palette in a 16px tile left
# Daisy Gardens' far daisies a few grey-green pixels of daisy, lawnmower and duck.
FAR_CROP_PAD = 1  # source texels around each rectangle (bilinear and mip footprint)
FAR_CROP_MAX_TILES = 100  # past this a chunk keeps whole textures (a 256 page holds 144)
_FAR_CROPS = {}
_FAR_CROP_IMAGES = {}


class _CropRef:
    """What street_atlas.build(encode=False) reads of a crop: clamped, not a font."""
    WM_repeat = 1
    this = -1

    def getWrapU(self):
        return 0

    getWrapV = getWrapU


def _far_crop_texture(tex, rect, encode=True):
    """A clamped Panda texture of one texel rectangle (x0, y0, x1, y1; y up) of tex."""
    from panda3d.core import PNMImage, Texture
    if not encode:
        return _CropRef()
    key = (int(tex.this), rect)
    if key not in _FAR_CROPS:
        img = _FAR_CROP_IMAGES.get(int(tex.this))
        if img is None:
            img = PNMImage()
            if not tex.store(img):
                raise RuntimeError(f'cannot read texture {tex.getName()}')
            _FAR_CROP_IMAGES[int(tex.this)] = img
        x0, y0, x1, y1 = rect
        h = img.getYSize()
        sub = PNMImage(x1 - x0, y1 - y0, img.getNumChannels(), img.getMaxval())
        sub.copySubImage(img, 0, 0, x0, h - y1, x1 - x0, y1 - y0)
        out = Texture(f'{tex.getName()}@{x0},{y0},{x1},{y1}')
        out.load(sub)
        out.setWrapU(Texture.WM_clamp)
        out.setWrapV(Texture.WM_clamp)
        _FAR_CROPS[key] = out
    return _FAR_CROPS[key]


def _crop_far_sources(sources, batches, encode=True):
    """(sources + cropped textures, batches remapped onto them) for one chunk.

    Triangles whose UVs stay inside the unit square are grouped by overlapping texel
    rectangles; each group samples its own crop. Repeating or clamped-outside UVs,
    sign fonts and alpha-only masks keep the whole texture."""
    import numpy as np
    import ttm
    from panda3d.core import Texture
    ext = list(sources)
    groups = {}  # texture -> [[rect, [(batch, tri index)...]], ...]
    for bi, b in enumerate(batches):
        tex = sources[b.texture] if b.texture is not None else None
        if (tex is None or sign_text.is_font_texture(tex) or tex.getFormat() == Texture.F_alpha
                or tex.getNumComponents() < 3):
            continue
        w, h = tex.getXSize(), tex.getYSize()
        tris = b.verts[b.indices.reshape(-1, 3)]
        for ti, tri in enumerate(tris):
            uv = tri[:, 3:5]
            if float(uv.min()) < -1e-4 or float(uv.max()) > 1 + 1e-4:
                continue
            rect = [max(0, int(np.floor(uv[:, 0].min() * w)) - FAR_CROP_PAD),
                    max(0, int(np.floor(uv[:, 1].min() * h)) - FAR_CROP_PAD),
                    min(w, int(np.ceil(uv[:, 0].max() * w)) + FAR_CROP_PAD),
                    min(h, int(np.ceil(uv[:, 1].max() * h)) + FAR_CROP_PAD)]
            groups.setdefault(b.texture, []).append([rect, [(bi, ti)]])
    merged = {}
    for t, items in sorted(groups.items()):
        changed = True
        while changed:
            changed = False
            out = []
            for rect, members in items:
                for o in out:
                    r = o[0]
                    if rect[0] < r[2] and r[0] < rect[2] and rect[1] < r[3] and r[1] < rect[3]:
                        o[0] = [min(r[0], rect[0]), min(r[1], rect[1]), max(r[2], rect[2]), max(r[3], rect[3])]
                        o[1].extend(members)
                        changed = True
                        break
                else:
                    out.append([rect, members])
            items = out
        tex = sources[t]
        area = tex.getXSize() * tex.getYSize()
        # A group covering most of the texture gains nothing from a crop.
        merged[t] = [(r, m) for r, m in items if (r[2] - r[0]) * (r[3] - r[1]) < area // 2]
    if sum(len(v) for v in merged.values()) > FAR_CROP_MAX_TILES:
        return ext, batches
    remap = {}  # (batch, tri) -> (new texture, rect)
    for t, items in sorted(merged.items()):
        for rect, members in items:
            ext.append(_far_crop_texture(sources[t], tuple(rect), encode))
            for m in members:
                remap[m] = (len(ext) - 1, rect)
    if not remap:
        return ext, batches
    out = []
    for bi, b in enumerate(batches):
        tris = b.verts[b.indices.reshape(-1, 3)]
        parts = {}
        for ti, tri in enumerate(tris):
            new = remap.get((bi, ti))
            if new is None:
                parts.setdefault(b.texture, []).append(tri)
                continue
            nt, (x0, y0, x1, y1) = new
            tex = sources[b.texture]
            tri = tri.copy()
            tri[:, 3] = np.clip((tri[:, 3] * tex.getXSize() - x0) / (x1 - x0), 0.0, 1.0)
            tri[:, 4] = np.clip((tri[:, 4] * tex.getYSize() - y0) / (y1 - y0), 0.0, 1.0)
            parts.setdefault(nt, []).append(tri)
        for t, tl in sorted(parts.items(), key=lambda kv: kv[0]):
            v = np.concatenate(tl)
            out.append(ttm.Batch(t, b.blend, b.two_sided, b.tint, b.layer, v, np.arange(len(v), dtype=np.int64)))
    return ext, out


def build_far_atlas(sources, chunks, encode=True, fold=True):
    """Per-chunk atlas pages for the detail batches of each chunk.

    Returns (per-chunk textures, per-chunk batches whose texture indexes that
    chunk's list). The page is the smallest of FAR_PAGES that holds the chunk's
    textures; only a chunk that overflows a 256 page uses more than one.
    """
    import numpy as np
    import street_atlas
    import ttm
    span = FAR_ATLAS['tile'] + 2 * FAR_ATLAS['gutter']
    pages, out = [], []
    for batches in chunks:
        ext, batches = _crop_far_sources(sources, batches, encode)
        used = sorted({b.texture for b in batches})
        if not used:
            pages.append([])
            out.append([])
            continue
        local = {src: i for i, src in enumerate(used)}
        srcs = [ext[i] for i in used]
        rows = street_atlas.strip_rows_needed(srcs, [[ttm.Batch(local[b.texture], b.blend, b.two_sided, 0, 0,
                                                                b.verts, b.indices) for b in batches]],
                                              FAR_ATLAS['tile'], FAR_ATLAS['gutter'], FAR_ATLAS['mip_levels'])
        # Repeating cutouts (fences, hedges) take full-width rows at the page bottom.
        page = next((p for p in FAR_PAGES if len(used) <= (p // span) * ((p - rows) // span)), FAR_PAGES[-1])
        # Far detail is alpha tested (a blended decal past lodNear reads the same at
        # >0.5) and on one decal layer. Split by blend and layer it cost about three
        # draws a chunk, and a TTC view past the 150 submit cap dropped a far ground
        # chunk (a sky hole). It keeps the source culling: drawn all two-sided, the
        # backs of Elm Street's awnings, windows and doors floated over the houses in
        # front. street_atlas.build folds up to FOLD_TWO_SIDED_MAX two-sided triangles
        # into the one-sided draw (added again reversed); more cost one more draw.
        # Soft blended cards never get here (_colorize_far keeps them as blended cards).
        remapped = [ttm.Batch(local[b.texture], ttm.BLEND_ALPHA_TEST, bool(b.two_sided), 0, 1, b.verts, b.indices)
                    for b in batches]
        # fold=False keeps a chunk's two-sided triangles in their own draw: a view near
        # the triangle budget with draws to spare (TTC) keeps its finer voxel and letters.
        saved = street_atlas.FOLD_TWO_SIDED_MAX
        if not fold:
            street_atlas.FOLD_TWO_SIDED_MAX = -1
        try:
            textures, result = street_atlas.build(srcs, [remapped], encode=encode,
                                                  standalone_size=32, page=page, repeat_standalone=True,
                                                  **FAR_ATLAS)
        finally:
            street_atlas.FOLD_TWO_SIDED_MAX = saved
        pages.append(textures)
        out.append(result[0])
    return pages, out


FAR_CARD_SIZE = 128


def encode_far_pages(sources, chunks):
    """Encode the hill cards that _colorize_far kept, and remap their texture ids."""
    import extract
    import street_atlas
    import ttm
    used = []
    for batches in chunks:
        for b in batches:
            if b.texture is not None and b.texture not in used:
                used.append(b.texture)
    textures = []
    mapping = {}
    for src in used:
        mapping[src] = len(textures)
        # A hill card past lodNear spans about a 128px slice of the top screen. The
        # 256px page cost each far chunk ~32 KB of the retain budget per card; sign
        # fonts keep 256 so the letters stay legible.
        size = 256 if sign_text.is_font_texture(sources[src]) else FAR_CARD_SIZE
        image, nc, pf = street_atlas.texture_pixels(sources[src], size)
        textures.append(ttm.Texture(
            sources[src].getName(), image, extract.choose_format(image, nc, pf),
            extract._WRAP.get(sources[src].getWrapU(), ttm.GPU_CLAMP_TO_EDGE),
            extract._WRAP.get(sources[src].getWrapV(), ttm.GPU_CLAMP_TO_EDGE)))
    remapped = []
    for batches in chunks:
        out = []
        for b in batches:
            tex = None if b.texture is None else mapping[b.texture]
            out.append(ttm.Batch(tex, b.blend, b.two_sided, b.tint, b.layer, b.verts, b.indices))
        remapped.append(out)
    return remapped, textures


def _is_sign(batch, sources):
    """A DNA sign-letter decal. The far mesh keeps it textured; other decals still drop."""
    if getattr(batch, 'sign', False):
        return True
    if not getattr(batch, 'layer', 0) or batch.texture is None or sources is None:
        return False
    if not isinstance(sources, (list, tuple)) or batch.texture >= len(sources):
        return False
    tex = sources[batch.texture]
    return tex is not None and sign_text.is_font_texture(tex)


def _split_signs(sources, batches):
    signs, rest = [], []
    for batch in batches:
        if _is_sign(batch, sources):
            signs.append(batch)
        else:
            rest.append(batch)
    return signs, rest


def _merge_states(batches):
    """Batches with one texture, blend, cull and layer as one draw (DNA signs come per sign)."""
    import numpy as np
    import ttm
    groups = {}
    for b in batches:
        key = (b.texture, b.blend, bool(b.two_sided), b.tint, b.layer, getattr(b, 'sign', False))
        groups.setdefault(key, []).append(np.asarray(b.verts)[np.asarray(b.indices)])
    out = []
    for (tex, blend, two, tint, layer, sign), parts in groups.items():
        block = np.concatenate(parts)
        for start in range(0, len(block), ttm.MAX_BATCH_VERTS):
            vs = block[start:start + ttm.MAX_BATCH_VERTS]
            out.append(ttm.Batch(tex, blend, two, tint, layer, vs, np.arange(len(vs)), sign))
    return out


# A uniform far voxel above this is mostly spent on split ground; choose_far then tries
# a coarser ground lattice under a finer one for everything else.
COARSE_FAR = 2
FAR_TEXTURED_STEP = 1
FAR_GROUND_STEPS = (24, 32, 48)
FAR_DETAIL_WEIGHT = 8


def choose_far(sources, raw, chunks, images=None):
    """Voxel-simplify, then bake vertex colours, until every PVS fits the far budget.

    Spacing climbs until 48 units so a whole playground still fits. Hill cards
    whose alpha cuts the silhouette keep a 128px texture; a corner sample of
    those is a flat green quad. Draws are counted after that split, and must
    fit street_lod.DRAW_CAP. `images` is a test injection for _colorize_far.
    Then cutouts and decals are kept textured on per-chunk far atlas pages when
    that still fits within one voxel rung of the plain mesh. When the uniform step is
    above COARSE_FAR, ground corners get a coarser lattice and the rest a finer one.
    """
    import numpy as np
    import street_lod
    import ttm
    steps = (0, .25, .5, .75, 1, 1.5, 2, 3, 4, 6, 8, 10, 12, 14, 16, 20, 24, 32, 48)
    def worst_of(low):
        tris = max((sum(street_lod.count(low[j]) for j in c['vis']) for c in chunks), default=0)
        draws = max((sum(_far_draws(low[j]) for j in c['vis']) for c in chunks), default=0)
        return tris, draws
    before, _ = worst_of(raw)
    sign_sets, bodies = [], []
    for batches in raw:
        signs, rest = _split_signs(sources, batches)
        sign_sets.append(signs)
        bodies.append(rest)
    sign_tris = sum(street_lod.count(s) for s in sign_sets)
    seams = street_lod.shared_positions(bodies)
    cell_size = chunks[0].get('cell_size') if chunks else None
    def attempt(step, details, ground=None, bodies_only=False, fold=True, repeats=FAR_BODY_REPEATS):
        """The far mesh at one voxel step, or None when a PVS misses the budget.

        `ground` is a coarser lattice for corners only on up-facing faces. bodies_only
        keeps textured far bodies (on the coloured draw) without cutout/decal pages.
        `repeats` is the most texture repeats a far body face may unroll (_far_body)."""
        merged_signs = [_merge_states(signs) for signs in sign_sets] if details else sign_sets
        if step:
            # Letters are not snapped either: lift them with the kept decals.
            merged_signs = [[ttm.Batch(b.texture, b.blend, b.two_sided, b.tint, b.layer,
                                       street_lod.lift(np.asarray(b.verts)[np.asarray(b.indices)], step),
                                       np.arange(len(b.indices)), getattr(b, 'sign', False))
                             for b in signs] for signs in merged_signs]
        moves = (street_lod.seam_line_moves(bodies, seams, cell_size, ground or step)
                 if cell_size and step else None)
        low = [street_lod.simplify(bs, step, keep_layers=details and not bodies_only, fixed=seams,
                                   ground=ground, moves=moves)
               for bs in bodies]
        colored, kept, extra, faces = _colorize_far(sources, low, images, details=details,
                                                    with_bodies=True, bodies_only=bodies_only,
                                                    repeats=repeats)
        body_pages, body_batches, whites = (build_far_bodies(sources, faces) if details and images is None
                                            else ([[] for _ in low], [[] for _ in low], [None for _ in low]))
        colored, body_batches = merge_white(colored, body_batches, whites)
        if bodies_only and far_texture_worst(chunks, body_pages) > FAR_BODY_TEXTURE_CAP:
            return None, (None, None)
        if details:
            _, atlased = build_far_atlas(sources, extra, encode=False, fold=fold)
            # Count each chunk's pages as their own textures; nothing is shared.
            placed = [list(c) + [ttm.Batch(('far', i, b.texture), b.blend, b.two_sided, 0, b.layer,
                                           b.verts, b.indices) for b in a]
                      + [ttm.Batch(('body', i, b.texture), b.blend, b.two_sided, 0, b.layer,
                                   b.verts, b.indices) for b in bb]
                      for i, (c, a, bb) in enumerate(zip(colored, atlased, body_batches))]
        else:
            placed = colored
        worst, draws = worst_of(placed)
        if os.environ.get('TT_FAR_DEBUG'):
            print(f'far attempt step={step} ground={ground} details={details} worst={worst} draws={draws} '
                  f'body={street_lod.count(sum(body_batches, []))}', flush=True)
        if worst > street_lod.LOW_TARGET or draws > street_lod.DRAW_CAP:
            return None, (worst, draws)
        signed = [list(chunk) + signs for chunk, signs in zip(placed, merged_signs)]
        signed_worst, signed_draws = worst_of(signed)
        # Letters stay when they still fit. A view that is already on the cap keeps the
        # old far mesh rather than failing the bake.
        use_signs = signed_worst <= street_lod.LOW_TARGET and signed_draws <= street_lod.DRAW_CAP
        if use_signs:
            colored = [list(chunk) + signs for chunk, signs in zip(colored, merged_signs)]
            worst, draws = signed_worst, signed_draws
        detail_tris = sum(street_lod.count(e) for e in extra)
        if images is None:
            colored, textures = encode_far_pages(sources, colored)
            if details:
                pages, atlased = build_far_atlas(sources, extra, fold=fold)
                for i, (chunk_pages, batches) in enumerate(zip(pages, atlased)):
                    base = len(textures)
                    textures.extend(chunk_pages)
                    colored[i] = list(colored[i]) + [
                        ttm.Batch(base + b.texture, b.blend, b.two_sided, 0, b.layer, b.verts, b.indices)
                        for b in batches]
                for i, (chunk_pages, batches) in enumerate(zip(body_pages, body_batches)):
                    base = len(textures)
                    textures.extend(chunk_pages)
                    colored[i] = list(colored[i]) + [
                        ttm.Batch(base + b.texture, b.blend, b.two_sided, 0, b.layer, b.verts, b.indices)
                        for b in batches]
        else:
            textures = []
        return (colored, textures, {
            'voxel_spacing': step, 'ground_voxel_spacing': ground or step,
            'max_vertex_displacement': step * 3 ** .5,
            'before_worst_triangles': before, 'low_worst_triangles': worst,
            'low_worst_draws': draws, 'textured': bool(textures) or kept > 0,
            'hill_card_triangles': kept, 'sign_triangles': sign_tris if use_signs else 0,
            'detail_triangles': detail_tris if details else 0,
            'body_triangles': sum(street_lod.count(b) for b in body_batches) if details else 0,
            'draw_cap': street_lod.DRAW_CAP}), (worst, draws)

    worst = draws = None
    plain = None
    for rung, step in enumerate(steps):
        plain, (worst, draws) = attempt(step, False)
        if plain is not None:
            break
    if plain is None:
        raise FarBudgetError(worst, draws)
    ground = None
    if step > COARSE_FAR:
        # Split ground spent the budget. Ground corners take a coarser lattice so walls,
        # rocks and buildings can keep a finer one. Each lattice keeps its finest detail
        # step that fits; the pair with the least ground + FAR_DETAIL_WEIGHT * step wins
        # (Cashbot HQ: 48 kept its stairs but cut its carpets into wedges).
        best = None
        for g in FAR_GROUND_STEPS:
            if best is not None and best[0] <= g:
                break
            for rung_g, fine in enumerate(steps[:rung]):
                trial, _ = attempt(fine, False, g)
                if trial is not None:
                    score = g + FAR_DETAIL_WEIGHT * fine
                    if best is None or score < best[0]:
                        best = (score, trial, rung_g, g)
                    break
        if best is not None:
            _, plain, rung, ground = best
    if images is not None:
        return plain
    # Textured cutouts and decals cost triangles and draws. They are worth at most one
    # coarser voxel rung than the plain far mesh; past that the shape suffers more.
    # Sign letters come first: a detailed mesh that loses letters the plain one kept is
    # not taken.
    # Steps up to FAR_TEXTURED_STEP are always worth it: a unit is about two pixels at
    # lodNear, and Elm Street's letters only fitted beside its textured walls at 1.
    tries = [s for s in steps[rung:] if s in steps[rung:rung + 2] or s <= FAR_TEXTURED_STEP]
    for step in tries:
        for fold in (True, False):
            detailed, _ = attempt(step, True, ground, fold=fold)
            if detailed is not None and (detailed[2]['sign_triangles'] or not plain[2]['sign_triangles']):
                return detailed
    # Decal pages cost a draw per chunk. Bodies ride on the coloured draw, so a mesh at
    # the draw cap (Lawbot HQ's skyline, Bossbot HQ) still gets textured far walls.
    # Unrolled repeats add far texels; a view over the page cap retries without them.
    for repeats in (FAR_BODY_REPEATS, 1):
        for step in tries:
            bodied, (_, draws) = attempt(step, True, ground, bodies_only=True, repeats=repeats)
            if bodied is not None and bodied[2]['body_triangles'] and (
                    bodied[2]['sign_triangles'] or not plain[2]['sign_triangles']):
                return bodied
            if bodied is None and draws is None:
                break  # far pages over FAR_BODY_TEXTURE_CAP: a coarser voxel does not shrink them
    return plain


def _clip_line(poly, axis, edge, above):
    """Sutherland-Hodgman against one grid line. The crossing is computed from the edge's
    endpoints in a fixed order and lands exactly on the line, so the two cells of a
    shared edge get the same corner."""
    out = []
    for a, b in zip(poly, poly[1:] + poly[:1]):
        da, db = a[axis] - edge, b[axis] - edge
        ina, inb = (da >= 0, db >= 0) if above else (da <= 0, db <= 0)
        if ina:
            out.append(a)
        if ina != inb:
            p, q = (a, b) if tuple(a[:3]) <= tuple(b[:3]) else (b, a)
            dp, dq = p[axis] - edge, q[axis] - edge
            c = p + (q - p) * (dp / (dp - dq))
            c[axis] = edge
            out.append(c)
    return out


def _ground_pieces(tri, size):
    """An up-facing triangle cut at the grid lines it crosses: (cell, triangle) pairs."""
    import numpy as np
    lo = np.floor(tri[:, :2].min(axis=0) / size).astype(int)
    hi = np.floor(tri[:, :2].max(axis=0) / size).astype(int)
    for axis in (0, 1):
        # A corner exactly on a line belongs to the cell above it.
        if hi[axis] > lo[axis] and tri[:, axis].max() == hi[axis] * size:
            hi[axis] -= 1
    out = []
    for cy in range(lo[1], hi[1] + 1):
        for cx in range(lo[0], hi[0] + 1):
            poly = [np.asarray(v, dtype=np.float64) for v in tri]
            for axis, k in ((0, cx), (1, cy)):
                if poly and k > lo[axis]:
                    poly = _clip_line(poly, axis, k * size, True)
                if poly and k < hi[axis]:
                    poly = _clip_line(poly, axis, (k + 1) * size, False)
            for j in range(1, len(poly) - 1):
                t = np.array([poly[0], poly[j], poly[j + 1]])
                if np.linalg.norm(np.cross(t[1, :3] - t[0, :3], t[2, :3] - t[0, :3])) > 1e-6:
                    out.append(((cx, cy), t))
    return out


def split_grid(batches, size, straight=False):
    """Bin triangles into grid cells by centroid. With straight, up-facing triangles that
    cross a grid line are cut at it, so ground seams are straight lines that the far
    mesh can merge along (street_lod.seam_line_moves)."""
    import numpy as np
    import ttm
    import street_lod
    groups = {}
    for b in batches:
        triangles = b.verts[b.indices.reshape(-1,3)]
        cells = np.floor(triangles[:,:,:2].mean(axis=1)/size).astype(int)
        cut = {}
        if straight and not b.layer:
            n = np.cross(triangles[:,1,:3]-triangles[:,0,:3], triangles[:,2,:3]-triangles[:,0,:3])
            ln = np.linalg.norm(n, axis=1)
            up = np.where(ln > 1e-8, n[:,2]/np.maximum(ln, 1e-8), 0.0) >= street_lod.GROUND_UP
            span = (np.floor(triangles[:,:,:2].min(axis=1)/size) != np.floor(triangles[:,:,:2].max(axis=1)/size)).any(axis=1)
            for t in np.nonzero(up & span)[0]:
                for key, piece in _ground_pieces(triangles[t], size):
                    cut.setdefault(key, []).append(piece)
            keep = ~(up & span)
            triangles, cells = triangles[keep], cells[keep]
        for key in sorted(set(map(tuple,cells)) | set(cut)):
            parts = [triangles[np.all(cells==key,axis=1)].reshape(-1,9)] if len(cells) else []
            parts += [p.reshape(-1, 9) for p in cut.get(key, [])]
            verts = np.concatenate(parts) if parts else np.zeros((0, 9))
            if not len(verts):
                continue
            groups.setdefault(key,[]).append(ttm.Batch(b.texture,b.blend,b.two_sided,b.tint,b.layer,
                                                     verts,np.arange(len(verts)), getattr(b, 'sign', False)))
    return groups


# A fit under this kept almost no far shape: voxel spacing emptied the cells to
# buy draws. Coarser grids are tried until the far mesh has some body.
FAR_BODY = 4000


def lower_draw_bound(raw, chunks):
    """One draw per non-empty chunk in the busiest vis. The real count is at least this."""
    return max((sum(1 for j in c['vis'] if raw[j]) for c in chunks), default=0)


def prefer_far(report, best):
    """True when report keeps more of the far mesh than the current best."""
    if best is None:
        return True
    return report['low_worst_triangles'] > best['low_worst_triangles']


def split_zone_grid(batches, floor_tris, zone_id, size, distance, margin=78.0, straight=False):
    """Bin render and floor triangles into grid cells and build a distance vis.

    floor_tris are (3, 3) world triangles. An empty cell's bounds are its grid
    square, so a floor sliver still joins the vis. Returns raw, chunks, floors.
    With straight (split_grid), each chunk records its 'cell_size' for choose_far.
    """
    import numpy as np
    import street_atlas
    groups = split_grid(batches, size, straight)

    def cells_of(p):
        return [(cx, cy)
                for cy in range(math.floor(float(p[:, 1].min()) / size), math.floor(float(p[:, 1].max()) / size) + 1)
                for cx in range(math.floor(float(p[:, 0].min()) / size), math.floor(float(p[:, 0].max()) / size) + 1)]

    def clip_cell(p, cx, cy):
        poly = list(np.pad(p, ((0, 0), (0, 6))))
        for axis, key in ((0, cx), (1, cy)):
            poly = street_atlas.clip(
                street_atlas.clip(poly, axis, key * size, True), axis, (key + 1) * size, False) if poly else []
        return poly

    for p in floor_tris:
        for cx, cy in cells_of(p):
            if len(clip_cell(p, cx, cy)) >= 3:
                groups.setdefault((cx, cy), [])
    keys = sorted(groups)
    raw, chunks, floors, bounds = [], [], [], []
    for i, key in enumerate(keys):
        bs = groups[key]
        raw.append(bs)
        chunks.append({'name': f'g{i}', 'zone': zone_id, 'vis': [], 'grid': key})
        if straight:
            chunks[-1]['cell_size'] = size
        pts = [b.verts[:, :3] for b in bs if len(b.verts)]
        if pts:
            stacked = np.concatenate(pts)
            bounds.append((stacked.min(0), stacked.max(0)))
        else:
            lo = np.array([key[0], key[1], 0.0], dtype=np.float64) * size
            bounds.append((lo, lo + np.array([size, size, 0.0])))
    for p in floor_tris:
        for i, (cx, cy) in enumerate(keys):
            poly = clip_cell(p, cx, cy)
            for j in range(1, len(poly) - 1):
                tri = np.array([poly[k][:3] for k in (0, j, j + 1)])
                if np.linalg.norm(np.cross(tri[1] - tri[0], tri[2] - tri[0])) > 1e-6:
                    floors.append((tri, i, zone_id))
    floors.sort(key=lambda f: f[1])
    reach = distance + margin
    for i, c in enumerate(chunks):
        lo = np.array(c['grid'], dtype=np.float64) * size
        hi = lo + size
        vis = []
        for j, (bmin, bmax) in enumerate(bounds):
            delta = np.maximum(np.maximum(bmin[:2] - hi, lo - bmax[:2]), 0)
            if i == j or float(np.linalg.norm(delta)) <= reach:
                vis.append(j)
        c['vis'] = vis
    return raw, chunks, floors


def straighter_far(sources, batches, floor_tris, zone_id, size, distance, lod):
    """The grid split again with straight ground seams, when the far mesh was limited by
    its ground lattice. Returns (raw, chunks, floors, low, textures, lod) when that far
    mesh keeps a finer voxel, else None."""
    import street_lod
    if not lod or lod['ground_voxel_spacing'] <= lod['voxel_spacing']:
        return None
    raw, chunks, floors = split_zone_grid(batches, floor_tris, zone_id, size, distance, straight=True)
    if len(chunks) > 256 or lower_draw_bound(raw, chunks) > street_lod.DRAW_CAP:
        return None
    try:
        low, textures, report = choose_far(sources, raw, chunks)
    except FarBudgetError:
        return None
    if (report['voxel_spacing'], report['ground_voxel_spacing']) < (lod['voxel_spacing'], lod['ground_voxel_spacing']):
        return raw, chunks, floors, low, textures, report
    return None


def view_points(floors, eye=4.0, step=6.0):
    """Walkable floor samples at eye height for street_atlas.ViewDensity.

    Each floor triangle gives its corners, centroid and a step-spaced fill so a
    big plaza triangle still has points near the props on it.
    """
    import numpy as np
    pts = []
    for f in floors:
        a, b, c = np.asarray(f[0], dtype=np.float64)
        n = max(1, int(max(np.linalg.norm(b - a), np.linalg.norm(c - a)) // step))
        for i in range(n + 1):
            for j in range(n + 1 - i):
                pts.append(a + (b - a) * i / n + (c - a) * j / n)
    pts = np.array(pts).reshape(-1, 3)
    if len(pts):
        pts[:, 2] += eye
        pts = np.unique(np.round(pts / 2) * 2, axis=0)
    return pts


def hide_wall_shadows(root):
    """Stashes drop-shadow cards that lie flat against a wall.

    Upstream draws these in the 'shadow' cull bin, after the ground bin and before
    every other opaque bin, without depth writes. A card on the ground shows; a card
    on a facade (prop_marquee's square_drop_shadow) is painted over by the wall it
    sits on. Baked as a blended decal it drew on top: a dark smear over the theatre
    windows on every TT_A3.
    """
    from panda3d.core import CullBinAttrib, GeomVertexReader
    import numpy as np
    hidden = 0
    for gnp in root.findAllMatches('**/+GeomNode'):
        gn = gnp.node()
        if gnp.isHidden():
            continue
        bins = {gnp.getNetState().compose(gn.getGeomState(i)).getAttrib(CullBinAttrib)
                for i in range(gn.getNumGeoms())}
        names = {b.getBinName() for b in bins if b is not None}
        if names != {'shadow'}:
            continue
        mat = gnp.getMat(root)
        normals = []
        for i in range(gn.getNumGeoms()):
            geom = gn.getGeom(i)
            r = GeomVertexReader(geom.getVertexData(), 'vertex')
            pts = []
            while not r.isAtEnd():
                pts.append(tuple(mat.xformPoint(r.getData3())))
            pts = np.array(pts)
            for prim in geom.getPrimitives():
                t = prim.decompose()
                for k in range(t.getNumPrimitives()):
                    a, b, c = (pts[t.getVertex(t.getPrimitiveStart(k) + j)] for j in range(3))
                    normals.append(np.cross(b - a, c - a))
        if not normals:
            continue
        n = np.sum(np.abs(np.array(normals)), axis=0)
        if n[2] < 0.5 * float(np.linalg.norm(n)):
            gnp.stash()
            hidden += 1
    return hidden


def bake(zone_id, args, base):
    import numpy as np
    import assemble
    import collide
    import dna
    import street_atlas
    import ttm
    import tz
    import street_catalog
    import extract
    import street_lod
    resources = Path(args.resources)
    if not (resources / 'phase_4/dna/storage.dna').exists():
        resources = ROOT / 'ref/ref/resources'
    store = dna.Storage(base.loader, str(resources))
    playground,storages,src=street_catalog.paths(zone_id)
    for s in storages:
        store.load(str(resources/s))
    warnings = []
    tree = dna.parse_file(resources/src,warnings)
    import runtime_props
    runtime_props.register(store, zone_id)  # models a playground object loads itself (6000)
    root,asm = assemble.assemble(tree,store,seed=1)
    runtime_props.add_collision(root, zone_id)
    import bake_coghq
    if bake_coghq.hq_text_signs(zone_id, root, resources):  # loader-added sign text (17000)
        assemble.lift_decals(root)
    if args.separate_boat:
        # Donald's Dock boat is the moving DistributedBoat (bake_boat.py). Stashed nodes are
        # skipped by findAllMatches, so neither its geometry nor its collision reach the .tz.
        for n in root.findAllMatches('**/donalds_boat'):
            n.stash()
    wall_shadows = hide_wall_shadows(root)
    import bake_moving_props
    movers = bake_moving_props.split(root, zone_id, args.out)
    import anim_props
    posed = anim_props.freeze_all(root, zone_id, resources)  # interactive props at idle0 frame 0
    anim_records = anim_props.split(root, zone_id, store, resources, Path(args.out).parent,
                                    write=not args.points_only)
    if anim_records and not args.points_only:
        anim_props.write_tap(Path(args.out) / f'{zone_id}.tap', anim_records)
    if args.points_only:  # refresh the .pts anchors without re-encoding the zone
        from bake_zone import write_points
        num_points = write_points(root, str(Path(args.out) / f'{zone_id}.pts'))
        num_points += bake_moving_props.append_points(Path(args.out) / f'{zone_id}.pts', movers)
        print(f'{zone_id}: {num_points} points', flush=True)
        return {'zone': zone_id, 'points': num_points}
    ex = street_atlas.Extractor()
    chunks, raw, floors = [],[],[]
    ground_stats = {'triangles_in': 0, 'triangles_out': 0, 'split': 0}
    low, far_textures, lod_report, grid_used = None, [], None, None
    whole_collision = collide.extract(root)
    collision, collision_stats = whole_collision.pack()
    if not playground:
        nodes = sorted(root.findAllMatches('**/='+assemble.VISGROUP_TAG),
                       key=lambda n:int(n.getTag(assemble.VISGROUP_TAG)))
        indices = {n.getTag(assemble.VISGROUP_TAG):i for i,n in enumerate(nodes)}
        definitions = {n.name:n for n in tree.walk() if n.kind=='visgroup'}
        # Extract each subtree once; visgroup transforms are applied below.
        for i,n in enumerate(nodes):
            name=n.getTag(assemble.VISGROUP_TAG)
            ex._groups={}
            ex.add(n)
            bs=ex.batches()
            mat=n.getMat(root)
            if not mat.isIdentity():
                for b in bs:
                    b.verts[:,:3]=[tuple(mat.xformPoint(tuple(p))) for p in b.verts[:,:3]]
            bs, part = extract.subdivide_ground(bs)
            for key in ground_stats:
                ground_stats[key] += part[key]
            raw.append(bs)
            visible = definitions[name].get('vis',[])
            if not isinstance(visible,list):
                visible=[visible]
            missing = [str(v) for v in visible if str(v) not in indices]
            if missing:
                raise ValueError(f'{name}: missing PVS cells {missing}')
            chunks.append({'name':name,'zone':int(name),'vis':sorted({i}|{indices[str(v)] for v in visible})})
            mesh=collide.extract(n,fallback_floor=False)
            for a,b,c,normal,flags in mesh.tris:
                if flags & collide.FLOOR and not flags & collide.TRIGGER and normal[2]>=0.707:
                    floors.append((np.array([a,b,c]),i,int(name)))
    else:
        ex.add(root)
        split_src, part = extract.subdivide_ground(ex.batches())
        for key in ground_stats:
            ground_stats[key] += part[key]
        floor_tris = [np.array([a, b, c]) for a, b, c, normal, flags in whole_collision.tris
                      if flags & collide.FLOOR and not flags & collide.TRIGGER and normal[2] >= 0.707]
        # --grid-size is the floor. A playground whose far view is one draw per cell
        # (17000 at 128 was 197) is rebinned coarser until the draw cap fits. A fit
        # that only survives by deleting the mesh keeps the search going.
        for size in grid_ladder(args.grid_size):
            trial_raw, trial_chunks, trial_floors = split_zone_grid(
                split_src, floor_tris, zone_id, size, args.distance)
            if len(trial_chunks) > 256 or lower_draw_bound(trial_raw, trial_chunks) > street_lod.DRAW_CAP:
                continue
            try:
                trial_low, trial_tex, trial_lod = choose_far(ex.sources, trial_raw, trial_chunks)
            except FarBudgetError:
                continue
            if not prefer_far(trial_lod, lod_report):
                continue
            grid_used = size
            raw, chunks, floors = trial_raw, trial_chunks, trial_floors
            low, far_textures, lod_report = trial_low, trial_tex, trial_lod
            if trial_lod['low_worst_triangles'] >= FAR_BODY:
                break
        if low is None:
            raise ValueError(
                f'{zone_id}: no grid size keeps the far LOD within {street_lod.DRAW_CAP} draws')
        better = straighter_far(ex.sources, split_src, floor_tris, zone_id, grid_used, args.distance, lod_report)
        if better is not None:
            raw, chunks, floors, low, far_textures, lod_report = better
            lod_report = dict(lod_report, straight_seams=True)
    sharpen = near_sharpen(zone_id)
    sharpen_exclude = ('awning', 'awning_edge') if zone_id in (1000, 2000) else ()
    ground_sharpen = NEAR_GROUND_SHARPEN.get(zone_id) if sharpen and sharpen[1] else None
    chunk_textures, batches, atlas_stats=street_atlas.build_local(ex.sources, raw, view_points=view_points(floors),
        **dict(NEAR_ATLAS, density=float(os.environ.get('TT_ATLAS_DENSITY', NEAR_ATLAS['density'])),
               detail_zone=zone_id if os.environ.get('TT_ATLAS_WORLD_DETAIL') == '1' else None,
               ttc_detail=zone_id == 2000 and os.environ.get('TT_ATLAS_TTC_DETAIL') == '1',
               sharpen=sharpen, sharpen_exclude=sharpen_exclude, ground_sharpen=ground_sharpen))
    batches=[[street_atlas.rebase_large_uvs(b,t) for b in bs] for bs,t in zip(batches,chunk_textures)]
    if os.environ.get('TT_ATLAS_DEBUG'):
        Path(os.environ['TT_ATLAS_DEBUG']).write_text(json.dumps(atlas_stats,indent=1))
    out=Path(args.out)
    out.mkdir(parents=True,exist_ok=True)
    def pack(bs,tmp,tex_list):
        if not bs:
            return b'',{'batches':0,'triangles':0,'geometry_bytes':0,'texture_bytes':0,'bounds':[[0,0,0],[0,0,0]]}
        used=sorted({b.texture for b in bs if b.texture is not None})
        mapping={old:new for new,old in enumerate(used)}
        copies=[ttm.Batch(mapping[b.texture] if b.texture is not None else None,
                          b.blend,b.two_sided,b.tint,b.layer,b.verts,b.indices) for b in bs]
        path=Path(tmp)/'chunk.ttm'
        stats=ttm.write(path,[tex_list[j] for j in used],copies)
        if stats['uv_clamped']:
            raise ValueError('UV overflow')
        return path.read_bytes(),stats
    with tempfile.TemporaryDirectory() as tmp:
        for chunk,bs,tex_list in zip(chunks,batches,chunk_textures):
            chunk['model'],chunk['stats']=pack(bs,tmp,tex_list)
    if low is None:
        # Streets: the DNA vis is already on each chunk. Same far path as playgrounds.
        low, far_textures, lod_report = choose_far(ex.sources, raw, chunks)
    with tempfile.TemporaryDirectory() as tmp:
        for chunk,bs in zip(chunks,low):
            # Hill cards keep their page. Everything else is vertex coloured.
            chunk['low_model'],chunk['low_stats']=pack(bs,tmp,far_textures)
            if chunk['low_model']:
                chunk['stats']['bounds']=[np.minimum(chunk['stats']['bounds'][0],chunk['low_stats']['bounds'][0]).tolist(),
                                          np.maximum(chunk['stats']['bounds'][1],chunk['low_stats']['bounds'][1]).tolist()]
    before=tz.report(chunks)
    low_chunks=[dict(c,stats=c['low_stats']) for c in chunks]
    low_report=tz.report(low_chunks)
    samples=[]
    for i,c in enumerate(chunks):
        points=[np.mean(f[0],axis=0) for f in floors if f[1]==i]
        if not points:
            points=[np.mean(c['stats']['bounds'],axis=0)]
        # Floor centroids span each cell; every plan is hard capped independently.
        for p in points[::max(1,len(points)//8)]:
            for near in (OLD_LOD_NEAR, NEW_LOD_NEAR):
                _,metrics=street_lod.plan(chunks,i,p,near=near,must=LOD_MUST[near])
                samples.append(metrics)
    planned={k:max(row[k] for row in samples) for k in ('batches','triangles','geometry_bytes','texture_bytes')}
    triggers=[]
    for t in whole_collision.triggers:
        tunnel='tunnel' in (t.name+' '+t.owner).lower()
        triggers.append({'min':list(t.lo),'max':list(t.hi),'kind':2 if tunnel else 1 if 'door' in t.name.lower() else 0,
                         'name':t.name,'owner':t.owner})
    # Tunnel exit anchors have no trigger in some BAMs. Small named approach volumes
    # let the integration queue a transition; actual teleporting remains game policy.
    for n in root.findAllMatches('**/linktunnel_*'):
        p=np.array(n.getPos(root))
        triggers.append({'min':list(p-[6,6,3]),'max':list(p+[6,6,8]),'kind':2,
                         'name':n.getName(),'owner':n.getParent().getName()})
    report=tz.write(out/f'{zone_id}.tz',zone_id,chunks,floors,triggers,collision)
    sign_views=[]
    for n in root.findAllMatches('**/=sign_baseline'):
        letters=n.getTag('letters')
        bounds=n.getTightBounds(root)
        if not letters.strip() or bounds is None:
            continue
        lo,hi=map(np.array,bounds)
        centre=(lo+hi)/2
        normal=np.array(n.getMat(root).xformVec((0,-1,0)))
        normal/=max(float(np.linalg.norm(normal)),1e-8)
        eye=centre+normal*max(8,float(np.linalg.norm(hi-lo))*1.2)
        sign_views.append({'letters':letters,'look':centre.tolist(),'eye':eye.tolist()})
    from bake_zone import write_points
    num_points=write_points(root,str(out/f'{zone_id}.pts'))
    num_points += bake_moving_props.append_points(out/f'{zone_id}.pts', movers)
    report.update({'moving_props':movers,'interactive_posed':posed,'anim_props':len(anim_records),'version':3,'before':before['worst'],'low':low_report['worst'],'planned_worst':planned,
                   'lod':lod_report,'sign_views':sign_views,'points':num_points,'sign_baselines':asm.sign_baselines,'sign_letters':asm.sign_letters,'zone':zone_id,'floor_triangles':len(floors),'triggers':len(triggers),
                   'file_bytes':(out/f'{zone_id}.tz').stat().st_size,'storage_errors':store.errors,
                   'unresolved_codes':dict(asm.unresolved),'skipped':dict(asm.skipped),'lods_reduced':asm.lods_reduced,'wall_shadows':wall_shadows,
                   'warnings':warnings,'collision':collision_stats,'atlas_pages':sum(a['pages'] for a in atlas_stats),
                   'near_atlas':NEAR_ATLAS,'ground_split':ground_stats,
                   'grid_size':grid_used,'draw_cap':street_lod.DRAW_CAP})
    (out/f'{zone_id}.json').write_text(json.dumps(report,indent=2)+'\n')
    print(json.dumps({k:v for k,v in report.items() if k not in ('visible_sets','collision','sign_views')},indent=2),flush=True)
    root.removeNode()
    return out/f'{zone_id}.tz'


def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--zone',default='all',help='all or comma-separated supported zone ids')
    ap.add_argument('--resources',default=str(ROOT/'ref/resources'))
    ap.add_argument('--out',default=str(ROOT/'sdmc-out/3ds/toontown3ds/data/zones'))
    ap.add_argument('--grid-size',type=float,default=128)
    ap.add_argument('--distance',type=float,default=760,
                    help='playground cell vis radius (plus 78 covers the New 3DS draw; Old loads less)')
    ap.add_argument('--preview',action='store_true')
    ap.add_argument('--points-only',action='store_true',help='only rewrite the .pts anchor sidecars')
    ap.add_argument('--separate-boat',action='store_true',
                    help="leave donalds_boat out of zone 1000 (bake_boat.py bakes it as 1000_boat.ttm)")
    args=ap.parse_args()
    if args.grid_size<=0 or args.distance<=0:
        ap.error('grid size and distance must be positive')
    if args.zone=='all' or ',' in args.zone:
        import subprocess
        import street_catalog
        requested=street_catalog.ZONES if args.zone=='all' else tuple(int(z) for z in args.zone.split(','))
        for z in requested:
            command=[sys.executable,'-I',str(Path(__file__).resolve()),'--zone',str(z),
                     '--resources',args.resources,'--out',args.out,'--grid-size',str(args.grid_size),
                     '--distance',str(args.distance)]
            if args.preview:
                command.append('--preview')
            if args.separate_boat:
                command.append('--separate-boat')
            if args.points_only:
                command.append('--points-only')
            subprocess.run(command,check=True)
        return
    from panda3d.core import loadPrcFileData, BamCache
    BamCache.getGlobalPtr().setActive(False)
    loadPrcFileData('', 'window-type none\naudio-library-name null\nnotify-level warning\ntextures-power-2 none\nmodel-cache-dir')
    from direct.showbase.ShowBase import ShowBase
    base=ShowBase()
    import street_catalog
    zones=street_catalog.ZONES if args.zone=='all' else tuple(int(z) for z in args.zone.split(','))
    paths=[]
    for z in zones:
        print(f'Baking zone {z}',flush=True)
        paths.append(bake(z,args,base))
    base.destroy()
    if args.preview:
        import subprocess
        for path in paths:
            subprocess.run([sys.executable,'-I',str(HERE/'street_preview.py'),str(path),
                            str(ROOT/'sdmc-out/previews/streets')],check=True)


if __name__=='__main__':
    main()
