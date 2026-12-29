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
| `torus` | Outer diameters X and Z, tube diameter Y. Both outer diameters must exceed twice Y. |
| `mesh` | Supply flat XYZ triples in `positions` and zero-based triangle triples in `indices`. Omit `size`, `segments` and `bevel`. |

- `rotation` applies degrees around fixed axes X → Y → Z (±3,600° per axis). Then `position` translates the part (±1,000 per axis). Both default to `[0, 0, 0]`.
- `segments` controls subdivisions. Use an integer from 3 to 128. The default is 3 for boxes and 32 for other primitives. Elliptical rings round up to a multiple of four.
- `bevel` rounds box and cylinder edges. It defaults to 0 and must stay below half the smallest dimension.

Each input is limited to 16 MiB, 1–256 parts, 1–64 materials and 80,000 triangles per detail level. Each mesh accepts 3–240,000 vertices with coordinates in ±1,000.

## OpenSCAD and OFF

For `.scad` input, install OpenSCAD and add it to your PATH or set `OPENSCAD` to its executable path. Only run trusted files. OpenSCAD can read local files.

```sh
node pipeline.cjs examples/star.scad out/star
node pipeline.cjs out/star/source.off out/plate
```

ASCII OFF import maps `[x, y, z]` to `[x, z, -y]` without rescaling. Coordinates must stay within ±1,000. For designs in millimeters, apply `scale(0.001)` in OpenSCAD to convert to meters. Use triangles or strictly convex planar faces.

The file name supplies the project name. RGB and RGBA face colors (0–1 or integer 0–255) are ignored. COFF vertex colors are unsupported.

## Output

| File | Contents |
| --- | --- |
| `model.glb` | Detailed glTF 2.0 model with one node per part, normals and PBR materials. |
| `model-low.glb` | Lower-detail model, written only when fewer subdivisions reduce the triangle count. |
| `manifest.json` | Part count, materials in use, vertex and triangle counts and XYZ dimensions by detail level. |
| `project.json` | Editable project. Pass it back to the CLI to rebuild the model. |
| `source.off` | Original OFF mesh or the mesh exported by OpenSCAD. |
| `preview.png` | Optional 900 × 900 preview of the detailed model. |

The PNG preview uses the same vertex colors (`COLOR_0`) as the detailed GLB for surface wear. Enable vertex colors in your viewer. Lighting and tone mapping can differ between viewers.

## Windows preview renderer

The Windows x64 ZIP includes `bin/preview.exe`. Extract it, open a terminal in the folder containing `pipeline.cmd` and run this with Node.js 20 or later.

```powershell
.\pipeline.cmd examples/radio.json out/radio --png
```

### Building from source

PNG previews require MinGW-w64 x64 with C++20, OpenMP and zlib. Build the renderer with Windows PowerShell 5.1 or PowerShell 7.

```powershell
powershell.exe -NoProfile -ExecutionPolicy RemoteSigned -File .\build.ps1
node pipeline.cjs examples/radio.json out/radio --png
```

Windows blocks scripts from a ZIP downloaded in a browser. After reviewing them, run `Unblock-File .\build.ps1, .\renderer\build-renderer.ps1` in PowerShell before building. A Git clone needs no unblocking.

With PowerShell 7, use `pwsh -NoProfile -File .\build.ps1`. Use `-Bin` to override `C:\msys64\mingw64\bin`.

Run `npm.cmd run build:win` or add `-Package` to the build command to create a Windows ZIP in `dist/`. The packager reads licenses from the adjacent `share/licenses` directory unless you specify `-Licenses`.

## Tests (source checkout)

Run `npm test` for the core tests or `npm run test:scad` for the OpenSCAD integration test. For optional validation with the Khronos glTF Validator, run `npm ci --ignore-scripts` and then `npm run test:glb`.

[MIT License](LICENSE)
