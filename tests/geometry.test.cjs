'use strict';

const { test } = require('node:test');
const assert = require('node:assert/strict');
const Geometry = require('../src/geometry.js');

const part = (shape, extra) => ({ name: shape, shape, material: 'steel', size: [4, 1, 3], ...extra });
const scene = (...parts) => ({
  version: 1,
  name: 'Radio 3D',
  materials: { steel: { color: '#9DAabb' } },
  parts,
});
const xyz = (array, i) => array.slice(i * 3, i * 3 + 3);
const minus = (a, b) => a.map((v, i) => v - b[i]);
const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const cross = (a, b) => [
  a[1] * b[2] - a[2] * b[1],
  a[2] * b[0] - a[0] * b[2],
  a[0] * b[1] - a[1] * b[0],
];

function check(mesh) {
  let total = 0;
  const min = Array(3).fill(Infinity),
    max = Array(3).fill(-Infinity);
  for (const { name, positions, normals, indices } of mesh.parts) {
    assert.equal(positions.length, normals.length);
    assert.equal(positions.length % 3, 0);
    assert.equal(indices.length % 3, 0);
    assert.ok(positions.every(Number.isFinite) && normals.every(Number.isFinite));
    for (let i = 0; i < positions.length; i++) {
      min[i % 3] = Math.min(min[i % 3], positions[i]);
      max[i % 3] = Math.max(max[i % 3], positions[i]);
      if (i % 3 === 0) assert.ok(Math.abs(Math.hypot(...xyz(normals, i / 3)) - 1) < 1e-12);
    }
    assert.ok(indices.every((i) => Number.isInteger(i) && i >= 0 && i * 3 < positions.length));
    let volume = 0;
    for (let i = 0; i < indices.length; i += 3) {
      const ids = indices.slice(i, i + 3);
      const [a, b, c] = ids.map((j) => xyz(positions, j));
      const normal = cross(minus(b, a), minus(c, a));
      for (const j of ids) assert.ok(dot(normal, xyz(normals, j)) > 0, name + ' face ' + i / 3);
      volume += dot(a, normal) / 6;
    }
    assert.ok(volume > 0, name + ' has inverted faces');
    total += indices.length / 3;
  }
  assert.deepEqual(mesh.bounds, { min, max });
  assert.equal(total, mesh.triangles);
}

test('box defaults leave the input unchanged', () => {
  const base = scene(part('box'));
  const plain = Geometry.generate(base);
  assert.deepEqual(plain.materials.steel, { color: '#9DAabb', metallic: 0, roughness: 0.6, wear: 0 });
  assert.deepEqual(plain.bounds, { min: [-2, -0.5, -1.5], max: [2, 0.5, 1.5] });
  assert.equal(plain.triangles, 12);
  assert.equal(plain.hasLod, false);
  assert.equal(Geometry.generate(base, 1).hasLod, false);
  assert.deepEqual(base, scene(part('box')));
});

test('duplicate names are rejected after Unicode normalization', () => {
  assert.throws(() => Geometry.generate(scene(part('box'), part('box'))), /parts\[1\].name.*parts\[0\].name/);
  assert.throws(
    () => Geometry.generate(scene(part('box', { name: 'Café' }), part('box', { name: 'Cafe\u0301' }))),
    /used/
  );
});

test('rotation applies before translation', () => {
  const turned = Geometry.generate(scene(part('box', { rotation: [90, 90, 0], position: [5, 6, 7] })));
  assert.ok(Math.hypot(...minus(turned.bounds.min, [4.5, 4.5, 5])) < 1e-12);
  assert.ok(Math.hypot(...minus(turned.bounds.max, [5.5, 7.5, 9])) < 1e-12);
});

test('beveled edges have smooth normals', () => {
  const rounded = Geometry.generate(scene(part('box', { bevel: 0.1 }), part('cylinder', { bevel: 0.1 })));
  for (const p of rounded.parts) assert.ok(p.normals.some((v) => Math.abs(v) > 0.1 && Math.abs(v) < 0.9));
  check(rounded);
});

test('coarse ellipses have outward normals', () => {
  for (const shape of ['sphere', 'cylinder', 'cone']) {
    check(Geometry.generate(scene(part(shape, { size: [1, 2, 3], segments: 3 }))));
  }
});

for (const segments of [3, 7, 12, 32, 61]) {
  test(`rotated primitives at ${segments} segments preserve both detail levels`, () => {
    const opts = { segments, position: [-4, 1, 3], rotation: [37, -142, 25] };
    const input = scene(
      ...['box', 'cylinder', 'sphere', 'torus', 'cone'].map((shape) => part(shape, opts)),
      part('box', { ...opts, name: 'rounded box', bevel: 0.3 }),
      part('cylinder', { ...opts, name: 'rounded cylinder', bevel: 0.3 })
    );
    const full = Geometry.generate(input),
      low = Geometry.generate(input, 1);
    check(full);
    check(low);
    assert.ok(low.triangles < full.triangles);
    assert(full.hasLod && low.hasLod);
  });
}

function reject(change, path) {
  const input = scene(part('box'));
  change(input, input.parts[0]);
  assert.throws(
    () => Geometry.generate(input),
    (err) => err.message.startsWith(path + ':')
  );
}

test('missing fields report their JSON paths', () => {
  for (const field of ['version', 'name', 'materials', 'parts'])
    reject((s) => delete s[field], '$.' + field);
  for (const field of ['shape', 'size', 'material', 'name'])
    reject((s, p) => delete p[field], '$.parts[0].' + field);
});

test('invalid dimensions, transforms and part properties report their paths', () => {
  for (const [field, value] of Object.entries({
    shape: 'pyramid',
    size: null,
    material: 'missing',
    name: '<script>',
    segments: 3.5,
    bevel: 0.5,
    unknown: true,
  }))
    reject((s, p) => {
      p[field] = value;
    }, '$.parts[0].' + field);
  reject((s, p) => {
    p.size[2] = NaN;
  }, '$.parts[0].size[2]');
  reject((s, p) => {
    p.rotation = [0, Infinity, 0];
  }, '$.parts[0].rotation[1]');
  reject((s, p) => {
    p.position = [1001, 0, 0];
  }, '$.parts[0].position[0]');
  reject((s, p) => {
    p.shape = 'torus';
    p.size = [2, 1, 3];
  }, '$.parts[0].size');
});

test('invalid material properties and reserved keys are rejected', () => {
  reject((s) => {
    s.materials.steel.color = '#abc';
  }, '$.materials.steel.color');
  reject((s) => {
    s.materials.steel.wear = -1;
  }, '$.materials.steel.wear');
  reject((s) => {
    s.materials.steel.other = 0;
  }, '$.materials.steel.other');
  reject((s) => {
    s.materials = JSON.parse('{"__proto__":{"color":"#abcdef"}}');
  }, '$.materials');
});

test('project names and fields are validated', () => {
  reject((s) => {
    s.name = '../escape';
  }, '$.name');
  reject((s) => {
    s.other = null;
  }, '$.other');
});

test('part, material and triangle limits are enforced', () => {
  reject((s) => {
    s.parts.length = 257;
  }, '$.parts');
  reject((s) => {
    s.materials = Object.fromEntries(Array.from({ length: 65 }, (_, i) => ['m' + i, {}]));
  }, '$.materials');
  reject((s) => {
    s.parts = Array.from({ length: 5 }, (_, i) => part('sphere', { name: 'sphere ' + i, segments: 128 }));
  }, '$.parts[4]');
});

test('unsupported levels of detail are rejected', () => {
  assert.throws(() => Geometry.generate(scene(part('box')), 2), /level/);
});
