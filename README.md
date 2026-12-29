# Asset Pipeline

Convert JSON projects, OFF meshes and OpenSCAD solids to static GLB models.

![PNG preview of the radio example](docs/radio.png)

## Quick start

Run from the project root with Node.js 20 or later. JSON and OFF conversion require no npm dependencies.

```sh
node pipeline.cjs examples/stool.json out/stool
```

Open `out/stool/model.glb` in a glTF viewer. Edit [stool.json](examples/stool.json) and choose a new output directory for each variation.

## JSON format

Save this as `base.json` and run `node pipeline.cjs base.json out/base` to build a rounded metal base.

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

For `.scad` input, install OpenSCAD and add it to your PATH or set `OPENSCAD` to its executable path. Only run trusted files. OpenSCAD can read local files.

```sh
node pipeline.cjs examples/star.scad out/star
node pipeline.cjs out/star/source.off out/plate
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

## PNG previews

The optional C++20 renderer traces the detailed model. Node passes indexed vertices, normals, colors and materials to the renderer in a temporary binary file. Both processes run on the same machine. The GLB export works without a compiler.

If you have a Windows x64 package from [Releases](https://github.com/awd199/asset-pipeline/releases), extract it and run the following command from its root with Node.js 20 or later. The package includes `bin/preview.exe`. For a Git clone or GitHub source archive, [build the renderer](#build-from-source) first.

```sh
node pipeline.cjs examples/radio.json out/radio --png
```

### Build from source

Install CMake 3.22 or newer, Ninja, a C++20 compiler and zlib development files. Put the tools on your PATH.

- **Windows x64** — Use MSYS2 UCRT64 or MINGW64 with GCC, OpenMP and static zlib. Put the matching `bin` directory first on PATH. To select GCC explicitly, set `CXX=g++` before configuring an empty build directory.
- **Linux** — Use GCC or Clang with the zlib development package.
- **macOS** — Use Xcode Command Line Tools and install CMake and Ninja. The build can run without OpenMP.

```sh
npm run build
npm run test:preview
```

The build runs the core tests and writes the native executable to `bin/`. The preview tests render the radio and check face visibility and rotated solids. Rebuild the renderer when upgrading from 0.1.x. The two versions use different temporary mesh formats.

### Package for Windows

Install 7-Zip and run `npm run package` on Windows. The build extracts the ZIP and renders an example without the MinGW toolchain on PATH before saving the package in `dist/`. The packager reads runtime notices from the compiler's `share/licenses` directory. To override it, configure with `cmake -S . -B build -G Ninja -DLICENSE_DIR=/path/to/licenses` before packaging.

## Tests (source checkout)

Run `npm test` for the core tests or `npm run test:scad` for the OpenSCAD integration test. For optional validation with the Khronos glTF Validator, run `npm ci --ignore-scripts` and then `npm run test:glb`.

To run the same checks as CI from a POSIX shell or Git Bash, use the following commands. The script includes OpenSCAD when it is on PATH or `OPENSCAD` is set. On Windows, pass `--package` to test the ZIP as well.

```sh
npm ci --ignore-scripts
sh scripts/check.sh
```

[MIT License](LICENSE)
