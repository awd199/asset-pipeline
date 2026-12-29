'use strict';

const assert = require('node:assert/strict');
const fs = require('node:fs');
const path = require('node:path');
const { inflateSync } = require('node:zlib');
const { run } = require('../pipeline.cjs');

// A red triangle faces away from the camera. The blue one behind it must
// remain visible. The two rotated solids exercise near-zero normal components.
const root = process.argv[2];
const source = path.join(root, 'visibility.json');
const output = path.join(root, 'visibility');
const triangle = { shape: 'mesh', positions: [-1, -1, 0, 1, -1, 0, 0, 1, 0] };
fs.writeFileSync(source, JSON.stringify({
  version: 1, name: 'Visibility',
  materials: { Red: { color: '#ff0000' }, Blue: { color: '#0000ff' } },
  parts: [
    { ...triangle, name: 'Back', material: 'Red', indices: [0, 2, 1], position: [0, 0, 0.1] },
    { ...triangle, name: 'Front', material: 'Blue', indices: [0, 1, 2] },
    { name: 'Ring', shape: 'torus', material: 'Red', size: [1, 0.25, 1], position: [-2, 0, 0], rotation: [0, 90, 0] },
    { name: 'Pin', shape: 'cylinder', material: 'Blue', size: [1, 1, 1], bevel: 0.2, position: [2, 0, 0], rotation: [0, 180, 90] },
  ],
}));
run([source, output, '--png']);

// The renderer writes one RGB8 IDAT chunk with PNG Sub filtering.
const png = fs.readFileSync(path.join(output, 'preview.png'));
assert.equal(png.toString('ascii', 37, 41), 'IDAT');
const rows = inflateSync(png.subarray(41, 41 + png.readUInt32BE(33)));
const stride = 900 * 3 + 1;
assert.equal(rows.length, 900 * stride);
const start = 450 * stride;
assert.equal(rows[start], 1);
const rgb = [0, 0, 0];
for (let x = 0; x <= 450; x++) {
  for (let k = 0; k < 3; k++) rgb[k] = (rgb[k] + rows[start + 1 + x * 3 + k]) & 255;
}
assert(rgb[2] > rgb[0] + 40 && rgb[2] > rgb[1] + 40, 'Expected a blue center pixel, got ' + rgb);
