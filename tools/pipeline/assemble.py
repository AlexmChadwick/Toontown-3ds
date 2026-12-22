"""Assemble a parsed DNA tree into a Panda3D scene graph.

Re-implements the placement rules of the game's DNA loader (groups, props,
landmark and flat buildings, walls, windows, cornices, doors, sign boards and
sign graphics, streets) so the offline baker sees the same geometry the game
shows. Written from a reading of the placement semantics, not a code port.

Things deliberately kept from the source models:
  * CollisionNodes stay in the graph (a later collision baker reads them).
  * Hidden nodes (3D door panels, door holes) stay hidden; extract.py skips them.

Decals: the game marks wall/door/sign GeomNodes with DecalEffect and draws their
children on top. extract.py knows nothing about decals, so after assembly every
child of a decal base GeomNode is moved under a holder node named
``__decalN__`` (N = decal nesting depth). Feed :data:`LAYER_RULES` to
``extract.Extractor(layer_rules=...)`` and the runtime depth bias does the rest.

Top-level visgroups are tagged ``dna_visgroup=<name>`` for later chunking.
"""
import math
import random
from collections import Counter

from panda3d.core import (BillboardEffect, DecalEffect, GeomNode, GeomVertexReader, Mat4,
                          ModelNode, NodePath, PandaNode, Vec3)

MAX_DECAL_DEPTH = 4
DECAL_PUSH = 0.03   # units each decal level is lifted off its base (see lift_decals)
LAYER_RULES = [(f'__decal{n}__', n) for n in range(1, MAX_DECAL_DEPTH + 1)]
VISGROUP_TAG = 'dna_visgroup'

# Window placement (fractions of the wall, which is a unit square scaled by
# width x height). Index = window count.
_WINDOW_SLOTS = {
    1: [(0.5, 0.5)],
    2: [(1 / 3, 0.5), (2 / 3, 0.5)],
    3: [(0.33, 0.66), (0.5, 0.33), (0.66, 0.66)],
    4: [(0.33, 0.75), (0.66, 0.75), (0.33, 0.25), (0.66, 0.25)],
}
_POS_JITTER = 0.025
_HPR_JITTER = 6.0
_SCALE_JITTER = 0.025

# Property keywords: plain values, never traversed as children.
_PROPERTIES = {
    'code', 'pos', 'hpr', 'nhpr', 'scale', 'color', 'width', 'height', 'count', 'title',
    'article', 'building_type', 'vis', 'anim', 'cell_id', 'texture', 'kern', 'wiggle',
    'stumble', 'stomp', 'indent', 'flags', 'letters',
}
# Blocks with no geometry for us.
_IGNORED = {'suit_edge', 'store_suit_point', 'battle_cell'}

WHITE = (1.0, 1.0, 1.0, 1.0)


def _hpr(node):
    # 'nhpr' is the modern convention. Legacy 'hpr' would need the old->new HPR
    # conversion; for heading-only rotations (all TTC data) they are identical.
    c = node.find('nhpr')
    if c is None:
        c = node.find('hpr')
    if c is None or len(c.values) < 3:
        return (0.0, 0.0, 0.0)
    return tuple(float(v) for v in c.values[:3])


class Assembler:
    def __init__(self, storage, seed=1):
        self.storage = storage
        self.rng = random.Random(seed)
        self.flat_nodes = {}  # DNA node identity survives duplicate building names
        self.unresolved = Counter()   # code -> uses that failed to resolve
        self.skipped = Counter()      # feature -> count
        self.wall_height = 0.0
        self.billboards_crossed = 0
        self.lods_reduced = 0
        self.sign_letters = 0
        self.sign_baselines = 0

    # -- helpers -----------------------------------------------------------
    def _find(self, code):
        np_ = self.storage.find_node(code) if code else None
        if np_ is None or np_.isEmpty():
            self.unresolved[code] += 1
            return None
        return np_

    def _jitter(self, amount):
        return self.rng.random() * amount - amount / 2.0

    def _children(self, dnode, parent):
        for c in dnode.children:
            self.traverse(c, parent)

    # -- dispatch ----------------------------------------------------------
    def traverse(self, dnode, parent):
        kind = dnode.kind
        if kind in _PROPERTIES or kind in _IGNORED:
            return None
        fn = getattr(self, '_t_' + kind, None)
        if fn is None:
            self.skipped[kind] += 1
            return None
        return fn(dnode, parent)

    def _t_root(self, d, parent):
        self._children(d, parent)
        return parent

    def _t_group(self, d, parent):
        np_ = parent.attachNewNode(PandaNode(d.name or 'group'))
        self._children(d, np_)
        return np_

    def _t_visgroup(self, d, parent):
        np_ = parent.attachNewNode(PandaNode(d.name or 'visgroup'))
        np_.setTag(VISGROUP_TAG, d.name or '')
        self._children(d, np_)
        return np_

    def _t_node(self, d, parent):
        np_ = parent.attachNewNode(PandaNode(d.name or 'node'))
        np_.setPosHprScale(d.vec('pos', (0, 0, 0)), _hpr(d), d.vec('scale', (1, 1, 1)))
        self._children(d, np_)
        return np_

    def _t_prop(self, d, parent):
        code = d.get('code', '')
        if code == 'DCS':
            # Empty placeholder node (NPC origins etc.).
            mn = ModelNode(d.name or 'DCS')
            mn.setPreserveTransform(ModelNode.PT_net)
            np_ = parent.attachNewNode(mn)
        else:
            src = self._find(code)
            if src is None:
                return None
            np_ = src.copyTo(parent)
            np_.setName(d.name or code)
        np_.setPosHprScale(d.vec('pos', (0, 0, 0)), _hpr(d), d.vec('scale', (1, 1, 1)))
        # A color *scale*, so vertex/poly colors already in the model survive.
        np_.setColorScale(d.vec('color', WHITE))
        if d.kind != 'prop':
            np_.setTag('DNAAnim', str(d.get('anim', '')))
        if d.kind != 'prop' or np_.getName().startswith('animated_prop_'):
            # anim_props: Dreamland's SleepingHydrantAnimatedProp node holds prop_DL_hydrant.
            np_.setTag('DNACode', code)
        self._children(d, np_)
        return np_

    _t_anim_prop = _t_prop
    _t_interactive_prop = _t_prop

    def _t_street(self, d, parent):
        src = self._find(d.get('code', ''))
        if src is None:
            return None
        np_ = src.copyTo(parent)
        np_.setName(d.name or 'street')
        tex_codes = [c.values[0] for c in d.find_all('texture') if c.values]
        colors = [c for c in d.find_all('color')]
        for i, suffix in enumerate(('_street', '_sidewalk', '_curb')):
            part = np_.find('**/*' + suffix)
            if part.isEmpty():
                continue
            if i < len(tex_codes):
                tex = self.storage.find_texture(tex_codes[i])
                if tex is None:
                    self.unresolved['texture:' + tex_codes[i]] += 1
                else:
                    part.setTexture(tex, 1)
            if i < len(colors) and len(colors[i].values) >= 4:
                part.setColorScale(*[float(v) for v in colors[i].values[:4]])
        np_.setPosHprScale(d.vec('pos', (0, 0, 0)), _hpr(d), d.vec('scale', (1, 1, 1)))
        return np_

    # -- landmark buildings ------------------------------------------------
    def _t_landmark_building(self, d, parent):
        src = self._find(d.get('code', ''))
        if src is None:
            return None
        np_ = src.copyTo(parent)
        np_.setName(d.name or 'landmark')
        np_.setPosHprScale(d.vec('pos', (0, 0, 0)), _hpr(d), d.vec('scale', (1, 1, 1)))
        # Wall 'color' on landmarks is parsed but unused by the game.
        self._children(d, np_)
        if d.get('building_type', '') != 'hq':
            o = np_.find('**/*door_origin')
            if not o.isEmpty():
                o.removeNode()
        o = np_.find('**/*sign_origin')
        if not o.isEmpty():
            o.removeNode()
        # Toon HQs carry their own doors (door_N: leftDoor_N, rightDoor_N, door_flat_N with the
        # doorFrameHole decals). Closed, DistributedDoor shows only the flat's painted doors:
        # hideIfHasFlat hides the leaves and the black holes appear only while a door is open.
        # Baking them visible gave every Toon HQ two black doorways.
        for h in np_.findAllMatches('**/doorFrameHole*'):
            h.hide()
        for flat in np_.findAllMatches('**/door_flat_*'):
            for leaf in flat.getParent().findAllMatches('leftDoor_*') + flat.getParent().findAllMatches('rightDoor_*'):
                leaf.hide()
        return np_

    def _t_anim_building(self, d, parent):
        # Silly Street's Toontown Sign Factory (tt_r_ara_ttc_B2): a landmark whose model is a
        # Character. GenericAnimatedBuilding only poses it ('buildings-animate' is off), so it
        # stands still; the bind pose is what the static model shows. Its door is part of the
        # model (no DNA door), and write_points takes the door anchor from its door_origin.
        src = self._find(d.get('code', ''))
        if src is None:
            return None
        np_ = src.copyTo(parent)
        np_.setName(d.name or 'anim_building')
        np_.setPosHprScale(d.vec('pos', (0, 0, 0)), _hpr(d), d.vec('scale', (1, 1, 1)))
        self._children(d, np_)
        o = np_.find('**/*sign_origin')
        if not o.isEmpty():
            o.removeNode()
        return np_

    @staticmethod
    def _decal_base(parent, patterns):
        """First GeomNode at/under the first match of patterns, made a decal base."""
        front = NodePath()
        for pat in patterns:
            front = parent.find(pat)
            if not front.isEmpty():
                break
        if front.isEmpty():
            return NodePath()
        if not front.node().isGeomNode():
            front = front.find('**/+GeomNode')
            if front.isEmpty():
                return NodePath()
        front.node().setEffect(DecalEffect.make())
        return front

    def _t_door(self, d, parent):
        front = self._decal_base(parent, ['**/*_front'])
        if front.isEmpty():
            front = parent
        src = self._find(d.get('code', ''))
        if src is None:
            return None
        origin = parent.find('**/*door_origin')
        if origin.isEmpty():
            self.skipped['door without door_origin'] += 1
            return None
        door = src.copyTo(front)
        door.setPosHprScale(origin, (0, 0, 0), (0, 0, 0), (1, 1, 1))
        color = d.vec('color', WHITE)
        door.setColor(color)
        self._setup_door_parts(door, parent, color)
        return door

    @staticmethod
    def _setup_door_parts(door, building, color):
        hole_l = door.find('door_*_hole_left')
        hole_r = door.find('door_*_hole_right')
        left = door.find('door_*_left')
        right = door.find('door_*_right')
        flat = door.find('door_*_flat')
        if not flat.isEmpty():
            # The holes sit on the frame as decals; the 3D swinging panels are
            # pulled out and hidden until a door opens.
            for h in (hole_l, hole_r):
                if not h.isEmpty():
                    h.wrtReparentTo(flat)
            flat.node().setEffect(DecalEffect.make())
            for p in (left, right):
                if not p.isEmpty():
                    p.wrtReparentTo(building)
                    p.hide()
        for h in (hole_l, hole_r):
            if not h.isEmpty():
                h.hide()
                h.setColor(0, 0, 0, 1)
        for p in (left, right):
            if not p.isEmpty():
                p.setColor(color)
        trig = door.find('door_*_trigger')
        if not trig.isEmpty():
            trig.wrtReparentTo(building)

    # -- signs -------------------------------------------------------------
    def _t_sign(self, d, parent):
        front = self._decal_base(parent, ['**/sign_decal', '**/*_front'])
        origin = parent.find('**/*sign_origin')
        if front.isEmpty() or origin.isEmpty():
            self.skipped['sign without sign_origin/front'] += 1
            return None
        code = d.get('code', '')
        if code:
            src = self._find(code)
            if src is None:
                return None
            sign = src.copyTo(front)
            sign.setName('sign')
        else:
            sign = front.attachNewNode(ModelNode('sign'))
        sign.setPosHprScale(origin, d.vec('pos', (0, 0, 0)), _hpr(d), d.vec('scale', (1, 1, 1)))
        sign.setColor(d.vec('color', WHITE))
        self._children(d, sign)
        return sign

    def _t_baseline(self, d, parent):
        from sign_text import assemble_baseline
        return assemble_baseline(self, d, parent)

    # -- flat buildings ----------------------------------------------------
    def _t_flat_building(self, d, parent):
        self.wall_height = 0.0
        width = float(d.get('width', 10.0))
        bnp = parent.attachNewNode(PandaNode(d.name or 'flat_building'))
        self.flat_nodes[d] = bnp
        inner = bnp.attachNewNode(PandaNode((d.name or 'flat_building') + '-internal'))
        inner.setScale(width, 1, 1)
        bnp.setPosHpr(d.vec('pos', (0, 0, 0)), _hpr(d))
        for c in d.children:
            if c.kind == 'wall':
                self._wall(c, inner)
            else:
                self.traverse(c, bnp)
        if self.wall_height == 0.0:
            self.skipped['flat_building without walls'] += 1
            return bnp
        barrier = self._find('wall_camera_barrier')
        if barrier is not None:
            b = barrier.copyTo(inner)
            b.setScale(1, 1, self.wall_height)
            b.wrtReparentTo(parent)
        return bnp

    def _wall(self, d, inner):
        src = self._find(d.get('code', ''))
        height = float(d.get('height', 10.0))
        if src is None:
            self.wall_height += height
            return None
        w = src.copyTo(inner)
        w.setPosHprScale((0, 0, self.wall_height), (0, 0, 0), (1, 1, height))
        w.setColor(d.vec('color', WHITE))
        if w.node().isGeomNode():
            w.node().setEffect(DecalEffect.make())
        else:
            g = w.find('**/+GeomNode')
            if not g.isEmpty():
                g.node().setEffect(DecalEffect.make())
        for c in d.children:
            if c.kind == 'windows':
                self._windows(c, w)
            elif c.kind == 'cornice':
                self._cornice(c, w)
            elif c.kind == 'flat_door':
                self._flat_door(c, w)
            else:
                self.traverse(c, w)
        self.wall_height += height
        return w

    def _windows(self, d, wall):
        count = int(d.get('count', 1))
        if count <= 0:
            return
        if count not in _WINDOW_SLOTS:
            self.skipped[f'windows count {count}'] += 1
            return
        code = d.get('code', '')
        width = wall.getParent().getSx()
        base = 1.0 if width <= 5.0 else 1.15 if width <= 10.0 else 1.3
        color = d.vec('color', WHITE)
        # One roll and scale wiggle per windows group, then a position wiggle per window.
        roll = self._jitter(_HPR_JITTER)
        s = base + self._jitter(_SCALE_JITTER)
        for i, (x, z) in enumerate(_WINDOW_SLOTS[count]):
            wcode = code
            if count == 2 and len(code) >= 2:
                # A pair faces each other: left uses the _ur model, right the _ul.
                wcode = code[:-2] + ('ur' if i == 0 else 'ul')
            src = self._find(wcode)
            jx, jz = self._jitter(_POS_JITTER), self._jitter(_POS_JITTER)
            if src is None:
                continue
            win = src.copyTo(wall)
            win.setColor(color)
            win.setScale(NodePath(), s, s, s)
            win.setPos(x + jx, 0, z + jz)
            win.setHpr(0, 0, roll)

    def _cornice(self, d, wall):
        src = self._find(d.get('code', ''))
        if src is None:
            return
        height = wall.getSz()
        width = wall.getParent().getSx()
        top = self.wall_height + height
        color = d.vec('color', WHITE)
        dpart = src.find('**/*_d')
        if not dpart.isEmpty():
            c = dpart.copyTo(wall)
            c.setPosHprScale((0, 0, 1), (0, 0, 0), (1, width / height, width / height))
            c.setColor(color)
        ndpart = src.find('**/*_nd')
        if not ndpart.isEmpty():
            c = ndpart.copyTo(wall.getParent())
            c.setPosHprScale((0, 0, top), (0, 0, 0), (1, width, width))
            c.setColor(color)

    def _flat_door(self, d, wall):
        src = self._find(d.get('code', ''))
        if src is None:
            return
        door = src.copyTo(wall)
        door.setScale(NodePath(), 1, 1, 1)
        door.setPosHpr(0.5, 0, 0, 0, 0, 0)
        door.setColor(d.vec('color', WHITE))
        # libtoontown's DNAFlatDoor keeps no door trigger: a flat door cannot be entered, it only
        # carries the KnockKnockDoorSphere_<block> (tools/pipeline/bake_knock_doors.py).
        for coll in door.findAllMatches('**/+CollisionNode'):
            if 'trigger' in coll.getName():
                coll.removeNode()

    # DNA 'wall'/'windows'/'cornice' outside a flat building: not meaningful.
    def _t_wall(self, d, parent):
        self.skipped['wall outside flat_building'] += 1

    _t_windows = _t_cornice = _t_flat_door = _t_wall


def _facing(np_, root):
    """Area-weighted mean face normal of visible geometry under np_, in root space."""
    total = Vec3(0, 0, 0)
    for gnp in [np_] + list(np_.findAllMatches('**/+GeomNode')):
        if not isinstance(gnp.node(), GeomNode) or gnp.isHidden():
            continue
        mat = gnp.getMat(root)
        flip = mat.getUpper3().determinant() < 0
        for geom in gnp.node().getGeoms():
            reader = GeomVertexReader(geom.getVertexData(), 'vertex')
            pts = []
            while not reader.isAtEnd():
                pts.append(mat.xformPoint(reader.getData3()))
            for prim in geom.getPrimitives():
                prim = prim.decompose()
                if prim.getNumVerticesPerPrimitive() != 3:
                    continue
                for k in range(prim.getNumPrimitives()):
                    s0 = prim.getPrimitiveStart(k)
                    a, b, c = (pts[prim.getVertex(s0 + j)] for j in range(3))
                    n = (b - a).cross(c - a)
                    total += -n if flip else n
    return total


def lift_decals(root, push=DECAL_PUSH):
    """Move children of every decal-base GeomNode under ``__decalN__`` holders.

    Each holder is also nudged ``push`` units (in root space) along the facing
    direction of its decal geometry, so coplanar decals survive the int16 vertex
    quantization in the baked file instead of z-fighting with their base.
    """
    def visit(np_, depth):
        node = np_.node()
        children = list(np_.getChildren())
        if isinstance(node, GeomNode) and node.getEffect(DecalEffect.getClassType()) and children:
            depth = min(depth + 1, MAX_DECAL_DEPTH)
            holder = np_.attachNewNode(PandaNode(f'__decal{depth}__'))
            for c in children:
                c.reparentTo(holder)
            node.clearEffect(DecalEffect.getClassType())
            if push:
                n = _facing(holder, root)
                if n.length() > 1e-9:
                    n.normalize()
                    inv = Mat4(np_.getMat(root))
                    if inv.invertInPlace():
                        holder.setPos(inv.xformVec(n * push))
            children = [holder]
        for c in children:
            visit(c, depth)
    visit(root, 0)


def cross_billboards(root):
    """Replace BillboardEffect sprites (tree leaves, lamp heads, roof pigs) by static
    two-sided crossed quads, since the baked format has no billboards yet.

    The extra copy is named ``<name>__bbx`` and both are tagged ``billboard=1`` so a
    future runtime billboard path can find them. Returns the number converted.

    The effect may sit on any node, not only a GeomNode: Acorn Acres' 121 golf_flowers
    sprites carry it on a PandaNode above their card, so they baked frozen at one
    heading and read as edge-on sticks. The topmost billboard node of a subtree is
    crossed (a nested one, like each gag shop's chimney inside o26, goes with it).
    """
    kind = BillboardEffect.getClassType()
    count = 0
    done = []
    for gnp in root.findAllMatches('**'):
        if not gnp.node().getEffect(kind) or any(d.isAncestorOf(gnp) for d in done):
            continue
        gnp.node().clearEffect(kind)
        for sub in gnp.findAllMatches('**'):
            sub.node().clearEffect(kind)
        gnp.setTwoSided(True)
        gnp.setTag('billboard', '1')
        x = gnp.copyTo(gnp.getParent())
        x.setName(gnp.getName() + '__bbx')
        x.setMat(Mat4.rotateMat(90, Vec3(0, 0, 1)) * gnp.getMat())
        done.append(gnp)
        count += 1
    return count


def keep_near_lod(root):
    """Stashes every LODNode child except the highest-detail one (the switch nearest the camera).

    The bake walks every GeomNode, so a model with a LODNode baked all of its levels on top of
    each other: the trolley station in every playground and each TTC street's animated
    hydrant, mailbox and trash can (tt_r_ara_ttc_*: high/med/low, each with its own 0.5 alpha
    drop shadow, so the shadows stacked to a near-black blob three times the triangles).
    Upstream shows the high level up close; the far mesh is simplified from it anyway.
    Returns the number of LODNodes reduced.
    """
    count = 0
    for lnp in root.findAllMatches('**/+LODNode'):
        lod = lnp.node()
        n = min(lod.getNumSwitches(), lnp.getNumChildren())
        if n < 2:
            continue
        keep = min(range(n), key=lambda i: lod.getOut(i))
        for i, child in enumerate(list(lnp.getChildren())):
            if i != keep:
                child.stash()
        count += 1
    return count


def assemble(dna_root, storage, seed=1, name='dna', billboards='cross'):
    """Build a NodePath for a parsed DNA tree. Returns (root, Assembler) for reporting."""
    root = NodePath(PandaNode(name))
    asm = Assembler(storage, seed)
    asm.traverse(dna_root, root)
    asm.lods_reduced = keep_near_lod(root)
    lift_decals(root)
    if billboards == 'cross':
        asm.billboards_crossed = cross_billboards(root)
    return root, asm
