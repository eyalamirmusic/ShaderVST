# HiFi.glb

A valve amplifier between two loudspeakers on a walnut sideboard, at night.
Built by `src/HiFi.py`. 8.7 MB, 420,962 triangles drawn (199,388 stored; valves
and knobs share meshes), 26 images of at most 2048 x 1024.

Units are metres; +Y up, +Z towards the viewer, +X right; the sideboard's top is
y = 0. All nodes are unscaled roots. "L" is on the viewer's left.

## Nodes to animate

| Node | Motion (glTF local axes) |
| --- | --- |
| `Woofer_L`, `Woofer_R` | translate along Z, + is outwards; +-0.004, never beyond +-0.006 |
| `Tweeter_L`, `Tweeter_R` | translate along Z; +-0.0008, never beyond +-0.0015 |
| `Needle_L`, `Needle_R` | rotate about Z: rest +42 degrees, full scale -42 degrees |
| `Knob_0` .. `Knob_3` | rotate about Z: +135 (minimum) to -135 (maximum); 0 points up |

- Add translations to the stored position. Only the needles are stored rotated, at rest.
- The dial is linear in voltage: `angle = 42 - 84 * 10^((VU - 3) / 20)`,
  so 0 VU is 70.8 % of the sweep (-17.5 degrees) and +3 VU is full scale.
- Knobs, left to right: source, bass, treble, volume.

## Materials to light (set emissive strength)

| Material | Lights | Stored strength |
| --- | --- | --- |
| `Filament_0` .. `Filament_3` | large rear valves, left to right (node `Heater_n`) | 8 |
| `Filament_4` .. `Filament_7` | small front valves, left to right (node `Heater_n`) | 8 |
| `MeterGlow_L`, `MeterGlow_R` | the dial cards (node `MeterDial_L`, `_R`) | 1.5 |
| `PowerLamp` | the red jewel (node `PowerLamp`) | 1.6 |

All have emissive textures and a white factor: scale the strength, keep the
texture. A filament's texture also holds the glow it spills on the mica and
the anode's inside, so one value drives both. Bloom suits strengths above 2.

## Lights (candela) and cameras

| Light | Type | Intensity | Shadows |
| --- | --- | --- | --- |
| `Key` | spot, warm, upper left | 9 | yes |
| `Fill` | point, cool, front right | 0.55 | no |
| `Rim` | spot, cool, behind and above | 2.6 | yes |
| `ValveGlow` | point, orange, among the valves | 0.012 | no |

`castsShadows` and `shadowRadius` are in each light's extras. Scale `ValveGlow`
with the filaments. Intensities suit an exposure multiplier of about 1.

Cameras: `Hero` (whole set, vertical field 25 degrees), `CloseValves` (21), `CloseMeters` (19).

The metal needs something to reflect: supply a dim environment map with a warm
soft panel at the upper left front, a cool one at the right and a faint warm
glow behind the camera, as `preview_world()` does. The glass is a single
sheet of thickness 0 (`KHR_materials_transmission`), so it does not refract.

## Building
    blender -b --factory-startup -P src/HiFi.py -- --out HiFi.glb [--preview PREFIX]
Made with Blender 5.3.1. Everything, lettering included, is original and
procedural, under CC0 1.0. "Nocturne" is an invented name.
