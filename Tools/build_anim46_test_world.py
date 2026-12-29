#!/usr/bin/env python3
"""Build Worlds/anim46_test.kimia: the phase-46 advanced-animation test
stage. Derived from street_iran by re-skinning Player+Squad to the
footballer (idle/walk/run/sprint bindings) and adding a three-tread
staircase with a deck across the pitch centre — flat sprint lane, steps
up/down, and open ground for warp/stride/motion-match drives. Static
solids need the Block_ name prefix to enter physics (engine rule).
"""
import pathlib

ROOT = pathlib.Path(__file__).resolve().parent.parent
ASSETS = "assets/characters/"


def footballer_line(name: str) -> str:
    anims = ""
    for clip in ("idle", "walk", "run", "sprint"):
        anims += f' anim "{clip}" "{clip}" loop 1.000000 "{ASSETS}footballer/{clip}.kanim"'
    return (
        f'e "{name}" mesh cube pos 0.000000 0.500000 0.000000 '
        f'scale 1.000000 1.000000 1.000000 meshfile "{ASSETS}footballer.kchar" '
        f"color 0.250000 0.450000 0.950000 rough 0.600000{anims}"
    )


def step(name: str, top: float, z0: float, z1: float) -> str:
    zc = 0.5 * (z0 + z1)
    depth = z1 - z0
    return (
        f'e "Block_{name}" mesh cube pos 0.000000 {top / 2:.6f} {zc:.6f} '
        f"scale 8.000000 {top:.6f} {depth:.6f} color 0.600000 0.600000 0.620000 rough 0.900000"
    )


def ikignore_slab(name: str, top: float, xc: float, width: float, z0: float, z1: float) -> str:
    # Phase 47 material-filter fixture: a load-free decorative slab whose
    # name carries IkIgnore — physics still collides (Block_ prefix), but
    # the foot-IK ground probe must report no footing on it.
    zc = 0.5 * (z0 + z1)
    depth = z1 - z0
    return (
        f'e "Block_{name}" mesh cube pos {xc:.6f} {top / 2:.6f} {zc:.6f} '
        f"scale {width:.6f} {top:.6f} {depth:.6f} color 0.900000 0.500000 0.200000 rough 0.400000"
    )


def main() -> None:
    src = (ROOT / "Worlds" / "street_iran.kimia").read_text().splitlines()
    out = []
    for line in src:
        if line.startswith('e "Player"'):
            out.append(footballer_line("Player"))
        elif line.startswith('e "Squad"'):
            out.append(footballer_line("Squad"))
        else:
            out.append(line)
    # Staircase descending toward -Z: deck (0.30) -> step (0.20) -> step
    # (0.10) -> flat. Treads are 2 m deep, 8 m wide.
    out.append(step("Anim46Deck", 0.30, 2.0, 5.0))
    out.append(step("Anim46StepB", 0.20, 0.0, 2.0))
    out.append(step("Anim46StepA", 0.10, -2.0, 0.0))
    # Phase 47: off-lane IkIgnore slab (x 0.5..2.5, z -4..-2) for material
    # filtering. x=1.5 lane stays inside the player motor's pitch clamp
    # (+-1.9) and clear of the x=0 foot-IK descent lane.
    out.append(ikignore_slab("IkIgnoreSlab", 0.30, 1.5, 2.0, -4.0, -2.0))
    dst = ROOT / "Worlds" / "anim46_test.kimia"
    dst.write_text("\n".join(out) + "\n")
    print(f"wrote {dst} ({len(out)} lines)")


if __name__ == "__main__":
    main()
