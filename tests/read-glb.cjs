'use strict';

const assert = require('node:assert/strict');

module.exports = function readGLB(bytes) {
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
};
