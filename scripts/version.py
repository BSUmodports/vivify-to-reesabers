#!/usr/bin/env python3
"""VTR's version: qpm.json info.version is the authoritative source.

  version.py get     print the version
  version.py check   fail unless mod.json and qpm_defines.cmake agree and the
                     version is plain MAJOR.MINOR.PATCH
"""
import json
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")


def authoritative():
    with open(os.path.join(ROOT, "qpm.json")) as f:
        return json.load(f)["info"]["version"]


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else "get"
    v = authoritative()
    if cmd == "get":
        print(v)
        return 0
    problems = []
    if not re.fullmatch(r"\d+\.\d+\.\d+", v):
        problems.append(f"qpm.json version '{v}' is not MAJOR.MINOR.PATCH")
    with open(os.path.join(ROOT, "mod.json")) as f:
        mod = json.load(f)
    if mod.get("version") != v:
        problems.append(f"mod.json version '{mod.get('version')}' != qpm.json '{v}'")
    if mod.get("packageVersion") != "1.40.8_7379":
        problems.append(f"mod.json packageVersion '{mod.get('packageVersion')}' is not Beat Saber 1.40.8_7379 "
                        "(VTR 0.0.x-0.4.x supports 1.40.8 only)")
    defines = open(os.path.join(ROOT, "qpm_defines.cmake")).read()
    m = re.search(r'set\(MOD_VERSION "([^"]+)"\)', defines)
    if not m or m.group(1) != v:
        problems.append(f"qpm_defines.cmake MOD_VERSION '{m.group(1) if m else None}' != qpm.json '{v}'")
    for p in problems:
        print("error:", p, file=sys.stderr)
    if not problems:
        print(f"version {v} is consistent")
    return 1 if problems else 0


if __name__ == "__main__":
    sys.exit(main())
