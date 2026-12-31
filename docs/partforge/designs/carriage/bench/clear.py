#!/usr/bin/env python3
"""Clear room round the small boom in the small carriage, from the finished meshes. The game's clip check skips a part and the one it is mounted on."""
import math
def mesh(p): return [list(map(float, l.split()[1:4])) for l in open(f"assets/parts/{p}/mesh.obj") if l.startswith("v ")]
TRAVEL, PIVOT, STRAIGHT = 1.86, 0.20, 1.60
cage, sled, cpl = mesh("carriage/small-cage"), mesh("carriage/small-sled"), mesh("boom/fighter-coupling")
bore = min(max(abs(p[0]), abs(p[1])) for p in cage); face = 0.075      # the coupling's own z of its face
wide = max(max(abs(p[0]), abs(p[1])) for p in cpl); tip = max(p[2] for p in cpl) - face
print(f"cage: {bore * 2:.3f} m clear, {max(abs(p[0]) for p in cage) * 2:.3f} m outside, back at {min(p[2] for p in cage):.3f}")
print(f"sled: gap to the cage {1000 * (bore - max(abs(p[0]) for p in sled)):.0f} mm a side; its back when stowed {-TRAVEL + min(p[2] for p in sled):.3f}")
print(f"coupling: gap to the cage {1000 * (bore - wide):.0f} mm at its widest; stowed, its petals end {1000 * -(-TRAVEL + PIVOT + STRAIGHT + tip):.0f} mm inside the skin")
back = min(p[2] for p in cpl) - face
for bend in range(80, 106):      # out: the lowest point of the coupling above the skin
    b = math.radians(bend); low = min(PIVOT + (STRAIGHT + z) * math.cos(b) - wide * math.sin(b) for z in (back, tip))
    if low < 0: print(f"out, retracted: the coupling clears a flat hull up to {bend - 1} degrees of bend"); break
