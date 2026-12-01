#!/usr/bin/env python3
"""Generates the vtr-parity fixture cases under fixtures/.

Each case is a small, synthetic Vivify song folder plus the saber_source.json
the Quest extractor would produce for it. Bundles are placeholders: the parity
harness never opens a bundle (that only happens on Quest). After changing a
case, regenerate expected results with:

    build-host/vtr-parity run fixtures --update

and review the diff before committing.
"""
import base64
import json
import math
import struct
import zlib
import os
import shutil
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "fixtures")


def info_v2(song, mapper="Fixture Mapper", diff="ExpertPlus.dat"):
    return {
        "_version": "2.1.0",
        "_songName": song,
        "_songAuthorName": "Fixture Artist",
        "_levelAuthorName": mapper,
        "_customData": {"_assetBundle": {"_android2021": 305419896, "_windows2021": 1}},
        "_difficultyBeatmapSets": [{
            "_beatmapCharacteristicName": "Standard",
            "_difficultyBeatmaps": [{
                "_difficulty": "ExpertPlus", "_beatmapFilename": diff,
                "_customData": {"_requirements": ["Vivify"]},
            }],
        }],
    }


def v3_events(events):
    return {"version": "3.3.0", "colorNotes": [], "customData": {"customEvents": events}}


def assign(beat, saber, load_mode=None):
    d = {"saber": saber}
    if load_mode:
        d["loadMode"] = load_mode
    return {"b": beat, "t": "AssignObjectPrefab", "d": d}


def cylinder(segments=12, radius=0.02, z0=-0.17, z1=1.0, name="Blade"):
    pos, nrm, uv, idx = [], [], [], []
    for ring, z in enumerate((z0, z1)):
        for s in range(segments):
            a = 2 * math.pi * s / segments
            x, y = math.cos(a) * radius, math.sin(a) * radius
            pos += [round(x, 6), round(y, 6), z]
            nrm += [round(math.cos(a), 6), round(math.sin(a), 6), 0.0]
            uv += [s / segments, float(ring)]
    for s in range(segments):
        a, b = s, (s + 1) % segments
        c, d = a + segments, b + segments
        idx += [a, c, b, b, c, d]
    return {"name": name, "positions": pos, "normals": nrm, "uv0": uv, "submeshes": [idx]}


def box(cx, cy, cz, sx, sy, sz, name="Hilt"):
    p = []
    for z in (cz - sz, cz + sz):
        for y in (cy - sy, cy + sy):
            for x in (cx - sx, cx + sx):
                p += [x, y, z]
    # vertices: 0..7 = (x,y,z) bits
    faces = [(0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4), (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)]
    idx = []
    for a, b, c, d in faces:
        idx += [a, b, c, a, c, d]
    return {"name": name, "positions": p, "normals": [], "uv0": [], "submeshes": [idx]}


def tiny_png(rgba=(255, 128, 0, 255), w=2, h=2):
    """A small valid PNG, standing in for the texture the Quest reads back from the GPU."""
    raw = b"".join(b"\x00" + bytes(rgba) * w for _ in range(h))
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 6, 0, 0, 0)) +
            chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b""))


def material(name, shader, color=None, tex="", png=None):
    m = {"name": name, "shader": shader, "color": color, "mainTextureName": tex, "mainTextureReadable": False}
    if png is not None:
        m["mainTexturePng"] = base64.b64encode(png).decode()
    return m


def hand(asset, parts, materials, skipped=None, found=True):
    return {"assetPath": asset, "prefabFound": found, "rendererCount": len(parts) + len(skipped or []),
            "materials": materials, "parts": parts, "skippedRenderers": skipped or []}


def part(name, mesh, mats, skinned=False):
    return {"name": name, "skinned": skinned, "materialIndices": mats, "mesh": mesh}


def trail(asset="assets/sabers/trail.mat", top=(0, 0, 1), bottom=(0, 0, 0.1), duration=0.25,
          sampling=60, granularity=80, shader="Custom/TrailAdditive", found=True, tex="", png=None):
    return {"asset": asset, "topPos": list(top), "bottomPos": list(bottom), "duration": duration,
            "samplingFrequency": sampling, "granularity": granularity, "materialFound": found,
            "material": material("Trail", shader, [1, 1, 1, 1], tex, png) if found else None}


def source(folder, song, left=None, right=None, left_trail=None, right_trail=None):
    return {"format": "vtr-saber-source/1", "mapFolderName": folder, "songName": song,
            "bundleFile": "bundleAndroid2021.vivify", "bundleSha256": "0" * 64, "bundleOrigin": "android",
            "left": left, "right": right, "leftTrail": left_trail, "rightTrail": right_trail,
            "extraction": {"diagnostics": [], "properties": []}}


def write_case(name, info, diffs, src, bundle=True):
    case = os.path.join(ROOT, name)
    if os.path.exists(os.path.join(case, "map")):
        shutil.rmtree(os.path.join(case, "map"))
    m = os.path.join(case, "map")
    os.makedirs(m, exist_ok=True)
    with open(os.path.join(m, "Info.dat"), "w") as f:
        json.dump(info, f, indent=1)
    for fname, content in diffs.items():
        with open(os.path.join(m, fname), "w") as f:
            json.dump(content, f, indent=1)
    if bundle:
        with open(os.path.join(m, "bundleAndroid2021.vivify"), "wb") as f:
            f.write(b"UnityFS placeholder: the parity harness never opens bundles\n")
    with open(os.path.join(case, "saber_source.json"), "w") as f:
        json.dump(src, f, indent=1)


def main():
    os.makedirs(ROOT, exist_ok=True)
    blade_mat = material("BladeGlow", "Custom/Glowing", [1, 0.2, 0.2, 1])
    hilt_mat = material("Hilt", "Standard", [0.2, 0.2, 0.2, 1], "hilt_albedo", tiny_png((60, 60, 60, 255)))

    # 1. One saber for both hands with a textured trail (0.0.1 model + 0.0.2 trail).
    t = trail(tex="trail_gradient", png=tiny_png((255, 255, 255, 0), 4, 1))
    saber = {"type": "Both", "asset": "assets/sabers/saber.prefab", "trailAsset": t["asset"],
             "trailTopPos": t["topPos"], "trailBottomPos": t["bottomPos"], "trailDuration": t["duration"],
             "trailSamplingFrequency": t["samplingFrequency"], "trailGranularity": t["granularity"]}
    h = hand("assets/sabers/saber.prefab",
             [part("Blade", cylinder(), [0]), part("Hilt", box(0, 0, -0.09, 0.025, 0.025, 0.08), [1])],
             [blade_mat, hilt_mat])
    write_case("01-shared-saber-with-trail", info_v2("Shared Saber"),
               {"ExpertPlus.dat": v3_events([assign(0, saber)])},
               source("01-shared-saber-with-trail", "Shared Saber", h, h, t, t))

    # 2. Different left/right models, v2 custom events, no trail -> two presets.
    v2 = {"_version": "2.6.0", "_notes": [], "_customData": {"_customEvents": [
        {"_time": 0, "_type": "AssignObjectPrefab", "_data": {"_saber": {"_type": "Left", "_asset": "assets/l.prefab"}}},
        {"_time": 0, "_type": "AssignObjectPrefab", "_data": {"_saber": {"_type": "Right", "_asset": "assets/r.prefab"}}},
    ]}}
    left = hand("assets/l.prefab", [part("Blade", cylinder(8, 0.015), [0])], [material("Red", "Unlit/Color", [1, 0, 0, 1])])
    right = hand("assets/r.prefab", [part("Blade", cylinder(16, 0.03), [0])], [material("Blue", "Unlit/Color", [0, 0, 1, 1])])
    write_case("02-split-hands-v2", info_v2("Split Hands"), {"ExpertPlus.dat": v2},
               source("02-split-hands-v2", "Split Hands", left, right))

    # 3. Trail only (the map keeps the game's saber model).
    t3 = trail(top=(0.01, 0, 1.2), bottom=(0.01, 0, 0.6), duration=0.5, granularity=40,
               shader="Particles/Alpha Blended", tex="trail_gradient")
    saber3 = {"type": "Both", "trailAsset": t3["asset"], "trailTopPos": t3["topPos"],
              "trailBottomPos": t3["bottomPos"], "trailDuration": t3["duration"], "trailGranularity": 40}
    write_case("03-trail-only", info_v2("Trail Only"), {"ExpertPlus.dat": v3_events([assign(0, saber3)])},
               source("03-trail-only", "Trail Only", None, None, t3, t3))

    # 4. Prefab missing from the bundle -> failed, actionable error.
    saber4 = {"type": "Right", "asset": "assets/gone.prefab"}
    write_case("04-missing-prefab", info_v2("Missing Prefab"), {"ExpertPlus.dat": v3_events([assign(0, saber4)])},
               source("04-missing-prefab", "Missing Prefab", None,
                      hand("assets/gone.prefab", [], [], found=False)))

    # 5. Unsupported renderer + skinned mesh + missing trail material -> partial success.
    h5 = hand("assets/fx.prefab", [part("Body", cylinder(6, 0.02), [0], skinned=True)],
              [material("Body", "Custom/Fancy", None)],
              skipped=["Sparks: ParticleSystemRenderer is not supported"])
    t5 = trail(asset="assets/nomat.mat", found=False, duration=None, granularity=None, sampling=None)
    t5["duration"] = None
    saber5 = {"type": "Right", "asset": "assets/fx.prefab", "trailAsset": "assets/nomat.mat"}
    write_case("05-partial-unsupported", info_v2("Partial"), {"ExpertPlus.dat": v3_events([assign(0, saber5)])},
               source("05-partial-unsupported", "Partial", None, h5, None, t5))
    print("fixtures written to", os.path.normpath(ROOT))


if __name__ == "__main__":
    sys.exit(main())
