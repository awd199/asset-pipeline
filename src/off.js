'use strict';

const { MAX_INPUT_BYTES, MAX_COORDINATE, MAX_TRIANGLES, MAX_VERTICES } = require('./limits.js');
const decimal = /^[+-]?(?:\d+\.?\d*|\.\d+)(?:[Ee][+-]?\d+)?$/;

function validFaceColor(tokens) {
  if ((tokens.length !== 3 && tokens.length !== 4) || !tokens.every(t => decimal.test(t))) return false;
  const channels = tokens.map(Number);
  return channels.every(c => c >= 0 && c <= 1) ||
    channels.every(c => Number.isInteger(c) && c >= 0 && c <= 255);
}

// For strictly convex polygons, select a pivot by coordinates so that
// vertex numbering does not affect triangulation. Preserve winding.
function triangulate(p, ids, out, fail) {
  const n = ids.length;
  let pivot = 0;
  for (let i = 1; i < n; i++) {
    const a = 3 * ids[i],
      b = 3 * ids[pivot];
    if ((p[a] - p[b] || p[a + 1] - p[b + 1] || p[a + 2] - p[b + 2]) < 0) pivot = i;
  }
  const ring = ids.slice(pivot).concat(ids.slice(0, pivot));
  const start = 3 * ring[0];
  const v = ring.map((i) => [
    p[3 * i] - p[start],
    p[3 * i + 1] - p[start + 1],
    p[3 * i + 2] - p[start + 2],
  ]);
  const cross = (a, b) => [
    a[1] * b[2] - a[2] * b[1],
    a[2] * b[0] - a[0] * b[2],
    a[0] * b[1] - a[1] * b[0],
  ];
  const dot = (a, b) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
  const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
  // Sum signed areas to avoid estimating the plane from
  // a thin triangle on a cap with many sides.
  const normal = [0, 0, 0];
  let span = 0;
  for (let i = 1; i < n; i++) {
    span = Math.max(span, Math.hypot(...v[i]));
    const face = cross(v[i - 1], v[i]);
    for (let k = 0; k < 3; k++) normal[k] += face[k];
  }
  const area = Math.hypot(...normal);
  if (!area) fail('self-intersecting or degenerate face');
  // OpenSCAD rounds coordinates when exporting decimal OFF.
  for (const point of v) {
    if (Math.abs(dot(point, normal)) > span * area * 1e-5) fail('non-planar face');
  }
  // Fan rays must stay in one half-plane and advance monotonically.
  // This prevents self-intersections. Check each corner for concavity
  // and collinear edges in linear time.
  const positive = (a, b) => dot(cross(a, b), normal) > 0;
  for (let i = 0; i < n; i++) {
    const prev = v[(i + n - 1) % n],
      cur = v[i],
      next = v[(i + 1) % n];
    if (
      !positive(sub(cur, prev), sub(next, cur)) ||
      (i >= 2 && (!positive(v[1], cur) || !positive(prev, cur)))
    ) {
      fail('concave, self-intersecting or degenerate face. Use strictly convex planar faces');
    }
  }
  for (let i = 2; i < n; i++) out.push(ring[0], ring[i - 1], ring[i]);
}

function read(text) {
  if (typeof text !== 'string' || Buffer.byteLength(text, 'utf8') > MAX_INPUT_BYTES) {
    throw new Error('OFF: expected at most 16 MiB of text');
  }
  let cursor = 0,
    line = 0;
  function fail(reason) {
    throw new Error('OFF, line ' + line + ': ' + reason);
  }
  function row(maxLength = 4096) {
    while (cursor < text.length) {
      line++;
      const next = text.indexOf('\n', cursor);
      const end = next < 0 ? text.length : next;
      if (end - cursor > maxLength) fail('line too long');
      const data = text.slice(cursor, end).replace(/#.*/, '').trim();
      cursor = end + 1;
      if (data) return data.split(/\s+/);
    }
    return [];
  }
  function integer(token, label, min, max) {
    const n = Number(token);
    if (!/^\d+$/.test(token) || !Number.isSafeInteger(n) || n < min || n > max) {
      fail(label + ' outside the range ' + min + ' to ' + max);
    }
    return n;
  }
  function coord(token) {
    const n = Number(token);
    if (!decimal.test(token) || !Number.isFinite(n) || Math.abs(n) > MAX_COORDINATE)
      fail('invalid coordinate or value outside ±' + MAX_COORDINATE);
    return n;
  }

  let header = row();
  if (header[0] === 'COFF') fail('COFF vertex colors are not supported');
  if (header.shift() !== 'OFF') fail('missing OFF signature');
  if (!header.length) header = row();
  if (header.length !== 3) fail('expected vertex, face and edge counts');
  const vertices = integer(header[0], 'vertex count', 3, MAX_VERTICES);
  const faces = integer(header[1], 'face count', 1, MAX_TRIANGLES);
  integer(header[2], 'edge count', 0, MAX_TRIANGLES * 3);
  const positions = [],
    indices = [];
  for (let i = 0; i < vertices; i++) {
    const data = row();
    if (data.length !== 3) fail('expected three coordinates for vertex ' + i);
    const [x, y, z] = data.map(coord);
    positions.push(x, z, -y || 0);
  }
  for (let i = 0; i < faces; i++) {
    const data = row(1024 * 1024);
    const n = integer(data[0], 'vertices on face ' + i, 3, vertices);
    if (data.length < n + 1) fail('incorrect number of indices on face ' + i);
    if (data.length > n + 1 && !validFaceColor(data.slice(n + 1)))
      fail('invalid face color on face ' + i + '. Expected RGB or RGBA');
    if (indices.length / 3 + n - 2 + (faces - i - 1) > MAX_TRIANGLES)
      fail('mesh exceeds ' + MAX_TRIANGLES + ' triangles');
    const ids = data.slice(1, n + 1).map((s) => integer(s, 'index', 0, vertices - 1));
    if (n > 3) {
      triangulate(positions, ids, indices, fail);
      continue;
    }
    const a = ids[0] * 3,
      b = ids[1] * 3,
      c = ids[2] * 3;
    const ux = positions[b] - positions[a],
      uy = positions[b + 1] - positions[a + 1],
      uz = positions[b + 2] - positions[a + 2];
    const vx = positions[c] - positions[a],
      vy = positions[c + 1] - positions[a + 1],
      vz = positions[c + 2] - positions[a + 2];
    if (!Math.hypot(uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx))
      fail('degenerate face ' + i);
    indices.push(ids[0], ids[1], ids[2]);
  }
  if (row().length) fail('trailing data after the last face');
  return { name: 'Model', material: 'Base', shape: 'mesh', positions, indices };
}

module.exports = { read };
