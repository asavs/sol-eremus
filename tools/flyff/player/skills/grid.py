"""The walkability grid the travel reflex paths over, and the script that builds it from a private pack.

  python3 tools/flyff/player/skills/grid.py build PACK SELECTION.json OUT.grid [--scenarios S.json] [--cell 1.0]
  python3 tools/flyff/player/skills/grid.py route OUT.grid SX SZ GX GZ [--level N]
  python3 tools/flyff/player/skills/grid.py check OUT.grid POINTS.json [--level N]

The grid is derived game data: build it on a machine that holds the pack, keep it out of Git and Drive, and move it
by private transfer. Coordinates are the trace's server frame (x east, z north) on both sides.

What blocks a cell, from the original's ground movement: terrain attributes NOWALK, NOMOVE and DIE (the pack keeps
them per tile in flags.png), and any authored static collision surface between knee height (0.4 m, where the client
probes for collision) and head height above the ground. The client has no terrain slope angle limit, so slope only
adds cost unless --max-slope-deg asks for a hard limit. Water deeper than --wade-m adds cost (or blocks with
--water-blocks). Respawn regions (rgn.json, levels from the movers sheet) add cost by the character's level at query
time; live movers add cost around them.
"""

import argparse
import heapq
import json
import math
import struct
import sys
import zlib
from pathlib import Path

FORMAT = "flyff-player-grid/v2"
REASONS = {0: "open", 1: "attribute", 2: "object wall", 3: "off map"}
BLOCKED = 255
KNEE_M, HEAD_M = 0.4, 1.8
WALL_MAX_NY = 0.7
ATTR_BLOCKS = {1, 3, 4}
REGION_COST, MOVER_COST, MOVER_RADIUS_M, WATER_COST = 25, 40, 10.0, 30
MAX_SPACING_M = 12.0


class Grid:
    """Cell costs over a rectangle: 1 is open ground, higher is costlier, BLOCKED never entered."""

    def __init__(self, x0, z0, cell, nx, nz, cost, regions=(), meta=None, reason=None):
        self.x0, self.z0, self.cell, self.nx, self.nz = x0, z0, cell, nx, nz
        self.cost = bytearray(cost)
        self.reason = bytearray(reason) if reason is not None else bytearray(nx * nz)
        self.regions = list(regions)
        self.meta = meta or {}
        self.learned = set()

    @classmethod
    def load(cls, path):
        data = Path(path).read_bytes()
        n = struct.unpack_from("<I", data)[0]
        h = json.loads(data[4:4 + n])
        if h.get("format") != FORMAT:
            raise ValueError(f"{path}: not a {FORMAT} grid")
        cells = h["nx"] * h["nz"]
        body = data[4 + n:]
        if len(body) != 2 * cells:
            raise ValueError(f"{path}: expected cost and reason layers of {cells} cells, found {len(body)} bytes")
        return cls(h["x0"], h["z0"], h["cell"], h["nx"], h["nz"], body[:cells], h.get("regions") or [], h.get("meta"),
                   body[cells:])

    def save(self, path):
        h = json.dumps({"format": FORMAT, "x0": self.x0, "z0": self.z0, "cell": self.cell, "nx": self.nx, "nz": self.nz,
                        "regions": self.regions, "meta": self.meta}).encode()
        Path(path).write_bytes(struct.pack("<I", len(h)) + h + bytes(self.cost) + bytes(self.reason))

    def ij(self, x, z):
        return int((x - self.x0) // self.cell), int((z - self.z0) // self.cell)

    def xz(self, i, j):
        return self.x0 + (i + 0.5) * self.cell, self.z0 + (j + 0.5) * self.cell

    def inside(self, i, j):
        return 0 <= i < self.nx and 0 <= j < self.nz

    def base(self, i, j):
        return self.cost[j * self.nx + i]

    def block(self, x, z, radius=1.0):
        """Learn that the ground around (x, z) cannot be walked (a stall the grid did not predict)."""
        ci, cj = self.ij(x, z)
        r = max(0, int(radius / self.cell))
        for dj in range(-r, r + 1):
            for di in range(-r, r + 1):
                if di * di + dj * dj <= r * r:
                    self.learned.add((ci + di, cj + dj))

    def extra(self, level, movers):
        """Query-time cost: spawn regions whose monsters outclass the character, and live hostile movers."""
        rects = []
        for r in self.regions:
            if (r.get("level") or 0) > level + 2 or (r.get("aggressive") and (r.get("level") or 0) >= level):
                x0, z0, x1, z1 = r["rect"]
                m = 8.0 if r.get("aggressive") else 2.0
                rects.append((x0 - m, z0 - m, x1 + m, z1 + m))
        pts = [(m["pos"]["x"], m["pos"]["z"]) for m in movers if m.get("pos")]

        def cost(x, z):
            c = sum(REGION_COST for x0, z0, x1, z1 in rects if x0 <= x <= x1 and z0 <= z <= z1)
            c += sum(MOVER_COST for mx, mz in pts if (x - mx) ** 2 + (z - mz) ** 2 <= MOVER_RADIUS_M ** 2)
            return c
        return cost

    def explain(self, x, z, radius_m=20.0):
        """Why the ground around (x, z) is blocked: cell counts by reason within radius_m."""
        ci, cj = self.ij(x, z)
        r = int(radius_m / self.cell)
        out = {}
        for dj in range(-r, r + 1):
            for di in range(-r, r + 1):
                i, j = ci + di, cj + dj
                if self.inside(i, j) and di * di + dj * dj <= r * r:
                    name = REASONS[self.reason[j * self.nx + i]] if self.base(i, j) == BLOCKED else "open"
                    out[name] = out.get(name, 0) + 1
        return out

    def nearest_open(self, x, z, radius_m=40.0):
        """The open cell nearest (x, z) within radius_m, for a goal that falls on blocked ground."""
        ci, cj = self.ij(x, z)
        r = int(radius_m / self.cell)
        best = None
        for dj in range(-r, r + 1):
            for di in range(-r, r + 1):
                i, j = ci + di, cj + dj
                if self.inside(i, j) and self.base(i, j) != BLOCKED and (i, j) not in self.learned:
                    d = di * di + dj * dj
                    if d <= r * r and (best is None or d < best[0]):
                        best = (d, i, j)
        return self.xz(best[1], best[2]) if best else None

    def path(self, start, goal, level=1, movers=(), reach=2.0, margin_m=120.0, max_nodes=600000):
        """A* over 8-neighbour cells; returns the cell-centre path from start to within `reach` of goal, or None.
        A goal on blocked ground is moved to the nearest open cell; `self.goal_shift_m` says how far."""
        self.goal_shift_m = self.start_shift_m = 0.0
        self.why = None
        gi, gj = self.ij(*goal)
        if self.inside(gi, gj) and (self.base(gi, gj) == BLOCKED or (gi, gj) in self.learned):
            moved = self.nearest_open(*goal)
            if moved is None:
                self.why, self.goal_shift_m = "goal_unreachable", None
                return None
            self.goal_shift_m = round(math.dist(moved, goal), 1)
            goal = moved
        si, sj = self.ij(*start)
        if self.inside(si, sj) and self.base(si, sj) == BLOCKED:
            moved = self.nearest_open(*start)
            if moved is None:
                self.why, self.start_shift_m = "start_unreachable", None
                return None
            self.start_shift_m = round(math.dist(moved, start), 1)
            start = moved
            si, sj = self.ij(*start)
        gi, gj = self.ij(*goal)
        if not self.inside(si, sj) or not self.inside(gi, gj):
            self.why = "off_grid"
            return None
        m = int(margin_m / self.cell)
        lo_i, hi_i = max(0, min(si, gi) - m), min(self.nx - 1, max(si, gi) + m)
        lo_j, hi_j = max(0, min(sj, gj) - m), min(self.nz - 1, max(sj, gj) + m)
        extra = self.extra(level, movers)
        r2 = (reach / self.cell) ** 2
        open_, came, g = [(0.0, si, sj)], {(si, sj): None}, {(si, sj): 0.0}
        seen = 0
        while open_:
            _, i, j = heapq.heappop(open_)
            if (i - gi) ** 2 + (j - gj) ** 2 <= r2:
                out, k = [], (i, j)
                while k is not None:
                    out.append(self.xz(*k))
                    k = came[k]
                return out[::-1]
            seen += 1
            if seen > max_nodes:
                self.why = "search_limit"
                return None
            gc = g[(i, j)]
            for di, dj, step in ((1, 0, 1.0), (-1, 0, 1.0), (0, 1, 1.0), (0, -1, 1.0),
                                 (1, 1, 1.4142), (1, -1, 1.4142), (-1, 1, 1.4142), (-1, -1, 1.4142)):
                ni, nj = i + di, j + dj
                if not (lo_i <= ni <= hi_i and lo_j <= nj <= hi_j) or (ni, nj) in self.learned:
                    continue
                b = self.base(ni, nj)
                if b == BLOCKED or (di and dj and (self.base(i + di, j) == BLOCKED or self.base(i, j + dj) == BLOCKED)):
                    continue
                ng = gc + step * (b + extra(*self.xz(ni, nj)))
                if ng < g.get((ni, nj), 1e18):
                    g[(ni, nj)], came[(ni, nj)] = ng, (i, j)
                    h = math.hypot(ni - gi, nj - gj)
                    heapq.heappush(open_, (ng + h, ni, nj))
        self.why = "no_route"
        return None

    def clear(self, a, b):
        """True when the straight leg a→b crosses no blocked or learned-blocked cell and no costlier ground."""
        d = math.hypot(b[0] - a[0], b[1] - a[1])
        n = max(1, int(d / (self.cell * 0.5)))
        base_a = self.base(*self.ij(*a))
        for k in range(n + 1):
            x, z = a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n
            c = self.ij(x, z)
            if not self.inside(*c) or c in self.learned or self.base(*c) == BLOCKED or self.base(*c) > max(base_a, 1) + 2:
                return False
        return True

    def waypoints(self, path):
        """Shorten a cell path to corner waypoints at most MAX_SPACING_M apart, each leg clear."""
        if not path:
            return []
        out, k = [], 0
        while k < len(path) - 1:
            best = k + 1
            for t in range(k + 1, len(path)):
                if math.hypot(path[t][0] - path[k][0], path[t][1] - path[k][1]) > MAX_SPACING_M:
                    break
                if self.clear(path[k], path[t]):
                    best = t
            out.append(tuple(round(c, 1) for c in path[best]))
            k = best
        return out


def tri_samples(a, b, c, step):
    """Points over a triangle about `step` apart, edges included, so thin vertical walls still mark cells."""
    la = max(math.dist(a, b), math.dist(b, c), math.dist(c, a))
    n = max(1, int(la / step) + 1)
    for u in range(n + 1):
        for v in range(n + 1 - u):
            w = n - u - v
            yield tuple((a[i] * u + b[i] * v + c[i] * w) / n for i in range(3))


def png_gray(data):
    """Pixels of an 8-bit grayscale, non-interlaced PNG as (width, height, bytes)."""
    if data[:8] != b"\x89PNG\r\n\x1a\n":
        raise ValueError("not a PNG")
    pos, idat = 8, b""
    w = h = 0
    while pos < len(data):
        n, kind = struct.unpack_from(">I4s", data, pos)
        body = data[pos + 8:pos + 8 + n]
        if kind == b"IHDR":
            w, h, depth, color, _, _, interlace = struct.unpack(">IIBBBBB", body)
            if depth != 8 or color != 0 or interlace:
                raise ValueError("expected an 8-bit grayscale non-interlaced PNG")
        elif kind == b"IDAT":
            idat += body
        pos += 12 + n
    raw, out, prev = zlib.decompress(idat), bytearray(), bytearray(w)
    for y in range(h):
        f, line = raw[y * (w + 1)], bytearray(raw[y * (w + 1) + 1:(y + 1) * (w + 1)])
        for x in range(w):
            a = line[x - 1] if x else 0
            b, c = prev[x], prev[x - 1] if x else 0
            if f == 1:
                line[x] = (line[x] + a) & 255
            elif f == 2:
                line[x] = (line[x] + b) & 255
            elif f == 3:
                line[x] = (line[x] + (a + b) // 2) & 255
            elif f == 4:
                p = a + b - c
                pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                line[x] = (line[x] + (a if pa <= pb and pa <= pc else b if pb <= pc else c)) & 255
        out += line
        prev = line
    return w, h, bytes(out)


def num(v):
    return v.get("id") if isinstance(v, dict) else v


def quat_rotate(q, v):
    x, y, z, w = q
    tx, ty, tz = 2 * (y * v[2] - z * v[1]), 2 * (z * v[0] - x * v[2]), 2 * (x * v[1] - y * v[0])
    return (v[0] + w * tx + (y * tz - z * ty), v[1] + w * ty + (z * tx - x * tz), v[2] + w * tz + (x * ty - y * tx))


def build(pack_root, selection_path, out, cell=1.0, max_slope_deg=None, wade_m=0.9, water_blocks=False):
    """Bake the grid for the selected tiles from the pack: attributes, collision, slope cost, water, spawn regions."""
    root = Path(__file__).resolve().parents[4]
    sys.path.insert(0, str(root))
    from tools.flyff.collision import _triangles
    from tools.flyff.pack import Pack
    from tools.flyff.world import CELLS, compile_world

    pack = Pack(pack_root).verify()
    selection = json.loads(Path(selection_path).read_text())
    world = compile_world(pack, selection)
    mpu, span = world.mpu, CELLS * world.mpu
    tiles = sorted(world.tiles)
    tx0, tz0 = min(t[0] for t in tiles), min(t[1] for t in tiles)
    tx1, tz1 = max(t[0] for t in tiles) + 1, max(t[1] for t in tiles) + 1
    x0, z0 = tx0 * span, tz0 * span
    nx, nz = int((tx1 - tx0) * span / cell), int((tz1 - tz0) * span / cell)
    wdesc = next(w for w in pack.catalog("worlds")["worlds"]
                 if w["key"] == pack.catalog("worlds")["registry"][str(selection["world_id"])]["worldKey"])
    flags, water = {}, {}
    for item in wdesc["tiles"]:
        t = tuple(item["tile"])
        if t not in world.tiles:
            continue
        meta = pack.json(item["metadata"])
        flags[t] = png_gray(pack.path(meta["flags"]).read_bytes())[2] if meta.get("flags") else bytes((CELLS + 1) ** 2)
        if meta.get("waterHeight") and meta.get("waterTexture"):
            water[t] = (png_gray(pack.path(meta["waterHeight"]).read_bytes())[2],
                        png_gray(pack.path(meta["waterTexture"]).read_bytes())[2])

    def vertex(t, c, r):
        k = r * (CELLS + 1) + c
        return world.tiles[t].heights[k], flags[t][k]

    def water_surface(x, z):
        t = (int(x // span), int(z // span))
        if t not in water:
            return None
        pc, pr = min(15, int((x - t[0] * span) / mpu // 8)), min(15, int((z - t[1] * span) / mpu // 8))
        hgt, tex = water[t]
        return float(hgt[pr * 16 + pc]) if tex[pr * 16 + pc] & 3 == 2 else None

    def ground(x, z):
        """Bilinear terrain height and the attribute of the nearest vertex, or (None, None) off the tiles."""
        t = (int(x // span), int(z // span))
        if t not in world.tiles:
            return None, None
        fx, fz = (x - t[0] * span) / mpu, (z - t[1] * span) / mpu
        c, r = min(int(fx), CELLS - 1), min(int(fz), CELLS - 1)
        u, v = fx - c, fz - r
        hs = [vertex(t, c + dc, r + dr) for dr in (0, 1) for dc in (0, 1)]
        h = (hs[0][0] * (1 - u) + hs[1][0] * u) * (1 - v) + (hs[2][0] * (1 - u) + hs[3][0] * u) * v
        attr = hs[(1 if v >= 0.5 else 0) * 2 + (1 if u >= 0.5 else 0)][1]
        return h, attr

    cost, reason = bytearray(nx * nz), bytearray(nx * nz)
    heights = [None] * (nx * nz)
    wet = 0
    for j in range(nz):
        for i in range(nx):
            x, z = x0 + (i + 0.5) * cell, z0 + (j + 0.5) * cell
            h, attr = ground(x, z)
            heights[j * nx + i] = h
            cost[j * nx + i] = BLOCKED if h is None or attr in ATTR_BLOCKS else 1
            reason[j * nx + i] = 3 if h is None else 1 if attr in ATTR_BLOCKS else 0
            surface = water_surface(x, z) if h is not None else None
            if surface is not None and surface - h > wade_m and cost[j * nx + i] != BLOCKED:
                cost[j * nx + i] = BLOCKED if water_blocks else 1 + WATER_COST
                wet += 1
    slope_cost = 0
    for j in range(1, nz - 1):
        for i in range(1, nx - 1):
            k = j * nx + i
            if cost[k] == BLOCKED:
                continue
            hs = [heights[k + d] for d in (1, -1, nx, -nx)]
            if None in hs:
                continue
            grade = max(abs(hs[0] - hs[1]), abs(hs[2] - hs[3])) / (2 * cell)
            deg = math.degrees(math.atan(grade))
            if max_slope_deg is not None and deg > max_slope_deg:
                cost[k] = BLOCKED
            elif deg > 25:
                cost[k] = min(BLOCKED - 1, cost[k] + int((deg - 25) / 3))
                slope_cost += 1

    models = pack.catalog("models")
    meshes = {k.lower(): v for k, v in models["meshes"].items()}
    blocked_by_objects, baked = 0, 0
    cache = {}
    for t in tiles:
        for p in world.tiles[t].placements:
            if p.type_id != 0:
                continue
            source = models["bindings"].get(p.model_key, {}).get("source")
            ref = (meshes.get(f"client:{source}".lower()) or {}).get("collision") if source else None
            if ref is None:
                continue
            if ref not in cache:
                cache[ref] = _triangles(pack, ref)
            verts, tris = cache[ref]
            baked += 1
            world_v = []
            for v in verts:
                r = quat_rotate(p.rotation, (v[0] * p.scale[0], v[1] * p.scale[1], v[2] * p.scale[2]))
                world_v.append((p.position[0] + r[0], p.position[1] + r[1], -(p.position[2] + r[2])))
            for a, b, c in tris:
                pa, pb, pc = world_v[a], world_v[b], world_v[c]
                u = [pb[k] - pa[k] for k in range(3)]
                v = [pc[k] - pa[k] for k in range(3)]
                nrm = (u[1] * v[2] - u[2] * v[1], u[2] * v[0] - u[0] * v[2], u[0] * v[1] - u[1] * v[0])
                ln = math.sqrt(sum(c * c for c in nrm)) or 1.0
                if abs(nrm[1]) / ln > WALL_MAX_NY:
                    continue
                for x, y, z in tri_samples(pa, pb, pc, cell * 0.5):
                    i, j = int((x - x0) // cell), int((z - z0) // cell)
                    if not (0 <= i < nx and 0 <= j < nz):
                        continue
                    k = j * nx + i
                    h = heights[k]
                    if h is not None and KNEE_M <= y - h <= HEAD_M and cost[k] != BLOCKED:
                        cost[k], reason[k] = BLOCKED, 2
                        blocked_by_objects += 1

    levels = {}
    for row_id in pack.tables:
        row = pack.tables[row_id]
        if row.get("category") == "movers" and row.get("data"):
            cols = row["data"]["columns"]
            li = cols.index("dwLevel")
            for rec in row["data"]["records"]:
                levels[num(rec["key"])] = num(rec["values"][li])
    regions = []
    rgn = (wdesc.get("sidecars") or {}).get(".rgn") or {}
    for r in pack.json(rgn["asset"]) if rgn.get("asset") else []:
        if r.get("kind") != "respawn" or r.get("type_id") != 5:
            continue
        x0r, z0r, x1r, z1r = r["rect"]
        if x1r < x0 or z1r < z0 or x0r > x0 + nx * cell or z0r > z0 + nz * cell:
            continue
        regions.append({"mover": r["index"], "level": levels.get(r["index"]), "rect": r["rect"],
                        "aggressive": (r.get("attack_count") or 0) > 0, "count": r.get("count")})
    grid = Grid(x0, z0, cell, nx, nz, cost, regions, reason=reason, meta={
        "tiles": [list(t) for t in tiles], "mpu": mpu, "objects_baked": baked, "cells_blocked_by_objects": blocked_by_objects,
        "cells_with_slope_cost": slope_cost, "max_slope_deg": max_slope_deg, "wade_m": wade_m,
        "cells_deep_water": wet, "water_blocks": water_blocks, "regions": len(regions),
        "cells_blocked_by_attribute": sum(1 for r in reason if r == 1), "cells_off_map": sum(1 for r in reason if r == 3)})
    grid.save(out)
    return grid


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="mode", required=True)
    p = sub.add_parser("build")
    p.add_argument("pack")
    p.add_argument("selection")
    p.add_argument("out")
    p.add_argument("--cell", type=float, default=1.0)
    p.add_argument("--max-slope-deg", type=float)
    p.add_argument("--wade-m", type=float, default=0.9)
    p.add_argument("--water-blocks", action="store_true")
    p = sub.add_parser("route")
    p.add_argument("grid")
    p.add_argument("coords", nargs=4, type=float)
    p.add_argument("--level", type=int, default=1)
    p = sub.add_parser("check")
    p.add_argument("grid")
    p.add_argument("points", help='JSON list of {"name", "from": [x, z], "to": [x, z]}')
    p.add_argument("--level", type=int, default=1)
    a = ap.parse_args()
    if a.mode == "build":
        g = build(a.pack, a.selection, a.out, a.cell, a.max_slope_deg, a.wade_m, a.water_blocks)
        print(json.dumps({"nx": g.nx, "nz": g.nz, "x0": g.x0, "z0": g.z0, **g.meta}))
        return
    g = Grid.load(a.grid)
    jobs = ([{"name": "route", "from": a.coords[:2], "to": a.coords[2:]}] if a.mode == "route"
            else json.loads(Path(a.points).read_text()))
    for job in jobs:
        path = g.path(tuple(job["from"]), tuple(job["to"]), a.level)
        wps = g.waypoints(path) if path else None
        gi, gj = g.ij(*job["to"])
        si, sj = g.ij(*job["from"])
        print(json.dumps({"name": job["name"], "found": bool(path), "goal_cell": g.base(gi, gj) if g.inside(gi, gj) else None,
                          "start_cell": g.base(si, sj) if g.inside(si, sj) else None, "goal_shift_m": g.goal_shift_m,
                          "start_shift_m": g.start_shift_m, "why": g.why, "around_goal": g.explain(*job["to"]), "around_start": g.explain(*job["from"]),
                          "length_m": round(sum(
            math.dist(path[k], path[k + 1]) for k in range(len(path) - 1)), 1) if path else None, "waypoints": wps}))


if __name__ == "__main__":
    main()
