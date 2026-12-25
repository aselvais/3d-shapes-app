# 3D Shapes

> **Built by:** `muse-glimmer-1.5:latest` (provider: `ollama-launch`) —
> an AI model, via Hermes Agent.
>
> **Built and tested locally on:** MacBook Pro (Mac15,9), Apple M3 Max,
> 64 GB RAM, running macOS 27.3.1 (build 26C91), Apple Silicon (`arm64`).
>
> **Purpose:** This project was made to test this new model — a
> build-and-verify exercise in C++ / OpenGL development.

A small C++ / OpenGL 3.3 (GLFW) app. Spawn primitive 3D shapes and rotate
them with the mouse. Meshes (cube, sphere, cone, cylinder, pyramid) are
generated in code — no model files, no GLM.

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

## Build & run

```sh
brew install glfw   # once
make
./shapes
```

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

- `main.cpp` — everything: minimal mat4/vec math, mesh generators, Phong
  shader, picking (projected centres), mouse/key handling.
- `imgui/` — Dear ImGui v1.91.9 (vendored) + GLFW/OpenGL3 backends.
- `Makefile` — build via `make` (needs `brew install glfw`).
