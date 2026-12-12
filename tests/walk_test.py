# DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
# Random walks through many generated worlds with the ported movement code,
# checking that the hero always stands inside a valid zone with a frame to draw.
# usage: walk_test.py [worlds] [ticks_per_world]
import sys, ctypes
sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
from paths import DAW, LIBMV
lib = ctypes.CDLL(LIBMV); assert lib.mv_load(DAW.encode())
names = ["none", "walked", "idle", "no way", "edge", "door in", "door out", "travel", "teleporter", "teleported",
         "pushed", "item here", "character", "blocked", "item shown", "item taken", "talked", "used item",
         "nothing happens", "won", "lost", "hurt", "attack", "armed", "healed", "map hint"]
N = 32
worlds = int(sys.argv[1]) if len(sys.argv) > 1 else 300
ticks = int(sys.argv[2]) if len(sys.argv) > 2 else 20000
total = [0] * N; bad = 0; zones = []
for k in range(worlds):
    ev = (ctypes.c_int * N)(); seen = ctypes.c_int()
    r = lib.mv_walk(k, 1 + k % 3, ticks, k * 7919 + 1, ev, ctypes.byref(seen))
    if r < 0: continue
    bad += r; zones.append(seen.value)
    for i in range(N): total[i] += ev[i]
print(", ".join(f"{n} {v}" for n, v in zip(names, total) if v))
print(f"worlds {len(zones)}, ticks {len(zones) * ticks}, zones reached per world avg {sum(zones) / max(1, len(zones)):.1f}, invariant failures {bad}")
