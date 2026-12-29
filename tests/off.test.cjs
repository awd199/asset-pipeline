'use strict';

const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const OFF = require('../src/off.js');
const Geometry = require('../src/geometry.js');
const { fromOFF } = require('../src/project.js');

const src = 'OFF 4 2 0\n0 0 0\n1 0 0\n0 1 0\n0 0 1\n3 0 1 2\n3 0 3 1\n';
const scene = (p) => ({
  version: 1,
  name: 'Plate',
  materials: { Base: { color: '#abc123' } },
  parts: [p],
});

test('OFF imports are stable across reordering and preserve winding', () => {
  const permuted = 'OFF 4 2 0\n0 0 1\n0 1 0\n1 0 0\n0 0 0\n3 0 2 3\n3 2 1 3\n';
  assert.deepEqual(fromOFF(src), fromOFF(permuted));
  assert.notDeepEqual(fromOFF(src), fromOFF(src.replace('3 0 1 2', '3 0 2 1')));
});

test('renumbered coincident vertices keep their separate connections', () => {
  const header = 'OFF 5 2 0\n0 0 0\n0 0 0\n1 0 0\n1 1 0\n1 0 1\n';
  const a = fromOFF(header + '3 0 2 3\n3 1 4 2\n');
  const b = fromOFF(header + '3 2 1 3\n3 2 0 4\n');
  const swapped = fromOFF(header + '3 0 4 2\n3 1 2 3\n');
  assert.deepEqual(a, swapped);
  assert.equal(new Set(a.parts[0].indices).size, 5);
  assert.notDeepEqual(a, b);
});

test('OFF coordinates convert from Z up to Y up', () => {
  const part = OFF.read(src);
  assert.deepEqual(part, {
    name: 'Model',
    material: 'Base',
    shape: 'mesh',
    positions: [0, 0, 0, 1, 0, 0, 0, 0, -1, 0, 1, 0],
    indices: [0, 1, 2, 0, 3, 1],
  });
  assert.deepEqual(
    OFF.read(src.replace('OFF ', '\uFEFFOFF\r\n# comment\r\n').replace('1 0 0', '1e0 0 0 # X')),
    part
  );
});

test('flat faces have a single level of detail', () => {
  const part = OFF.read(src);
  const flat = Geometry.generate(scene(part));
  assert.equal(flat.triangles, 2);
  assert.deepEqual(flat.parts[0].normals, [0, 1, 0, 0, 1, 0, 0, 1, 0, 0, 0, -1, 0, 0, -1, 0, 0, -1]);
  assert.deepEqual(flat.parts[0].indices, [0, 1, 2, 3, 4, 5]);
  assert.deepEqual(flat, Geometry.generate(scene(part), 1));
});

test('transforms apply to imported meshes', () => {
  const part = OFF.read(src);
  const transformed = Geometry.generate(scene({ ...part, rotation: [90, 0, 0], position: [2, 3, 4] }));
  assert.deepEqual(transformed.bounds, { min: [2, 3, 4], max: [3, 4, 5] });
});

const rectangle = 'OFF 4 1 0\n0 0 0\n2 0 0\n2 1 0\n0 1 0\n';
const quad = rectangle + '4 0 1 2 3\n';
const pentagon = 'OFF 5 1 0\n0 0 0\n2 0 0\n3 1 0\n1 3 0\n-1 1 0\n';

test('convex polygons triangulate independently of the starting vertex', () => {
  assert.deepEqual(OFF.read(quad).indices, [3, 0, 1, 3, 1, 2]);
  assert.deepEqual(OFF.read(rectangle + '4 2 3 0 1'), OFF.read(quad));
  assert.deepEqual(OFF.read(rectangle + '4 0 3 2 1').indices, [3, 2, 1, 3, 1, 0]);
  assert.deepEqual(fromOFF('OFF 4 1 0\n2 0 0\n0 1 0\n2 1 0\n0 0 0\n4 0 2 1 3'), fromOFF(quad));
  assert.equal(OFF.read(pentagon + '5 0 1 2 3 4').indices.length, 9);
});

test('invalid polygons report the offending geometry', () => {
  assert.throws(() => OFF.read(quad.replace('2 1 0', '2 1 1')), /non-planar/);
  assert.throws(() => OFF.read(rectangle + '4 0 2 1 3'), /self-intersecting/);
  assert.throws(() => OFF.read(rectangle + '4 0 1 1 3'), /degenerate/);
  assert.throws(() => OFF.read(rectangle + '4 0 1 2'), /number of indices/);
  assert.throws(() => OFF.read(pentagon + '5 0 2 4 1 3'), /self-intersecting/);
  assert.throws(() => OFF.read(pentagon.replace('3 1 0', '0.5 1 0') + '5 0 1 2 3 4'), /concave/);
});

test('OFF import ignores RGB and RGBA face colors', () => {
  const colored = src.replace('3 0 1 2', '3 0 1 2 255 0 0').replace('3 0 3 1', '3 0 3 1 0 0.5 1 1');
  assert.deepEqual(OFF.read(colored), OFF.read(src));
});

test('malformed OFF face colors are rejected', () => {
  for (const color of ['0 red 1', '0 0', '256 0 0', '1 0 0 -1']) {
    assert.throws(() => OFF.read(quad.trim() + ' ' + color), /face color/i);
  }
});

test('triangle budget includes pending faces', () => {
  assert.throws(() => OFF.read(rectangle.replace('4 1 0', '4 80000 0') + '4 0 1 2 3'), /80000 triangles/);
  const maxFaces = rectangle.replace('4 1 0', '4 40000 0') + '4 0 1 2 3\n'.repeat(40000);
  assert.equal(OFF.read(maxFaces).indices.length, 240000);
});

test('large polygons can span long OFF lines', () => {
  const sides = 1200;
  const circle = Array.from({ length: sides }, (_, i) => {
    const angle = 2 * Math.PI * i / sides;
    return [Math.cos(angle), Math.sin(angle), 0].join(' ');
  });
  const disk = [`OFF ${sides} 1 0`, ...circle, [sides, ...circle.keys()].join(' ')];
  assert.equal(OFF.read(disk.join('\n')).indices.length, 3 * (sides - 2));
});

test('malformed OFF input is rejected', () => {
  for (const bad of [
    '',
    null,
    'COFF',
    'OFF 240001 1 0',
    'OFF 3 80001 0',
    'OFF -3 2 0',
    src.replace('3 0 1 2', '4 0 1 2 3'),
    src.replace('3 0 1 2', '3 0 1 4'),
    src.replace('3 0 1 2', '3 0 -1 2'),
    src.replace('3 0 1 2', '3 0 1 1'),
    src.replace('0 1 0', '2 0 0'),
    src.replace('1 0 0', 'NaN 0 0'),
    src.replace('1 0 0', '1e999 0 0'),
    src.replace('1 0 0', '0xf 0 0'),
    src.replace('1 0 0', '1001 0 0'),
    src.slice(0, -3),
    src + 'console.log(1)',
  ])
    assert.throws(() => OFF.read(bad), /OFF/);
});

test('imported mesh data is validated before generation', () => {
  const part = OFF.read(src);
  for (const bad of [
    { size: [1, 2, 3] },
    { segments: 8 },
    { bevel: 0 },
    { positions: null },
    { positions: new Array(720003) },
    { positions: [0, 0, 0, 1, 0, 0, 2, 0, 0], indices: [0, 1, 2] },
    { positions: [0, 0, 0, 1, 0, 0, 0, Infinity, 0], indices: [0, 1, 2] },
    { indices: [] },
    { indices: [0, 1] },
    { indices: [0, 0, 2] },
    { indices: [0, 1, -1] },
    { indices: [0, 1, 1.5] },
    { indices: [0, 1, 4] },
    { indices: new Array(240003) },
  ])
    assert.throws(() => Geometry.generate(scene({ ...part, ...bad })), /\$\.parts\[0\]/);
});

for (const file of process.argv.slice(2)) {
  test(`flat normals follow face winding for ${file}`, () => {
    const mesh = OFF.read(fs.readFileSync(file, 'utf8'));
    const result = Geometry.generate(scene(mesh));
    assert.equal(result.triangles, mesh.indices.length / 3);
    assert.deepEqual(result, Geometry.generate(scene(mesh), 1));
    const { positions, normals } = result.parts[0];
    for (let i = 0; i < normals.length; i += 9) {
      const n = normals.slice(i, i + 3);
      assert.ok(Math.abs(Math.hypot(...n) - 1) < 1e-10);
      assert.deepEqual(normals.slice(i + 3, i + 9), [...n, ...n]);
      const [ax, ay, az, bx, by, bz, cx, cy, cz] = positions.slice(i, i + 9);
      const dot =
        n[0] * ((by - ay) * (cz - az) - (bz - az) * (cy - ay)) +
        n[1] * ((bz - az) * (cx - ax) - (bx - ax) * (cz - az)) +
        n[2] * ((bx - ax) * (cy - ay) - (by - ay) * (cx - ax));
      assert.ok(dot > 0);
    }
  });
}
