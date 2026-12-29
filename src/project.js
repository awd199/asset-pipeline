'use strict';
const path = require('node:path');
const offReader = require('./off.js');
const { MAX_INPUT_BYTES } = require('./limits.js');

function fits(text) {
  return Buffer.byteLength(text, 'utf8') <= MAX_INPUT_BYTES;
}

// OpenSCAD can reorder vertices and faces between runs. Preserve winding when sorting.
function sortMesh(mesh) {
  const { positions: p, indices: idx } = mesh;
  const order = Array.from({ length: p.length / 3 }, (_, i) => i);
  order.sort(
    (a, b) => p[3 * a] - p[3 * b] || p[3 * a + 1] - p[3 * b + 1] || p[3 * a + 2] - p[3 * b + 2]
  );
  const map = new Uint32Array(order.length);
  const positions = [];
  for (let i = 0; i < order.length; i++) {
    const j = order[i];
    map[j] = i;
    positions.push(p[3 * j] || 0, p[3 * j + 1] || 0, p[3 * j + 2] || 0);
  }
  const triangles = [];
  for (let i = 0; i < idx.length; i += 3) {
    const a = map[idx[i]],
      b = map[idx[i + 1]],
      c = map[idx[i + 2]];
    const min = Math.min(a, b, c);
    triangles.push(min === a ? [a, b, c] : min === b ? [b, c, a] : [c, a, b]);
  }
  triangles.sort((a, b) => a[0] - b[0] || a[1] - b[1] || a[2] - b[2]);
  return { ...mesh, positions, indices: triangles.flat() };
}

function nameFromFile(file) {
  const name = path
    .basename(file, path.extname(file))
    .slice(0, 80)
    .replace(/[^\p{L}\p{M}\p{N} _.()-]+/gu, ' ')
    .replace(/ {2,}/g, ' ')
    .replace(/\.{2,}/g, '.')
    .trim();
  const reserved = !name || name === '.' || name === 'prototype' || name in Object.prototype;
  return reserved ? 'Imported model' : name;
}

function fromOFF(text, name = 'Imported model') {
  return {
    version: 1,
    name,
    materials: { Base: { color: '#dfa33d', metallic: 0.52, roughness: 0.33, wear: 0.14 } },
    parts: [sortMesh(offReader.read(text))],
  };
}

// JSON.parse silently keeps the last occurrence of a key.
function checkKeys(text) {
  const frames = [];
  for (let i = 0; i < text.length; i++) {
    if (text[i] === '{') {
      if (frames.length > 20) throw Error('Project nesting exceeds 20 levels.');
      frames.push(new Set());
    } else if (text[i] === '}') frames.pop();
    else if (text[i] === '"') {
      const start = i;
      for (i++; i < text.length && text[i] !== '"'; i++) if (text[i] === '\\') i++;
      let j = i + 1;
      while (j < text.length && /\s/.test(text[j])) j++;
      if (text[j] !== ':') continue;
      const key = JSON.parse(text.slice(start, i + 1));
      const frame = frames.at(-1);
      if (frame.has(key))
        throw Error('Duplicate JSON key "' + key.slice(0, 80) + '" at position ' + (start + 1) + '.');
      frame.add(key);
    }
  }
}

function read(text) {
  if (typeof text !== 'string' || !fits(text)) throw Error('Projects must not exceed 16 MiB.');
  text = text.replace(/^\uFEFF/, '');
  const data = JSON.parse(text);
  checkKeys(text);
  return data;
}

function serialize(scene) {
  const text = [
    '{',
    '  "version": 1,',
    '  "name": ' + JSON.stringify(scene.name) + ',',
    '  "materials": {',
    Object.entries(scene.materials)
      .map(([key, m]) => '    ' + JSON.stringify(key) + ': ' + JSON.stringify(m))
      .join(',\n'),
    '  },',
    '  "parts": [',
    scene.parts.map((p) => '    ' + JSON.stringify(p)).join(',\n'),
    '  ]',
    '}',
    '',
  ].join('\n');
  if (fits(text)) return text;
  const compact = JSON.stringify(scene);
  if (!fits(compact))
    throw Error(
      'Generated JSON exceeds 16 MiB. Simplify the mesh so the project can be reopened.'
    );
  return fits(compact + '\n') ? compact + '\n' : compact;
}

module.exports = { fromOFF, nameFromFile, read, serialize };
