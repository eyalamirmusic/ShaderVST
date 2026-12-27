# Kinetic.glb

A 24 x 12 grid of polished steel spheres on wires in a board-marked concrete
gallery. The app raises and lowers the spheres to form a moving spectrum.

3.1 MB, 387k triangles drawn (384k of them the balls: 1332 each, one shared
mesh). JPEG textures only, no Draco or WebP. Built by `src/Kinetic.py`.

All coordinates below are glTF ones: metres, Y up. The hall is x -8.5 to 8.5,
y 0 to 8, z -7 (far wall) to 13 (near wall); use that as the probe's room.

## Balls

- `Ball_CC_RR`: CC 00..23 is low to high frequency, left to right (+X) from
  `Hero`; RR 00..11 is newest to oldest, near to far (-Z).
- Rest translation: `(-5.175 + 0.45 CC, 1.6, 2.475 - 0.45 RR)`, the ball's
  centre. No rotation or scale. Radius 0.15.
- **Motion: translate along local +Y, 0 to +2.0 m** (y 1.6 to 3.6). Do not go
  below rest by more than 0.3 m, where the wire's end would near its slot.
  Do not scale or tilt a ball: its wire is part of its mesh.
- The mesh has two primitives, `Ball` and `Wire`. The wire passes up through
  the rig's slot and the roof, so it needs no animation.

## Materials

| Name | |
| --- | --- |
| `Ball` | polished steel, metallic 1, roughness 0.07 |
| `Wire` | the wires |
| `Skylight` | emissive, 8 nits, cool: the slot's lining |
| `FloorWash` | emissive, 11 nits, warm: the strips at the wall bases |
| `Concrete`, `Floor` | textured; occlusion on `TEXCOORD_1` |
| `DarkMetal`, `Oak` | rig, fixtures and bench |

The emissive colours use `KHR_materials_emissive_strength`.

## Lights

| Name | |
| --- | --- |
| `Sun` | directional, 16 lux, through the slot along (0.72, -1, -0.42) |
| `Wash_L`, `Wash_R` | spots at the side walls' bases, 9 cd, no shadows |
| `Spot_0`, `Spot_1`, `Spot_2` | on the balls, left to right, 110 cd, shadowed |
| `Area_Skylight`, `Area_Wash_L`, `Area_Wash_R`, `Area_Wash_Back` | rect lights as `eacpRectLight` node extras |

- The sun needs a shadow map, or it lights the whole hall through the roof.
- The slot is open above, to let in the sun: clear to a pale sky colour.
- The rect lights make the wall gradients. A light's material does not follow
  it: scale `FloorWash` with the wash lights, `Skylight` with `Area_Skylight`.

## Cameras

`Hero` (raised, frontal), `Low` (near the floor, looking up), `Side` (raised,
from the high-frequency side).

## Licence

Original and procedural, textures included; no third-party assets. CC0 1.0.
