# 3D Shapes

> **Original app built by:** `muse-glimmer-1.5:latest` (provider:
> `ollama-launch`) — a local AI model, via Hermes Agent. Built and tested on a
> MacBook Pro (Mac15,9), Apple M3 Max, 64 GB RAM, running macOS 27.3.1
> (build 26C91), Apple Silicon (`arm64`).
>
> **Materials, refraction and shaders added by:** Claude Opus 5.6, via Claude
> Code. Built and tested on Windows 11 with an NVIDIA RTX 4090 Laptop GPU; not
> yet re-tested on macOS, and not tested on Linux.
>
> **Purpose:** This project was made to test the local model — a
> build-and-verify exercise in C++ / OpenGL development.
> See [Who built what](#who-built-what).

A small C++ / OpenGL 3.3 (GLFW) app. Spawn primitive 3D shapes and rotate
them with the mouse. Meshes (cube, sphere, cone, cylinder, pyramid) are
generated in code — no model files, no GLM.

## Showcase

![Glass, diamond, water, frosted glass and soap bubbles refracting the shapes behind them](docs/showcase-glass.png)

*Refraction: clear glass, diamond with dispersion, tinted glass, water,
frosted glass and soap bubbles, bending the solid shapes behind them.*

![Hologram, Nebula, Circuit, Lava, Oil Film and Ember Dissolve shaders](docs/showcase-originals.png)

*The six original shaders. Back: Hologram, Nebula, Circuit. Front: Lava,
Oil Film, Ember Dissolve.*

![Chrome, gold, copper and blue metal shapes reflecting the scene](docs/showcase-metals.png)

*Reflections: chrome, gold, copper and blue steel at different roughness,
with Marble and Toon shapes behind.*

![Lava, circuit, rim glow, oil film and dissolve shaders applied to glass](docs/showcase-mixed.png)

*Shaders combined with refraction: Lava, Circuit, Rim Glow, Oil Film and
Ember Dissolve, all on glass.*

Regenerate them with `./shapes --showcase <glass|originals|metals|mixed> out.bmp`.
See [Materials](#materials) and [Shaders](#shaders) for the controls.

## Who built what

| Area | `muse-glimmer-1.5` (local model) | Claude Opus 5.6 |
|---|---|---|
| Shapes | The five primitives, spawning, picking, mouse rotation, orbit camera | Outward-facing triangles and normals, closed pyramid base, smooth cone normals, finer round shapes |
| Surface | Phong lighting, 5 procedural textures, up to 4 lights | 11 more shaders and a shader table to extend (Phong kept as the default) |
| Transparency | — | Opacity, refraction, dispersion, tint, reflection, roughness, 10 presets |
| Rendering | Single forward pass | Off-screen passes, far-to-near sorting, 2x edge smoothing |
| GUI | The ImGui panel: shapes, textures, lights, camera | Material section and View options; fixed light and shape sliders sharing an ID |
| Screenshots | `--screenshot`, `--gui-screenshot`, BMP writer | `--materials-screenshot`, `--showcase`; fixed swapped red and blue in the BMP writer |
| Platforms | macOS (`Makefile`) | Windows and CMake support (`CMakeLists.txt`, `gl_api.h`) |

The local model's version is everything up to commit `315435e`. Dear ImGui and
GLFW are third-party libraries.

## Screenshot

![3D Shapes demo scene — 15 shapes, all 5 primitives and textures, 3 lights](docs/screenshot.png)

*Demo scene: 15 shapes (cube, sphere, cone, cylinder, pyramid) with the
Checkerboard, Brick, Wood, Stone and Neon Stripes textures, lit by a white
key light, a warm orange light, and a blue fill light — the small spheres
in the air mark each light's position.*

Regenerate it with:

```sh
make
./shapes --screenshot docs/screenshot.bmp
sips -s format png docs/screenshot.bmp --out docs/screenshot.png
rm docs/screenshot.bmp
```

## Screenshot with GUI

![3D Shapes with the ImGui control panel open](docs/screenshot-gui.png)

*The same demo scene with the GUI panel open: spawn buttons, primitive
switcher, texture dropdown, sliders for position/rotation/scale, the shape
list, and the Lights section (color, intensity, position).*

Regenerate it with:

```sh
make
./shapes --gui-screenshot docs/screenshot-gui.bmp
sips -s format png docs/screenshot-gui.bmp --out docs/screenshot-gui.png
rm docs/screenshot-gui.bmp
```

## Materials gallery

![Every shader and every material preset on a checkered floor](docs/screenshot-materials.png)

*Back rows: the 12 shaders. Front rows: the 10 material presets.*

Regenerate it with `./shapes --materials-screenshot materials.bmp`.

## Build & run

macOS:

```sh
brew install glfw   # once
make
./shapes
```

Windows, Linux or macOS with CMake (uses an installed GLFW, otherwise
downloads GLFW 3.4 from GitHub):

```sh
cmake -B build
cmake --build build --config Release
```

The program is `build/Release/shapes.exe` with Visual Studio, `build/shapes`
elsewhere.

## GUI panel

A Dear ImGui panel (top-left) for everything — no keyboard required:

- **Spawn buttons** for each primitive.
- **Switch primitive:** select a shape (click it, or pick it in the shape
  list), then use the *Primitive* dropdown or the highlighted button row to
  swap it for another primitive. Position, rotation, scale and color are kept.
- Sliders for position, rotation and scale, plus a color picker.
- Duplicate / delete, a clickable list of all shapes, and camera controls.

The panel does not block 3D interaction: mouse input over the 3D view still
selects and drag-rotates shapes; input over the panel goes to the GUI.

## Textures

Each shape has a texture, chosen in the panel's **Texture** dropdown:

| Texture | Look |
|---|---|
| None | Plain color only |
| Checkerboard | Black/white checks |
| Brick | Red bricks with mortar |
| Wood | Planks with grain |
| Stone | Grey tiles |
| Neon Stripes | Diagonal rainbow stripes |

Textures are generated procedurally at runtime (256×256, no image files),
multiplied by the shape's color, and mapped with UVs on all primitives.
New shapes spawn with a random texture; "Apply this texture to all" sets
every shape at once.

## Materials

Select a shape and open **Material** in the panel. **Preset** sets everything
at once: Solid, Ghost, Clear / Tinted / Frosted Glass, Water, Diamond, Soap
Bubble, Chrome, Gold. Or set it by hand:

| Slider | Effect |
|---|---|
| Opacity | Plain see-through blending, without bending light |
| Transmission | How much light refracts through the body (glass = 1) |
| Refraction | Index of refraction: air 1.0, water 1.33, glass 1.5, diamond 2.42 |
| Dispersion | Splits refracted light into colors |
| Tint depth | How strongly the shape's color and texture tint the light; thicker parts get darker |
| Reflectivity | Mirror reflection |
| Roughness | Blurs refraction and reflection |

These combine with every shader. Turn on **Checker floor** (under *View*) to
see refraction clearly, turn off **Wireframe** to see the selected shape
without its outline, and turn off **Light markers** to hide the light spheres.

How it works: the ray is refracted into the primitive, followed to its exact
exit point (with total internal reflection), refracted out, then marched
against the depth buffer to find what it hits. Shapes are drawn far to near,
so glass shows other glass behind it. Since it works in screen space, a shape
that is off screen, hidden, or nearer to the camera does not appear in
refractions and reflections. Overlapping transparent shapes sort by centre.

## Shaders

| Shader | Look |
|---|---|
| Phong | Classic lit surface (default) |
| Toon | Flat light bands and an ink edge |
| Metal (GGX) | Physically based metal |
| Normals | Surface direction as color |
| Rim Glow | Dark body, glowing fresnel edge |
| Marble | Veined stone, solid through the object |
| Hologram | Scanlines, sweep and glitch flicker |
| Lava | Cooling crust over molten rock |
| Oil Film | Thin-film interference colors |
| Nebula | A galaxy with real depth inside the shape |
| Circuit | Etched traces with running data pulses |
| Ember Dissolve | Burns away along a glowing edge |

The last six are original to this project. To add one, write a `surface()`
function and add a row to `kShaders` in `shaders.h`.

## Lights

Up to 4 lights (start: a white key light + a cool fill). In the panel's
**Lights** section, select a light and edit:

- **Enabled** on/off
- **Color** (color picker)
- **Intensity** (0–3)
- **Position X/Y/Z**

Add / remove / reset lights from the same section. The shader loops over
all enabled lights with distance attenuation, and each enabled light is
shown as a small colored sphere at its position. Ground and shape colors
are lit by the same lights, so moving a light visibly moves the shadows
and highlights.

## Controls

| Input | Action |
|---|---|
| `1`–`5` | Spawn cube / sphere / cone / cylinder / pyramid (new shape is auto-selected) |
| Left-click a shape | Select it |
| **Left-drag a shape** | **Rotate the selected shape** |
| Left-drag empty space / right-drag | Orbit the camera |
| Mouse wheel | Zoom |
| `Delete` / `Backspace` | Remove selected shape |
| `C` | Clear all shapes |
| `R` | Reset camera |
| `Esc` | Quit |

## Files

- `main.cpp` — minimal mat4/vec math, mesh generators, materials, render
  passes, picking (projected centres), mouse/key handling, GUI.
- `shaders.h` — all GLSL and the shader table.
- `gl_api.h` — OpenGL headers per platform, plus the function loader Windows
  needs.
- `imgui/` — Dear ImGui v1.91.9 (vendored) + GLFW/OpenGL3 backends.
- `Makefile` — macOS build via `make` (needs `brew install glfw`).
- `CMakeLists.txt` — build on any platform.
