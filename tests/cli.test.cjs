'use strict';

const { test } = require('node:test');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const os = require('node:os');
const { run } = require('../pipeline.cjs');
const { fixtures } = require('./fixtures.cjs');
const { generate } = require('../src/geometry.js');
const { nameFromFile, serialize, read } = require('../src/project.js');
const { exportGLB } = require('../src/glb.js');

function tempDirectory(t) {
  const root = fs.mkdtempSync(path.join(os.tmpdir(), 'asset-test-'));
  t.after(() => fs.rmSync(root, { recursive: true, force: true }));
  return root;
}

test('JSON keys must be unique within each object', () => {
  assert.throws(() => read('{"color":"#ff0000","color":"#000000"}'), /Duplicate JSON key/);
  assert.throws(() => read('{"name":1,"\\u006eame":2}'), /Duplicate JSON key/);
  assert.deepEqual(read('{"a":[{"k":1},{"k":2}]}'), { a: [{ k: 1 }, { k: 2 }] });
});

test('the input size limit counts UTF-8 bytes', () => {
  assert.throws(() => read('"' + '€'.repeat(5600000) + '"'), /16 MiB/);
});

test('project nesting counts both arrays and objects up to 20 levels', () => {
  const nested = (n) => '{"items":['.repeat(n) + '"[{}]"' + ']}'.repeat(n);
  assert.doesNotThrow(() => read(nested(10)));
  assert.throws(() => read('[' + nested(10) + ']'), /20 levels/);
  assert.throws(() => read('{"x":'.repeat(21) + '0' + '}'.repeat(21)), /20 levels/);
});

test('a precision failure reports the level and part and leaves no partial files', t => {
  const root = tempDirectory(t);
  const src = path.join(root, 'fine.json');
  fs.writeFileSync(src, JSON.stringify({
    version: 1, name: 'Test', materials: { M: { color: '#123456' } },
    parts: [{ name: 'Trim', material: 'M', shape: 'box', size: [1, 1, 1], bevel: 1e-6, segments: 32 }],
  }));
  assert.throws(() => run([src, path.join(root, 'out')]), /LOD 0.*Trim.*triangle \d+.*float32/);
  assert.deepEqual(fs.readdirSync(root), ['fine.json']);
});

for (const scene of fixtures()) {
  test(`round trip and overwrite protection for ${scene.name}`, t => {
    const root = tempDirectory(t);
    const src = path.join(root, 'input.json');
    const out = path.join(root, 'example with spaces');
    fs.writeFileSync(src, serialize(scene));
    run([src, out]);
    assert.throws(() => run([src, out]), /already exists/);
    const saved = read(fs.readFileSync(path.join(out, 'project.json'), 'utf8'));
    assert.deepEqual(saved, scene);
    const info = JSON.parse(fs.readFileSync(path.join(out, 'manifest.json'), 'utf8'));
    assert.equal(info.name, saved.name);
    assert.equal(info.parts, saved.parts.length);
    assert.equal(info.materials, new Set(saved.parts.map((part) => part.material)).size);
    const full = generate(saved);
    const low = generate(saved, 1);
    const meshes = low.triangles < full.triangles ? [full, low] : [full];
    assert.equal(info.lods.length, meshes.length);
    const files = ['manifest.json', 'project.json', ...info.lods.map(lod => lod.file)];
    assert.deepEqual(fs.readdirSync(out).sort(), files.sort());
    for (const [level, mesh] of meshes.entries()) {
      const item = info.lods[level];
      assert.equal(item.level, level);
      assert.equal(item.file, level === 0 ? 'model.glb' : 'model-low.glb');
      const bytes = fs.readFileSync(path.join(out, item.file));
      assert.deepEqual(new Uint8Array(bytes), exportGLB(mesh));
      assert.equal(item.triangles, mesh.triangles);
      assert.equal(item.vertices, mesh.parts.reduce((n, p) => n + p.positions.length / 3, 0));
      assert.deepEqual(item.dimensions, mesh.bounds.max.map((x, i) => x - mesh.bounds.min[i]));
    }
  });
}

test('file names yield readable project names', () => {
  assert.equal(nameFromFile('Nuts & bolts.off'), 'Nuts bolts');
  assert.equal(nameFromFile('parts/Gear   (left).scad'), 'Gear (left)');
  assert.equal(nameFromFile('&&.off'), 'Imported model');
});

test('OFF import names the project after the file and preserves the source', t => {
  const root = tempDirectory(t);
  const src = path.join(root, 'Plate 02.off');
  const out = path.join(root, 'result');
  const off = 'OFF 3 1 0\n0 0 0\n1 0 0\n0 1 0\n3 0 1 2 255 0 0\n';
  fs.writeFileSync(src, off);
  run([src, out]);
  const project = fs.readFileSync(path.join(out, 'project.json'), 'utf8');
  assert.equal(read(project).name, 'Plate 02');
  assert.ok(project.endsWith('\n'));
  assert.equal(fs.readFileSync(path.join(out, 'source.off'), 'utf8'), off);
});

test('the PNG option requires an output directory', () => {
  assert.throws(() => run(['missing.json', '--png']), /Usage:/);
});

test('invalid projects leave no output directory', t => {
  const root = tempDirectory(t);
  const bad = path.join(root, 'invalid.json');
  const dst = path.join(root, 'error');
  fs.writeFileSync(bad, '{"version":1}');
  assert.throws(() => run([bad, dst]));
  assert(!fs.existsSync(dst));
});
