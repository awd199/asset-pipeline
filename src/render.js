'use strict';

const fs = require('node:fs');
const path = require('node:path');
const { execFileSync } = require('node:child_process');
const { vertexColors } = require('./glb.js');

// Local, native-endian arrays. Keep the order in sync with MeshReader.
function writeMesh(fd, model) {
  const write = data => fs.writeFileSync(fd, data);
  write('MESH3');
  write(new Uint32Array([model.triangles]));
  for (const part of model.parts) {
    const m = model.materials[part.material];
    write(new Uint32Array([part.positions.length / 3, part.indices.length / 3]));
    write(Buffer.from(m.color.slice(1), 'hex'));
    write(new Float32Array([m.metallic, m.roughness]));
    write(new Float64Array(part.positions));
    write(new Float32Array(part.normals));
    write(vertexColors(part, m));
    write(new Uint32Array(part.indices));
  }
}

function render(model, dest) {
  const name = process.platform === 'win32' ? 'preview.exe' : 'preview';
  const bin = path.join(__dirname, '..', 'bin', name);
  if (!fs.existsSync(bin)) throw Error('Build the preview renderer with npm run build.');
  const temp = fs.mkdtempSync(path.join(path.dirname(dest), 'render-'));
  const mesh = path.join(temp, 'scene.mesh');
  const png = path.join(temp, 'preview.png');
  try {
    const fd = fs.openSync(mesh, 'wx');
    try {
      writeMesh(fd, model);
    } finally {
      fs.closeSync(fd);
    }
    execFileSync(bin, [mesh, png, '900'], { windowsHide: true, timeout: 180000, stdio: 'inherit' });
    fs.copyFileSync(png, dest, fs.constants.COPYFILE_EXCL);
  } finally {
    fs.rmSync(temp, { recursive: true, force: true });
  }
}

module.exports = { render };
