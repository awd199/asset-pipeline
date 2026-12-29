'use strict';

const { MAX_COORDINATE, MAX_PARTS, MAX_TRIANGLES, MAX_VERTICES } = require('./limits.js');

const TAU = 2 * Math.PI;
const ZERO = [0, 0, 0];
const own = (obj, key) => Object.prototype.hasOwnProperty.call(obj, key);

function fail(path, message) {
  throw new Error(path + ': ' + message);
}

function record(obj, path, fields) {
  if (!obj || typeof obj !== 'object' || Array.isArray(obj)) fail(path, 'expected a JSON object');
  const proto = Object.getPrototypeOf(obj);
  if (proto && (Object.getPrototypeOf(proto) !== null || !own(proto, 'constructor')))
    fail(path, 'expected a JSON object');
  if (fields) {
    for (const key of Object.keys(obj)) {
      if (!fields.includes(key)) fail(path + '.' + key.slice(0, 80), 'unknown field');
    }
  }
  return obj;
}

function name(value, path) {
  if (
    typeof value !== 'string' ||
    !value.length ||
    value.length > 80 ||
    value.trim() !== value ||
    !/^[\p{L}\p{M}\p{N} _.()-]+$/u.test(value) ||
    value.includes('..') ||
    value === '.' ||
    value === 'prototype' ||
    own(Object.prototype, value)
  ) {
    fail(path, 'invalid name (use 1 to 80 characters, no paths or special symbols)');
  }
  return value;
}

function number(value, path, low, high) {
  if (!Number.isFinite(value) || value < low || value > high) {
    fail(path, 'expected a finite number between ' + low + ' and ' + high);
  }
  return value;
}

function vector(value, path, low, high) {
  if (!Array.isArray(value) || value.length !== 3) fail(path, 'expected an [x,y,z] vector');
  return [0, 1, 2].map((i) => number(value[i], path + '[' + i + ']', low, high));
}

function readMaterials(input) {
  const materials = {};
  const keys = Object.keys(record(input, '$.materials'));
  if (!keys.length || keys.length > 64) fail('$.materials', 'use 1 to 64 materials');
  for (const key of keys) {
    name(key, '$.materials');
    const path = '$.materials.' + key;
    const mat = record(input[key], path, ['color', 'metallic', 'roughness', 'wear']);
    if (typeof mat.color !== 'string' || !/^#[0-9a-f]{6}$/i.test(mat.color)) {
      fail(path + '.color', 'expected a #rrggbb color');
    }
    const normalized = { color: mat.color };
    for (const field of ['metallic', 'roughness', 'wear']) {
      normalized[field] = own(mat, field)
        ? number(mat[field], path + '.' + field, 0, 1)
        : field === 'roughness'
          ? 0.6
          : 0;
    }
    materials[key] = normalized;
  }
  return materials;
}

function normalAt(positions, indices, i) {
  const a = 3 * indices[i],
    b = 3 * indices[i + 1],
    c = 3 * indices[i + 2];
  const ux = positions[b] - positions[a],
    uy = positions[b + 1] - positions[a + 1],
    uz = positions[b + 2] - positions[a + 2];
  const vx = positions[c] - positions[a],
    vy = positions[c + 1] - positions[a + 1],
    vz = positions[c + 2] - positions[a + 2];
  return [uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx];
}

function validateMesh({ positions, indices }, path) {
  if (
    !Array.isArray(positions) ||
    positions.length < 9 ||
    positions.length > MAX_VERTICES * 3 ||
    positions.length % 3
  ) {
    fail(path + '.positions', 'use 3 to ' + MAX_VERTICES + ' XYZ vertices');
  }
  if (!Array.isArray(indices) || !indices.length || indices.length > MAX_TRIANGLES * 3 || indices.length % 3) {
    fail(path + '.indices', 'use 1 to ' + MAX_TRIANGLES + ' triangles');
  }
  for (let i = 0; i < positions.length; i++)
    number(positions[i], path + '.positions[' + i + ']', -MAX_COORDINATE, MAX_COORDINATE);
  for (let i = 0; i < indices.length; i++) {
    if (!Number.isInteger(indices[i]) || indices[i] < 0 || indices[i] >= positions.length / 3) {
      fail(path + '.indices[' + i + ']', 'invalid vertex index');
    }
    if (i % 3 === 2 && !Math.hypot(...normalAt(positions, indices, i - 2))) {
      fail(path + '.indices[' + (i - 2) + ']', 'degenerate face');
    }
  }
  return { positions, indices, count: indices.length / 3 };
}

function prepare(part, path, materials, lod) {
  const fields = ['name', 'material', 'shape', 'position', 'rotation'];
  record(
    part,
    path,
    fields.concat(part?.shape === 'mesh' ? ['positions', 'indices'] : ['size', 'segments', 'bevel'])
  );
  name(part.name, path + '.name');
  name(part.material, path + '.material');
  if (!own(materials, part.material)) fail(path + '.material', 'unknown material');
  const shape = part.shape;
  const position = own(part, 'position')
    ? vector(part.position, path + '.position', -MAX_COORDINATE, MAX_COORDINATE)
    : ZERO;
  const rotation = own(part, 'rotation')
    ? vector(part.rotation, path + '.rotation', -3600, 3600)
    : ZERO;
  if (shape === 'mesh')
    return {
      name: part.name,
      material: part.material,
      shape,
      position,
      rotation,
      ...validateMesh(part, path),
    };
  if (!['box', 'cylinder', 'sphere', 'torus', 'cone'].includes(shape))
    fail(path + '.shape', 'unknown shape');
  const size = vector(part.size, path + '.size', 0.001, MAX_COORDINATE);
  const segments = own(part, 'segments')
    ? number(part.segments, path + '.segments', 3, 128)
    : shape === 'box'
      ? 3
      : 32;
  if (!Number.isInteger(segments)) fail(path + '.segments', 'expected an integer');
  const limit = Math.min(...size) / 2;
  const bevel = own(part, 'bevel') ? number(part.bevel, path + '.bevel', 0, limit) : 0;
  if (bevel && !['box', 'cylinder'].includes(shape))
    fail(path + '.bevel', 'only box and cylinder support bevels');
  if (bevel && (bevel < 1e-7 || limit - bevel < 1e-7)) {
    fail(path + '.bevel', 'allow a 0.0000001 gap between zero, the radius and half the smallest dimension');
  }
  if (shape === 'torus' && Math.min(size[0], size[2]) - 2 * size[1] < 1e-7) {
    fail(path + '.size', 'twice the cross-section diameter (Y) must be less than both X and Z');
  }

  let n = lod ? Math.min(segments, Math.max(8, Math.ceil(segments / 2))) : segments;
  // Sample both axes of an ellipse so a face cannot cross an extremum.
  if (shape !== 'box' && size[0] !== size[2]) n = 4 * Math.ceil(n / 4);
  const steps = !bevel ? 0 : shape === 'box' ? Math.ceil(segments / (lod ? 4 : 2)) : Math.ceil(n / 12);
  const bands = shape === 'torus' ? 4 * Math.ceil(n / 12) : 2 * Math.ceil(n / 4);
  const count = {
    box: 12 * (2 * steps + 1) ** 2,
    cylinder: 4 * n * (steps + 1),
    sphere: 2 * n * (bands - 1),
    cone: 2 * n,
    torus: 2 * n * bands,
  }[shape];
  return {
    name: part.name,
    material: part.material,
    shape,
    size,
    position,
    rotation,
    bevel,
    n,
    steps,
    bands,
    count,
  };
}

// Rotate in degrees around the fixed X, Y and Z axes, in that order.
function rotationMatrix(degrees) {
  const [x, y, z] = degrees.map((v) => (v * Math.PI) / 180);
  const [a, b, c] = [x, y, z].map(Math.cos);
  const [u, v, w] = [x, y, z].map(Math.sin);
  return [
    b * c,
    u * v * c - a * w,
    a * v * c + u * w,
    b * w,
    u * v * w + a * c,
    a * v * w - u * c,
    -v,
    u * b,
    a * b,
  ];
}

function build(p, bounds) {
  const positions = [],
    normals = [],
    indices = [];
  const m = rotationMatrix(p.rotation);
  function vertex(x, y, z, nx, ny, nz) {
    const index = positions.length / 3;
    const length = Math.hypot(nx, ny, nz);
    for (let k = 0; k < 3; k++) {
      const i = k * 3;
      const v = p.position[k] + m[i] * x + m[i + 1] * y + m[i + 2] * z;
      positions.push(v);
      normals.push((m[i] * nx + m[i + 1] * ny + m[i + 2] * nz) / length);
      bounds.min[k] = Math.min(bounds.min[k], v);
      bounds.max[k] = Math.max(bounds.max[k], v);
    }
    return index;
  }
  if (p.shape === 'mesh') {
    for (let i = 0; i < p.indices.length; i += 3) {
      const normal = normalAt(p.positions, p.indices, i);
      for (let j = i; j < i + 3; j++) {
        const k = 3 * p.indices[j];
        indices.push(vertex(p.positions[k], p.positions[k + 1], p.positions[k + 2], ...normal));
      }
    }
  } else if (p.shape === 'box') box(p, vertex, indices);
  else revolution(p, vertex, indices);
  return { name: p.name, material: p.material, positions, normals, indices };
}

// Project each face grid onto the rectangular core expanded by the radius.
function box({ size, bevel, steps }, vertex, indices) {
  const core = size.map((d) => d / 2 - bevel);
  const side = 2 * steps + 2;
  for (let axis = 0; axis < 3; axis++) {
    for (const sign of [-1, 1]) {
      const u = (axis + (sign > 0 ? 1 : 2)) % 3;
      const v = 3 - axis - u;
      const center = [],
        normal = [];
      center[axis] = sign * core[axis];
      normal[axis] = sign;
      for (let j = 0; j < side; j++) {
        for (let i = 0; i < side; i++) {
          center[u] = i <= steps ? -core[u] : core[u];
          center[v] = j <= steps ? -core[v] : core[v];
          normal[u] = steps ? (i <= steps ? i - steps : i - steps - 1) / steps : 0;
          normal[v] = steps ? (j <= steps ? j - steps : j - steps - 1) / steps : 0;
          const r = bevel / Math.hypot(...normal);
          const k = vertex(...center.map((c, d) => c + normal[d] * r), ...normal);
          if (i && j) indices.push(k - side - 1, k - side, k, k - side - 1, k, k - 1);
        }
      }
    }
  }
}

function revolution({ shape, size, n, bands, steps, bevel }, vertex, indices) {
  const [rx, h, rz] = size.map((d) => d / 2);
  function ring(sample) {
    let first;
    for (let i = 0; i < n; i++) {
      const angle = (TAU * i) / n;
      const index = sample(Math.cos(angle), Math.sin(angle));
      if (!i) first = index;
    }
    return first;
  }
  function join(a, b) {
    for (let i = 0; i < n; i++) {
      const j = (i + 1) % n;
      indices.push(a + i, b + i, b + j, a + i, b + j, a + j);
    }
  }
  function fan(start, sign) {
    const pole = vertex(0, sign * h, 0, 0, sign, 0);
    for (let i = 0; i < n; i++) {
      const a = start + i,
        b = start + ((i + 1) % n);
      if (sign > 0) indices.push(pole, b, a);
      else indices.push(pole, a, b);
    }
  }
  function cap(sign) {
    fan(
      ring((c, s) => vertex((rx - bevel) * c, sign * h, (rz - bevel) * s, 0, sign, 0)),
      sign
    );
  }
  // Cross the tangents for a normal that also works on elliptical rings.
  function arc(radius, centerY, angle) {
    const c = Math.cos(angle),
      s = Math.sin(angle);
    const a = rx - radius + radius * c,
      b = rz - radius + radius * c;
    return ring((u, v) =>
      vertex(a * u, centerY + radius * s, b * v, b * u * c, (b * u * u + a * v * v) * s, a * v * c)
    );
  }
  let last, first;
  function append(start) {
    if (last !== undefined) join(last, start);
    else first = start;
    last = start;
  }
  if (shape === 'sphere') {
    for (let j = 1; j < bands; j++) {
      const lat = Math.PI * (j / bands - 0.5);
      const c = Math.cos(lat),
        s = Math.sin(lat);
      append(ring((u, v) => vertex(rx * c * u, h * s, rz * c * v, (c * u) / rx, s / h, (c * v) / rz)));
    }
    fan(first, -1);
    fan(last, 1);
  } else if (shape === 'torus') {
    for (let j = 0; j < bands; j++) append(arc(h, 0, (TAU * j) / bands));
    join(last, first);
  } else if (shape === 'cone') {
    cap(-1);
    const start = ring((u, v) => vertex(rx * u, -h, rz * v, u / rx, 1 / (2 * h), v / rz));
    for (let i = 0; i < n; i++) {
      const angle = (TAU * (i + 0.5)) / n;
      const tip = vertex(0, h, 0, Math.cos(angle) / rx, 1 / (2 * h), Math.sin(angle) / rz);
      indices.push(start + i, tip, start + ((i + 1) % n));
    }
  } else {
    cap(-1);
    for (let i = -steps; i <= 0; i++)
      append(arc(bevel, bevel - h, (i * Math.PI) / (2 * (steps || 1))));
    for (let i = 0; i <= steps; i++) append(arc(bevel, h - bevel, (i * Math.PI) / (2 * (steps || 1))));
    cap(1);
  }
}

function generate(scene, level = 0) {
  if (level !== 0 && level !== 1) fail('level', 'use 0 or 1');
  record(scene, '$', ['version', 'name', 'materials', 'parts']);
  if (scene.version !== 1) fail('$.version', 'expected version 1');
  name(scene.name, '$.name');
  const materials = readMaterials(scene.materials);
  if (!Array.isArray(scene.parts) || !scene.parts.length || scene.parts.length > MAX_PARTS) {
    fail('$.parts', 'use 1 to ' + MAX_PARTS + ' parts');
  }
  let triangles = 0,
    otherTriangles = 0;
  const names = new Map();
  const specs = [];
  for (let i = 0; i < scene.parts.length; i++) {
    const path = '$.parts[' + i + ']';
    const spec = prepare(scene.parts[i], path, materials, level);
    const key = spec.name.normalize('NFC');
    if (names.has(key))
      fail(path + '.name', 'name "' + spec.name + '" already used in ' + names.get(key) + '.name');
    names.set(key, path);
    otherTriangles +=
      spec.shape === 'mesh' ? spec.count : prepare(scene.parts[i], path, materials, 1 - level).count;
    triangles += spec.count;
    if (triangles > MAX_TRIANGLES) fail(path, 'scene exceeds ' + MAX_TRIANGLES + ' triangles');
    specs.push(spec);
  }
  const bounds = { min: [Infinity, Infinity, Infinity], max: [-Infinity, -Infinity, -Infinity] };
  const parts = specs.map((spec) => build(spec, bounds));
  const hasLod = level === 0 ? otherTriangles < triangles : triangles < otherTriangles;
  return { name: scene.name, materials, parts, triangles, bounds, hasLod };
}

module.exports = { generate };
