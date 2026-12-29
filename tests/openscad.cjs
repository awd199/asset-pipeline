'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { compileSCAD } = require('../src/openscad.js');
const Project = require('../src/project.js');
const Geometry = require('../src/geometry.js');
const GLB = require('../src/glb.js');
const readGLB = require('./read-glb.cjs');

function checkSolid(off, vertices, triangles, dimensions) {
  const project = Project.fromOFF(off);
  const mesh = project.parts[0];
  assert.equal(mesh.positions.length, 3 * vertices);
  assert.equal(mesh.indices.length, 3 * triangles);
  assert(mesh.indices.every((i) => Number.isInteger(i) && i >= 0 && i < vertices));
  const model = Geometry.generate(project);
  assert.equal(model.triangles, triangles);
  assert.deepEqual(Geometry.generate(project, 1), model);
  assert.deepEqual(
    model.bounds.min,
    dimensions.map((x) => -x / 2)
  );
  assert.deepEqual(
    model.bounds.max,
    dimensions.map((x) => x / 2)
  );

  const { doc, accessorData } = readGLB(GLB.exportGLB(model));
  const node = doc.nodes[doc.scenes[doc.scene].nodes[0]];
  const prim = doc.meshes[node.mesh].primitives[0];
  assert.equal(prim.mode, 4);
  const index = doc.accessors[prim.indices];
  assert.equal(index.type, 'SCALAR');
  assert([5123, 5125].includes(index.componentType));
  const indices = accessorData[prim.indices];
  function vectors(id) {
    const a = doc.accessors[id];
    assert.equal(a.type, 'VEC3');
    assert.equal(a.componentType, 5126);
    return Array.from({ length: a.count }, (_, i) => accessorData[id].slice(3 * i, 3 * i + 3));
  }
  const pos = vectors(prim.attributes.POSITION);
  const normals = vectors(prim.attributes.NORMAL);
  assert.equal(indices.length, triangles * 3);
  assert.equal(normals.length, pos.length);
  assert.deepEqual(indices, model.parts[0].indices);
  assert(indices.every((i) => i < pos.length));
  const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
  const sub = (a, b) => a.map((x, i) => x - b[i]);
  for (let i = 0; i < indices.length; i += 3) {
    const ids = indices.slice(i, i + 3);
    const [a, b, c] = ids.map((id, j) =>
      pos[id].map((x, k) => {
        const coord = x + node.translation[k];
        assert(Math.abs(coord - mesh.positions[3 * mesh.indices[i + j] + k]) < 1e-6);
        return coord;
      })
    );
    const [x, y, z] = sub(b, a),
      [u, v, w] = sub(c, a);
    const face = [y * w - z * v, z * u - x * w, x * v - y * u];
    // The convex cube and cylinder are centered on the origin. All faces point outward.
    assert(dot(face, a) > 0, 'Degenerate or inverted GLB face: ' + i / 3);
    for (const id of ids) assert(dot(face, normals[id]) > 0);
  }
}

const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'asset test '));
try {
  const source = path.join(directory, 'cube & test.scad');
  assert.throws(() => compileSCAD(source), /SCAD file not found/);
  fs.writeFileSync(source, 'cube([2,3,4], center=true);');
  assert.throws(() => compileSCAD(source, path.join(directory, 'missing.exe')), /OpenSCAD not found/);
  const off = compileSCAD(source);
  assert.match(off, /^OFF\s+8\s+(?:6|12)\s+\d+\s/);
  checkSolid(off, 8, 12, [2, 4, 3]);
  const sides = 32;
  fs.writeFileSync(source, 'cylinder(h=3,r=1,center=true,$fn=' + sides + ');');
  checkSolid(compileSCAD(source), 2 * sides, 4 * sides - 4, [2, 3, 2]);
  assert.deepEqual(fs.readdirSync(directory), [path.basename(source)]);
  fs.writeFileSync(source, 'cube([2,);');
  assert.throws(() => compileSCAD(source), /OpenSCAD failed/);
  fs.truncateSync(source, 16 * 1024 * 1024 + 1);
  assert.throws(() => compileSCAD(source), /16 MiB/);
  console.log(
    'OpenSCAD to GLB passed for cube, cylinder, paths, failures and input size.'
  );
} finally {
  fs.rmSync(directory, { recursive: true, force: true, maxRetries: 3 });
}
