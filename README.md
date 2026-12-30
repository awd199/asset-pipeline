# Asset Pipeline

Asset Pipeline 0.3.0 converts JSON projects, OFF meshes and OpenSCAD solids into static glTF 2.0 models (`.glb`). A single C++20 executable exports the model and can render a PNG preview from the same mesh in memory.

![PNG preview of the radio example](docs/radio.png)

## Quick start

### Windows x64 download

1. Sign in to GitHub and open the latest successful push to `main` in [GitHub Actions](https://github.com/awd199/asset-pipeline/actions/workflows/ci.yml).
2. Under **Artifacts**, download `asset-pipeline-windows-x64`. Unzip the download, then extract the versioned ZIP inside it.
3. Open a terminal in the folder containing `pipeline.cmd` and `examples`.

On Linux or macOS, or if the Windows download has expired, [build from source](#build-from-source) and run the commands from the repository root.

### Render the radio

Choose a **new output directory** for each export. The CLI creates missing parent directories and refuses to overwrite an existing destination, even an empty one.

On Windows, render the [radio](examples/radio.json) shown above with the included launcher.

```cmd
.\pipeline.cmd examples\radio.json out\radio --png
```

On Linux or macOS, run the equivalent command from the source tree.

```sh
bin/asset-pipeline examples/radio.json out/radio --png
```

Open `out/radio/preview.png` to inspect the render or load `out/radio/model.glb` in a glTF viewer. The radio has **23,036 triangles** in `model.glb` and **8,540** in `model-low.glb`. See `manifest.json` for the dimensions and vertex counts. Omit `--png` to skip the render.

To try a blue case, change the `Caramel` color in `out/radio/project.json` from `#d56728` to `#3066a8`. Run the same command with `out/radio/project.json` as the input and `out/radio-blue` as the output. The original example stays unchanged.

### Upgrading from 0.2.0

Replace `node pipeline.cjs` in your scripts with `bin/asset-pipeline` (`bin\asset-pipeline.exe` on Windows). Keep the input path, output path and optional `--png` flag in the same order. JSON projects still use `"version": 1`. Only the [optional Khronos validation step](#tests-and-packaging) needs Node.js.

## JSON format

Save this as `base.json` and run `bin/asset-pipeline base.json out/base` to build a rounded metal base.

```json
{
  "version": 1,
  "name": "Stand",
  "materials": {
    "Steel": { "color": "#47525d", "metallic": 0.8, "roughness": 0.35 }
  },
  "parts": [
    { "name": "Base", "shape": "box", "material": "Steel", "size": [0.4, 0.05, 0.3], "bevel": 0.01 }
  ]
}
```

Each part needs a unique `name`, a `shape` and a `material` key from `materials`. Each material requires a `#RRGGBB` color. Optional `metallic`, `roughness` and `wear` values range from 0 to 1 and default to 0, 0.6 and 0 respectively.

Use 1–80 characters for project, part and material names. Letters, combining marks, numbers, spaces, underscores, periods, parentheses and hyphens are allowed. Avoid leading or trailing spaces, `..`, a lone period and reserved names such as `prototype` and `constructor`.

Use meters, with Y up and +Z forward. Primitive `size` gives the full dimensions along X, Y and Z before rotation. Each dimension must be between 0.001 and 1,000.

| Shape | Geometry |
| --- | --- |
| `box` | Width, height and depth |
| `cylinder`, `cone` | Base diameters X and Z, height Y. The cone points up. |
| `sphere` | Diameters along all three axes. Unequal values produce an ellipsoid. |
| `torus` | Outer diameters X and Z, tube diameter Y. Both outer diameters must exceed twice Y by at least 0.0000001 m. |
| `mesh` | Supply flat XYZ triples in `positions` and zero-based triangle triples in `indices`. Omit `size`, `segments` and `bevel`. |

- `rotation` applies degrees around fixed axes X → Y → Z (±3,600° per axis). Then `position` translates the part (±1,000 per axis). Both default to `[0, 0, 0]`.
- `segments` controls subdivisions. Use an integer from 3 to 128. The default is 3 for boxes and 32 for other primitives. Elliptical rings round up to a multiple of four.
- `bevel` rounds box and cylinder edges. Use 0 (default) to disable it. Leave at least 0.0000001 m between a positive bevel and either limit, zero or half the smallest dimension.

Each input is limited to 16 MiB, 1–256 parts, 1–64 materials and 80,000 triangles per detail level. Each mesh accepts 3–240,000 vertices with coordinates in ±1,000.

GLB stores positions as 32-bit floats relative to each part's center. If an edge disappears or a triangle changes orientation at that precision, the export stops and reports the level, part and triangle number. Split small details into separate parts, increase their size or reduce subdivisions. Failed exports leave the destination available for the next run.

## OpenSCAD and OFF

For `.scad` input, install OpenSCAD and add it to your PATH or set `OPENSCAD` to its executable path. On Windows, the CLI looks for `openscad.com` first, then `openscad.exe`. Set the variable to the path alone, without literal quotes or arguments. Only run trusted files. OpenSCAD can read local files.

```sh
bin/asset-pipeline examples/star.scad out/star
bin/asset-pipeline out/star/source.off out/plate
```

ASCII OFF import maps `[x, y, z]` to `[x, z, -y]` without rescaling. Coordinates must stay within ±1,000. For designs in millimeters, apply `scale(0.001)` in OpenSCAD to convert to meters. Use triangles or strictly convex planar faces.

The file name supplies the project name. RGB and RGBA face colors (0–1 or integer 0–255) are ignored. COFF vertex colors are unsupported.

If a translated solid produces a degenerate OFF face, export it near the origin. Some OpenSCAD versions round nearby points to the same coordinate. You can apply the translation with `position` in the resulting `project.json`.

## Output

| File | Contents |
| --- | --- |
| `model.glb` | Detailed glTF 2.0 model with one node per part, normals and PBR materials. |
| `model-low.glb` | Lower-detail model, written only when fewer subdivisions reduce the triangle count. |
| `manifest.json` | Part count, materials in use, vertex and triangle counts and XYZ dimensions by detail level. |
| `project.json` | Editable project. Pass it back to the CLI to rebuild the model. |
| `source.off` | Original OFF mesh or the mesh exported by OpenSCAD. |
| `preview.png` | Optional 900 × 900 preview of the detailed model. |

The PNG preview uses the same vertex colors (`COLOR_0`) as the detailed GLB for surface wear. Enable vertex colors in your viewer. Both the preview camera and GLB show front faces only. Wind mesh triangles counterclockwise as seen from the outside. Lighting and tone mapping can differ between viewers.

## Build from source

Install CMake 3.22 or newer, Ninja, C and C++20 compilers and the zlib development files.

- **Windows x64** — From MSYS2 UCRT64, install `pacman -S --needed mingw-w64-ucrt-x86_64-{gcc,libgomp,zlib,cmake,ninja}`. Use that shell or put its `ucrt64/bin` first on PATH in Git Bash.
- **Linux** — On Ubuntu, install `build-essential cmake ninja-build zlib1g-dev`.
- **macOS** — Use Xcode Command Line Tools, CMake and Ninja. OpenMP is optional outside Windows.

Clone the repository or extract the [source ZIP](https://github.com/awd199/asset-pipeline/archive/refs/heads/main.zip). From the directory containing `CMakeLists.txt`, run the build and tests.

```sh
sh scripts/check.sh
```

This builds `bin/asset-pipeline` (`.exe` on Windows) and runs CTest. The first configure downloads [nlohmann/json](https://github.com/nlohmann/json) and [utf8proc](https://github.com/JuliaStrings/utf8proc) with pinned SHA-256 hashes. The second library keeps Unicode name validation and NFC comparison consistent across platforms. For offline builds, specify the extracted source directories with `-DFETCHCONTENT_SOURCE_DIR_JSON=...` and `-DFETCHCONTENT_SOURCE_DIR_UTF8PROC=...` at configuration time.

To compile only the CLI, use the following commands.

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build build
```

The `asset_core` CMake target exposes JSON and OFF import, geometry generation and GLB export through `core/asset.hpp`. The CLI handles OpenSCAD and output directories. The renderer receives the detailed model in memory.

## Tests and packaging

CTest checks geometry and winding, validation, GLB precision, example round trips and actual preview pixels. The four JSON examples also check triangle and vertex counts and the index buffers against the 0.2.0 reference. If OpenSCAD is available when configuring, the suite includes conversion of solids, paths with spaces and failed exports.

To run the optional Khronos glTF Validator on all seven example GLBs, install Node.js 20 or later and run `npm ci --ignore-scripts` and `npm run test:glb` after building. This is the only step that uses Node.js.

For a Windows x64 ZIP, install 7-Zip and run `sh scripts/check.sh --package` on Windows. The build extracts the archive and renders a model with only Windows system directories on PATH. It includes the dependency licenses and writes `dist/asset-pipeline-<version>-windows-x64.zip` using the project version from CMake. To override the MSYS2 runtime notices directory, configure with `cmake -S . -B build -G Ninja -DLICENSE_DIR=/path/to/licenses`.

[MIT License](LICENSE)
