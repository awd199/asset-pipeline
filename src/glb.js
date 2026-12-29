'use strict';

const { MAX_PARTS, MAX_TRIANGLES } = require('./limits.js');
const { faceNormal } = require('./geometry.js');

const FLOAT = 5126,
  UBYTE = 5121,
  USHORT = 5123,
  UINT = 5125;
const VERTICES = 34962,
  INDICES = 34963;
const align4 = (n) => Math.ceil(n / 4) * 4;

function check(condition, message) {
  if (!condition) throw new TypeError('GLB: ' + message);
}

function isArrayLike(a) {
  return Array.isArray(a) || (ArrayBuffer.isView(a) && typeof a.length === 'number');
}

function factor(x, field) {
  check(Number.isFinite(x) && x >= 0 && x <= 1, field + ' outside the range 0 to 1.');
  return x;
}

function linear(hex) {
  const s = parseInt(hex, 16) / 255;
  return s <= 0.04045 ? s / 12.92 : ((s + 0.055) / 1.055) ** 2.4;
}

function pbrMaterial(name, m) {
  check(
    name.trim() && m && typeof m.color === 'string' && /^#[0-9a-f]{6}$/i.test(m.color),
    'Missing material or invalid color for ' + name + '.'
  );
  const rgb = m.color.slice(1).match(/../g).map(linear);
  return {
    name,
    pbrMetallicRoughness: {
      baseColorFactor: [...rgb, 1],
      metallicFactor: factor(m.metallic, name + '.metallic'),
      roughnessFactor: factor(m.roughness, name + '.roughness'),
    },
  };
}

function readPositions(part) {
  const p = part && part.positions;
  check(isArrayLike(p) && p.length > 0 && p.length % 3 === 0, 'Invalid XYZ positions.');
  return p;
}

// Coincident vertices share the same linear color, including split normals
// along edges. Apply colors before shifting the pivot.
function vertexColors(part, material) {
  const p = readPositions(part);
  const wear = factor(material && material.wear, 'wear');
  const rgb = new Uint8Array(p.length);
  if (!wear) return rgb.fill(255);
  for (let i = 0; i < p.length; i += 3) {
    let h =
      Math.imul(Math.round(p[i] * 10000), 73856093) ^
      Math.imul(Math.round(p[i + 1] * 10000), 19349663) ^
      Math.imul(Math.round(p[i + 2] * 10000), 83492791);
    h = Math.imul(h ^ (h >>> 16), 0x45d9f3b);
    const shade = (h >>> 29) / 7;
    const value = 255 - Math.round(72 * wear * shade);
    rgb[i] = rgb[i + 1] = rgb[i + 2] = value;
  }
  return rgb;
}

function pack(doc, chunks) {
  const json = new TextEncoder().encode(JSON.stringify(doc));
  const jsonEnd = 20 + align4(json.length);
  const byteSize = jsonEnd + 8 + doc.buffers[0].byteLength;
  check(byteSize <= 0xffffffff, 'File exceeds 4 GiB.');
  const file = new Uint8Array(byteSize);
  const header = new DataView(file.buffer);
  header.setUint32(0, 0x46546c67, true); // glTF
  header.setUint32(4, 2, true);
  header.setUint32(8, byteSize, true);
  header.setUint32(12, jsonEnd - 20, true);
  header.setUint32(16, 0x4e4f534a, true); // JSON
  file.set(json, 20);
  file.fill(0x20, 20 + json.length, jsonEnd);
  header.setUint32(jsonEnd, doc.buffers[0].byteLength, true);
  header.setUint32(jsonEnd + 4, 0x004e4942, true); // BIN
  chunks.forEach((chunk, i) => {
    file.set(new Uint8Array(chunk.buffer), jsonEnd + 8 + doc.bufferViews[i].byteOffset);
  });
  return file;
}

// Compare geometric normals, not shading normals. A fixed area threshold
// would discard small triangles that are still representable at their pivot.
function checkFaces({ name, positions, indices }, packed, level) {
  const original = i => positions[i];
  const stored = i => packed.getFloat32(4 * i, true);
  for (let i = 0; i < indices.length; i += 3) {
    const [x, y, z] = faceNormal(original, indices, i);
    const [u, v, w] = faceNormal(stored, indices, i);
    if (x * u + y * v + z * w > 0) continue;
    const where = 'LOD ' + level + ', part "' + name + '", triangle ' + (i / 3 + 1);
    if (!x && !y && !z) throw new TypeError('GLB: ' + where + ' is degenerate before export.');
    const issue = !u && !v && !w ? ' collapses' : ' changes orientation';
    throw new TypeError('GLB: ' + where + issue +
      ' in float32. Split the part, increase small details or reduce subdivisions.');
  }
}

function exportGLB(model, level = 0) {
  check(model && typeof model.name === 'string' && model.name.trim(), 'Missing model name.');
  const { parts, materials } = model;
  check(
    Array.isArray(parts) && parts.length > 0 && parts.length <= MAX_PARTS,
    'Expected 1 to ' + MAX_PARTS + ' parts.'
  );
  check(
    materials && typeof materials === 'object' && !Array.isArray(materials),
    'Invalid materials.'
  );
  const scene = { name: model.name, nodes: [] };
  const doc = {
    asset: { version: '2.0', generator: 'asset-pipeline' },
    scene: 0,
    scenes: [scene],
    nodes: [],
    meshes: [],
    materials: [],
    buffers: [{ byteLength: 0 }],
    bufferViews: [],
    accessors: [],
  };
  const chunks = [],
    used = new Map(),
    names = new Set();
  let triangles = 0;

  function addAccessor(chunk, target, componentType, type, count, fields = {}) {
    const byteOffset = doc.buffers[0].byteLength;
    const bufferView = chunks.push(chunk) - 1;
    doc.bufferViews.push({ buffer: 0, byteOffset, byteLength: chunk.byteLength, target });
    doc.buffers[0].byteLength = byteOffset + align4(chunk.byteLength);
    return doc.accessors.push({ bufferView, componentType, type, count, ...fields }) - 1;
  }

  for (const part of parts) {
    const p = readPositions(part);
    const { name, material, normals, indices } = part;
    check(typeof name === 'string' && name.trim(), 'Missing part name.');
    const key = name.normalize('NFC');
    check(!names.has(key), 'Duplicate part name: ' + name);
    names.add(key);
    check(
      typeof material === 'string' && Object.prototype.hasOwnProperty.call(materials, material),
      'Unknown material in ' + name + '.'
    );
    const m = materials[material];
    if (!used.has(material)) used.set(material, doc.materials.push(pbrMaterial(material, m)) - 1);
    check(isArrayLike(normals) && normals.length === p.length, 'Normal count mismatch in ' + name + '.');
    check(
      isArrayLike(indices) && indices.length > 0 && indices.length % 3 === 0,
      'Invalid triangles in ' + name + '.'
    );
    triangles += indices.length / 3;
    check(triangles <= MAX_TRIANGLES, 'Mesh exceeds ' + MAX_TRIANGLES + ' triangles.');

    const n = p.length / 3;
    let minIndex = Infinity,
      maxIndex = -1;
    for (const index of indices) {
      check(
        Number.isInteger(index) && index >= 0 && index < n,
        'Invalid index in ' + name + '.'
      );
      minIndex = Math.min(minIndex, index);
      maxIndex = Math.max(maxIndex, index);
    }
    // glTF reserves 0xffff for primitive restart.
    const useShort = maxIndex < 65535;
    const ib = new DataView(new ArrayBuffer(indices.length * (useShort ? 2 : 4)));
    for (let i = 0; i < indices.length; i++) {
      if (useShort) ib.setUint16(i * 2, indices[i], true);
      else ib.setUint32(i * 4, indices[i], true);
    }

    const min = [Infinity, Infinity, Infinity],
      max = [-Infinity, -Infinity, -Infinity];
    for (let i = 0; i < p.length; i++) {
      check(
        Number.isFinite(p[i]) && Number.isFinite(Math.fround(p[i])),
        'Invalid position in ' + name + '.'
      );
      const axis = i % 3;
      min[axis] = Math.min(min[axis], p[i]);
      max[axis] = Math.max(max[axis], p[i]);
    }
    const translation = min.map((v, j) => (v + max[j]) / 2);
    min.fill(Infinity);
    max.fill(-Infinity);
    const pb = new DataView(new ArrayBuffer(p.length * 4));
    const nb = new DataView(new ArrayBuffer(p.length * 4));
    const cb = new DataView(new ArrayBuffer(n * 4));
    const rgb = vertexColors(part, m);
    for (let i = 0; i < p.length; i += 3) {
      const x = normals[i],
        y = normals[i + 1],
        z = normals[i + 2];
      const length = Math.sqrt(x * x + y * y + z * z);
      check(
        Number.isFinite(x) &&
          Number.isFinite(y) &&
          Number.isFinite(z) &&
          length > 0 &&
          Number.isFinite(length),
        'Invalid normal in ' + name + '.'
      );
      const pixel = (i / 3) * 4;
      for (let j = 0; j < 3; j++) {
        const v = Math.fround(p[i + j] - translation[j]);
        pb.setFloat32((i + j) * 4, v, true);
        min[j] = Math.min(min[j], v);
        max[j] = Math.max(max[j], v);
        nb.setFloat32((i + j) * 4, normals[i + j] / length, true);
        cb.setUint8(pixel + j, rgb[i + j]);
      }
      cb.setUint8(pixel + 3, 255);
    }
    checkFaces(part, pb, level);
    const attributes = {
      POSITION: addAccessor(pb, VERTICES, FLOAT, 'VEC3', n, { min, max }),
      NORMAL: addAccessor(nb, VERTICES, FLOAT, 'VEC3', n),
      COLOR_0: addAccessor(cb, VERTICES, UBYTE, 'VEC4', n, { normalized: true }),
    };
    const primitive = {
      attributes,
      material: used.get(material),
      mode: 4,
      indices: addAccessor(ib, INDICES, useShort ? USHORT : UINT, 'SCALAR', indices.length, {
        min: [minIndex],
        max: [maxIndex],
      }),
    };
    const mesh = doc.meshes.push({ name, primitives: [primitive] }) - 1;
    scene.nodes.push(doc.nodes.push({ name, mesh, translation }) - 1);
  }
  return pack(doc, chunks);
}

module.exports = { exportGLB, vertexColors };
