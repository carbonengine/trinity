# Tr2Painter paint benchmark (scratch, not part of any repo).
# Run under exefile with TRINITYPLATFORM=stub and TRINITYFLAVOR=<trinitydev|internal>; writes BENCH_OUT (json).
import json
import math
import os
import statistics
import sys
import time

import blue

FLAVOR = os.environ.get("TRINITYFLAVOR", "trinitydev")
PLATFORM = os.environ.get("TRINITYPLATFORM", "stub")
OUT = os.environ.get("BENCH_OUT")
REPEATS = int(os.environ.get("BENCH_REPEATS", "3"))

# --- the probe's painter and brush (painteractions.py) ---------------------------------------------
SCAR_RADIUS_M = 4.0
SCAR_COOL_S = 1.5
HEAT_GLOW = 8.0
ALIVE_TIME_S = 3.0 * SCAR_COOL_S
ALIVE_RADIUS_M = 1.0
ALIVE_FALLOFF = 0.13
HEAT_KEYS = 32
TEXEL = 0.33
HALF = 48 * (595.0 / 48) / 2.0 + SCAR_RADIUS_M           # dim 48 asteroid + _BOUNDS_PAD_M
CAPACITIES = (32768, 4096, 4096, 1 << 20)
FRAME_S = 1.0 / 112.0                                      # the probe's dx12 frame rate while tracing
SURFACE_Z = 0.0
RADIUS = 150.0                                             # about the smiley's face radius


def saturate(v):
    return min(max(v, 0.0), 1.0)


def lerp3(a, b, t):
    return tuple(x + (y - x) * t for x, y in zip(a, b))


def scar_heat_color(t):
    red, orange, white = (1.0, 0.10, 0.02), (1.0, 0.42, 0.07), (1.0, 0.82, 0.55)
    return lerp3(lerp3(red, orange, saturate((t - 0.15) / 0.35)), white, saturate((t - 0.55) / 0.45))


def heat_curve(trinity):
    curve = trinity.Tr2CurveColor()
    for i in range(HEAT_KEYS + 1):
        t = i / HEAT_KEYS
        heat = math.exp(-3.0 * t * ALIVE_TIME_S / SCAR_COOL_S)
        r, g, b = (c * heat * heat for c in scar_heat_color(heat))
        curve.AddKey(t, (r, g, b, heat), trinity.Tr2CurveInterpolation.LINEAR)
    return curve


def make_brush(trinity, **overrides):
    brush = trinity.Tr2PainterBrush()
    brush.stainRadius = SCAR_RADIUS_M
    brush.stainValue = (1.0, 0.0, 0.0, 0.0)
    brush.aliveRadius = ALIVE_RADIUS_M
    brush.aliveFalloff = ALIVE_FALLOFF
    brush.aliveTime = ALIVE_TIME_S
    brush.aliveIntensity = HEAT_GLOW
    brush.aliveColor = heat_curve(trinity)
    for name, value in overrides.items():
        setattr(brush, name, value)
    return brush


def make_painter(trinity):
    painter = trinity.Tr2Painter()
    painter.metresPerUnit = 1.0
    painter.texelSize = TEXEL
    painter.boundsMin = (-HALF, -HALF, -HALF)
    painter.boundsMax = (HALF, HALF, HALF)
    return painter


def arc_points(start_angle, count, step):
    # Points along a circle on the surface, `step` metres apart
    dtheta = step / RADIUS
    return [(RADIUS * math.cos(start_angle + i * dtheta), RADIUS * math.sin(start_angle + i * dtheta), SURFACE_Z)
            for i in range(count + 1)]


# --- workloads ----------------------------------------------------------------------------------

def run_traced(trinity, pool, brush_overrides, segments=800, step=1.25, now0=1000.0):
    painter = make_painter(trinity)
    brush = make_brush(trinity, **brush_overrides)
    points = arc_points(0.3, segments, step)
    now = now0
    pool.Update(now)
    before = pool.GetStats()
    wall = 0.0
    for a, b in zip(points, points[1:]):
        t0 = time.perf_counter()
        painter.PaintSegment(a, b, brush, 0.0)
        wall += time.perf_counter() - t0
        now += FRAME_S
        pool.Update(now)
    after = pool.GetStats()
    result = summarize(before, after, segments, wall, frames=segments)
    result["stainBricks"] = painter.stainBrickCount
    del painter
    pool.Update(now)
    return result, now


def run_instant(trinity, pool, brush_overrides, segments=600, step=2.0, now0=1000.0):
    painter = make_painter(trinity)
    brush = make_brush(trinity, **brush_overrides)
    points = arc_points(2.0, segments, step)
    now = now0
    pool.Update(now)
    before = pool.GetStats()
    t0 = time.perf_counter()
    for a, b in zip(points, points[1:]):
        painter.PaintSegment(a, b, brush, 0.0)
    wall = time.perf_counter() - t0
    now += FRAME_S
    pool.Update(now)
    after = pool.GetStats()
    result = summarize(before, after, segments, wall, frames=1)
    result["stainBricks"] = painter.stainBrickCount
    del painter
    pool.Update(now)
    return result, now


def summarize(before, after, segments, wall, frames):
    def delta(key):
        return after[key] - before[key]
    return {
        "segments": delta("segmentsTotal"),
        "paint_ms_per_segment": delta("paintMicrosecondsTotal") / 1e3 / max(segments, 1),
        "wall_ms_per_segment": wall * 1e3 / max(segments, 1),
        "update_ms_per_frame": delta("updateMicrosecondsTotal") / 1e3 / max(frames, 1),
        "upkeep_ms_per_frame": delta("resolveMicrosecondsTotal") / 1e3 / max(frames, 1),
        "upload_ms_per_frame": delta("uploadMicrosecondsTotal") / 1e3 / max(frames, 1),
    }


VARIANTS = [
    ("probe brush", {}),
    ("no glow (aliveRadius 0)", {"aliveRadius": 0.0}),
    ("glow falloff 1.0", {"aliveFalloff": 1.0}),
    ("nothing written (no glow, stain rounds to 0)", {"aliveRadius": 0.0, "stainValue": (1e-4, 0.0, 0.0, 0.0)}),
]


# --- a Python copy of PaintSegment's ranges, to count the work one segment does -------------------

def count_work(p0, p1, stain_radius=SCAR_RADIUS_M, alive_radius=ALIVE_RADIUS_M, texel=TEXEL):
    sub = lambda a, b: tuple(x - y for x, y in zip(a, b))
    add = lambda a, b: tuple(x + y for x, y in zip(a, b))
    mul = lambda a, s: tuple(x * s for x in a)
    dot = lambda a, b: sum(x * y for x, y in zip(a, b))
    span = texel * 7
    origin = (-HALF,) * 3
    bricks_per_axis = []
    for c in range(3):
        extent = 2 * HALF
        bricks = math.floor(extent / span) + 1.0
        top = math.ceil(bricks / 8)
        bricks_per_axis.append(int(top) * 8)
    segment = sub(p1, p0)
    reach = max(alive_radius, stain_radius)
    lo = [min(p0[c], p1[c]) - reach for c in range(3)]
    hi = [max(p0[c], p1[c]) + reach for c in range(3)]
    blo = [max(int(math.ceil((lo[c] - origin[c]) / span - 1.0)), 0) for c in range(3)]
    bhi = [min(int(math.floor((hi[c] - origin[c]) / span)), bricks_per_axis[c] - 1) for c in range(3)]
    half_diag = span * math.sqrt(3.0) * 0.5
    seg_len2 = dot(segment, segment)

    def dist_to_segment(x):
        t = saturate(dot(sub(x, p0), segment) / seg_len2) if seg_len2 > 1e-18 else 0.0
        offset = sub(x, add(p0, mul(segment, t)))
        return math.sqrt(dot(offset, offset))

    counts = {"bricks_in_box": 0, "bricks_after_cull": 0, "bricks_with_texels": 0, "texels_measured": 0,
              "texels_in_reach": 0, "texels_stain": 0, "texels_glow": 0, "bricks_painted": 0}
    for bz in range(blo[2], bhi[2] + 1):
        for by in range(blo[1], bhi[1] + 1):
            for bx in range(blo[0], bhi[0] + 1):
                counts["bricks_in_box"] += 1
                borigin = (origin[0] + span * bx, origin[1] + span * by, origin[2] + span * bz)
                centre = add(borigin, (span * 0.5,) * 3)
                if dist_to_segment(centre) > reach + half_diag:
                    continue
                counts["bricks_after_cull"] += 1
                tlo, thi = [], []
                for c in range(3):
                    first = max(math.ceil((lo[c] - borigin[c]) / texel), 0)
                    last = min(math.floor((hi[c] - borigin[c]) / texel), 7)
                    if first > last:
                        break
                    tlo.append(int(first))
                    thi.append(int(last))
                if len(tlo) < 3:
                    continue
                counts["bricks_with_texels"] += 1
                painted = False
                for k in range(tlo[2], thi[2] + 1):
                    for j in range(tlo[1], thi[1] + 1):
                        for i in range(tlo[0], thi[0] + 1):
                            counts["texels_measured"] += 1
                            d = dist_to_segment(add(borigin, (texel * i, texel * j, texel * k)))
                            if d >= reach:
                                continue
                            counts["texels_in_reach"] += 1
                            if d < stain_radius:
                                counts["texels_stain"] += 1
                                painted = True
                            if d < alive_radius:
                                counts["texels_glow"] += 1
                counts["bricks_painted"] += painted
    counts["reach_m"] = reach
    return counts


def main():
    trinity = __import__("_trinity_%s_%s" % (PLATFORM, FLAVOR) if FLAVOR != "release" else "_trinity_%s" % PLATFORM)
    pool = trinity.GetPainterPool()
    pool.SetCapacities(*CAPACITIES)
    results = {"flavor": FLAVOR, "platform": PLATFORM, "repeats": REPEATS, "workloads": {}}
    now = 1000.0
    for workload, runner in (("traced", run_traced), ("instant", run_instant)):
        rows = {}
        for name, overrides in VARIANTS:
            runs = []
            for _ in range(REPEATS):
                result, now = runner(trinity, pool, overrides, now0=now + 100.0)
                runs.append(result)
            rows[name] = {key: statistics.median(run[key] for run in runs) for key in runs[0]}
            rows[name]["paint_ms_per_segment_runs"] = [round(run["paint_ms_per_segment"], 4) for run in runs]
            print("%-8s %-45s paint %.4f ms/segment (runs %s), update %.4f ms/frame" % (
                workload, name, rows[name]["paint_ms_per_segment"], rows[name]["paint_ms_per_segment_runs"],
                rows[name]["update_ms_per_frame"]))
            sys.stdout.flush()
        results["workloads"][workload] = rows
    a = arc_points(0.3, 1, 1.25)
    b = arc_points(2.0, 1, 2.0)
    results["counts"] = {"traced segment (1.25 m)": count_work(a[0], a[1]),
                         "instant segment (2 m)": count_work(b[0], b[1])}
    print(json.dumps(results["counts"], indent=1))
    if OUT:
        with open(OUT, "w") as f:
            json.dump(results, f, indent=1)


exit_code = 1


def run():
    global exit_code
    try:
        main()
        exit_code = 0
    except Exception:
        import traceback
        traceback.print_exc()
        sys.stdout.flush()


if __name__ == "__main__":
    sys.modules['_scheduler'] = blue.LoadExtension('_scheduler')
    import scheduler
    tasklet = scheduler.tasklet(run)
    tasklet()
    while tasklet.alive:
        blue.os.Pump()
    sys.exit(exit_code)
