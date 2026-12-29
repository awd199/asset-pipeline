'use strict';

const { test } = require('node:test');
const assert = require('node:assert/strict');
const GLB = require('../src/glb.js');

function read(bytes) {
  assert(ArrayBuffer.isView(bytes) && bytes.BYTES_PER_ELEMENT === 1);
  const file = Buffer.from(bytes);
  assert.equal(file.toString('ascii', 0, 4), 'glTF');
  assert.equal(file.readUInt32LE(4), 2);
  assert.equal(file.readUInt32LE(8), file.length);
  assert.equal(file.length % 4, 0);
  const bin = 20 + file.readUInt32LE(12);
  assert.equal(bin % 4, 0);
  assert.equal(file.toString('ascii', 16, 20), 'JSON');
  const text = file.toString('utf8', 20, bin);
  assert(/\} {0,3}$/.test(text));
  const doc = JSON.parse(text);
  assert.equal(doc.asset.version, '2.0');
  assert.equal(file.toString('ascii', bin + 4, bin + 8), 'BIN\0');
  const data = file.subarray(bin + 8);
  assert.equal(file.readUInt32LE(bin), data.length);
  assert.deepEqual(doc.buffers, [{ byteLength: data.length }]);
  let end = 0;
  for (const v of doc.bufferViews) {
    assert.equal(v.buffer, 0);
    assert.equal(v.byteOffset, Math.ceil(end / 4) * 4);
    assert(data.subarray(end, v.byteOffset).every((x) => x === 0));
    end = v.byteOffset + v.byteLength;
    assert(v.byteLength > 0 && end <= data.length);
  }
  assert(data.length - end <= 3 && data.subarray(end).every((x) => x === 0));
  const accessorData = doc.accessors.map((a) => {
    const v = doc.bufferViews[a.bufferView];
    const byteSize = { 5126: 4, 5125: 4, 5123: 2, 5121: 1 }[a.componentType];
    const width = { VEC3: 3, VEC4: 4, SCALAR: 1 }[a.type];
    assert.equal(v.target, width === 1 ? 34963 : 34962);
    assert.equal(a.byteOffset ?? 0, 0);
    assert.equal(v.byteLength, a.count * width * byteSize);
    const readNumber =
      a.componentType === 5126 ? (i) => data.readFloatLE(i) : (i) => data.readUIntLE(i, byteSize);
    return Array.from({ length: a.count * width }, (_, i) => readNumber(v.byteOffset + i * byteSize));
  });
  return { doc, accessorData };
}

const part = {
  name: 'Board',
  material: 'steel',
  positions: [1, -2, 3, 4.3, -2, 3, 1, 5, 3],
  normals: [0, 0, 1, 0, 0, 1, 0, 0, 2],
  indices: [0, 1, 2],
};
const materials = {
  steel: { color: '#800AFF', metallic: 0.9, roughness: 0.2, wear: 0.8 },
  black: { color: '#000000', metallic: 0, roughness: 1, wear: 0 },
};
const model = {
  name: 'Lamp 🪔',
  materials,
  parts: [
    part,
    { ...part, name: 'Base', material: 'black', positions: part.positions.map((v) => v - 5) },
    { ...part, name: 'Cover' },
  ],
  triangles: 3,
  bounds: { min: [-4, -7, -2], max: [4.3, 5, 3] },
};

test('GLB output is deterministic and leaves its input unchanged', () => {
  const original = JSON.stringify(model);
  const glb = GLB.exportGLB(model);
  assert(glb instanceof Uint8Array);
  assert.deepEqual(GLB.exportGLB(model), glb);
  assert.equal(JSON.stringify(model), original);
});

test('duplicate names are rejected', () => {
  assert.throws(() => GLB.exportGLB({ ...model, parts: [part, part] }), /Duplicate part name/);
});

test('scene structure is preserved and PBR colors are linear', () => {
  const { doc } = read(GLB.exportGLB(model));
  assert.deepEqual(doc.scenes[doc.scene], { name: model.name, nodes: [0, 1, 2] });
  assert.equal(doc.meshes.length, 3);
  assert.equal(doc.nodes.length, 3);
  assert.equal(doc.materials.length, 2);
  const pbr = doc.materials[0].pbrMetallicRoughness;
  assert(Math.abs(pbr.baseColorFactor[0] - 0.2158605001) < 1e-9);
  assert(Math.abs(pbr.baseColorFactor[1] - 10 / 255 / 12.92) < 1e-9);
  assert.deepEqual(pbr.baseColorFactor.slice(2), [1, 1]);
  assert.equal(pbr.metallicFactor, 0.9);
  assert.equal(pbr.roughnessFactor, 0.2);
  assert.deepEqual(doc.materials[1].pbrMetallicRoughness, {
    baseColorFactor: [0, 0, 0, 1],
    metallicFactor: 0,
    roughnessFactor: 1,
  });
});

test('part pivots, normals, vertex colors and indices survive export', () => {
  const { doc, accessorData } = read(GLB.exportGLB(model));
  model.parts.forEach((p, i) => {
    const node = doc.nodes[i],
      mesh = doc.meshes[node.mesh];
    assert.equal(node.name, p.name);
    assert.equal(mesh.name, p.name);
    const prim = mesh.primitives[0];
    assert.equal(prim.mode, 4);
    assert.equal(doc.materials[prim.material].name, p.material);
    const { POSITION, NORMAL, COLOR_0 } = prim.attributes;
    const pos = accessorData[POSITION];
    const acc = doc.accessors[POSITION];
    for (let j = 0; j < 3; j++) {
      const values = pos.filter((_, k) => k % 3 === j);
      assert.equal(Math.min(...values), acc.min[j]);
      assert.equal(Math.max(...values), acc.max[j]);
      assert(Math.abs(acc.min[j] + acc.max[j]) < 1e-6);
    }
    pos.forEach((v, k) => assert(Math.abs(v + node.translation[k % 3] - p.positions[k]) < 1e-6));
    assert.deepEqual(accessorData[NORMAL], [0, 0, 1, 0, 0, 1, 0, 0, 1]);
    assert.equal(doc.accessors[COLOR_0].normalized, true);
    assert.equal(doc.accessors[COLOR_0].type, 'VEC4');
    const rgba = accessorData[COLOR_0];
    const rgb = GLB.vertexColors(p, materials[p.material]);
    assert(rgb instanceof Uint8Array);
    assert.deepEqual(
      rgba.filter((_, j) => j % 4 !== 3),
      [...rgb]
    );
    assert.deepEqual(
      rgba.filter((_, j) => j % 4 === 3),
      [255, 255, 255]
    );
    assert.equal(
      rgb.some((x) => x < 255),
      i !== 1
    );
    assert.deepEqual(accessorData[prim.indices], p.indices);
    assert.equal(doc.accessors[prim.indices].componentType, 5123);
  });
});

test('coincident vertices have identical wear', () => {
  const duplicates = GLB.vertexColors({ positions: [...part.positions, ...part.positions] }, materials.steel);
  assert.deepEqual(duplicates.slice(0, 9), duplicates.slice(9));
});

function withPart(p) {
  return GLB.exportGLB({ name: 'Test', materials, parts: [p] });
}

test('indices switch to 32 bits at the primitive restart value', () => {
  for (const last of [65534, 65535, 65536]) {
    const positions = new Float32Array((last + 1) * 3);
    const normals = new Float32Array(positions.length);
    positions[3] = 1;
    positions[last * 3 + 1] = 1;
    for (let i = 2; i < normals.length; i += 3) normals[i] = 1;
    const indices = new Uint32Array([0, 1, last]);
    const res = read(withPart({ ...part, positions, normals, indices }));
    const k = res.doc.meshes[0].primitives[0].indices;
    assert.equal(res.doc.accessors[k].componentType, last === 65534 ? 5123 : 5125);
    assert.deepEqual(res.accessorData[k], [...indices]);
  }
});

test('invalid mesh data is rejected', () => {
  for (const error of [
    { material: 'missing' },
    { material: 'toString' },
    { name: '' },
    { positions: [] },
    { positions: [1, 2] },
    { positions: [NaN, ...part.positions.slice(1)] },
    { positions: [1e45, ...part.positions.slice(1)] },
    { normals: [] },
    { normals: Array(9).fill(0) },
    { normals: Array(9).fill(Infinity) },
    { indices: [] },
    { indices: [0, 1] },
    { indices: [0, 1, 3] },
    { indices: [0, 1, -1] },
    { indices: [0, 1, 1.5] },
    { indices: new Uint16Array(80001 * 3) },
  ])
    assert.throws(() => withPart({ ...part, ...error }), /GLB:/);
});

test('invalid material properties are rejected', () => {
  for (const error of [{ color: '#gfffff' }, { metallic: 1.1 }, { roughness: -1 }, { wear: NaN }]) {
    const invalid = { ...materials, steel: { ...materials.steel, ...error } };
    assert.throws(() => GLB.exportGLB({ ...model, materials: invalid }), /GLB:/);
  }
});

test('the part count and triangle budget apply to the whole model', () => {
  for (const parts of [[], Array(257).fill(part)]) {
    assert.throws(() => GLB.exportGLB({ ...model, parts }), /GLB:/);
  }
  const limit = Array.from({ length: 256 }, (_, i) => ({
    ...part,
    name: 'Part ' + i,
    indices: Array(i % 2 ? 313 : 312)
      .fill(part.indices)
      .flat(),
  }));
  const maxScene = { name: 'Limit', parts: limit, materials };
  assert.equal(read(GLB.exportGLB(maxScene)).doc.nodes.length, 256);
  limit[255].indices.push(0, 1, 2);
  assert.throws(() => GLB.exportGLB(maxScene), /80000 triangles/);
});
