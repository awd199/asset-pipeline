'use strict';
const fs = require('node:fs');
const path = require('node:path');
const { execFileSync } = require('node:child_process');
const { vertexColors } = require('./glb.js');

function* lines(model) {
  yield 'MESH2 ' + model.triangles + '\n';
  for (const part of model.parts) {
    const m = model.materials[part.material];
    const rgb = m.color
      .slice(1)
      .match(/../g)
      .map((h) => parseInt(h, 16) / 255);
    const base = [...rgb, m.metallic, m.roughness];
    const colors = vertexColors(part, m);
    const { positions: p, normals: n, indices: t } = part;
    for (let k = 0; k < t.length; k += 3) {
      const line = [...base];
      for (let j = k; j < k + 3; j++) {
        const i = t[j] * 3;
        line.push(p[i], p[i + 1], p[i + 2], n[i], n[i + 1], n[i + 2], colors[i] / 255);
      }
      yield line.join(' ') + '\n';
    }
  }
}
function render(model, dest) {
  const bin = path.join(__dirname, '..', 'bin', 'preview.exe');
  if (!fs.existsSync(bin)) throw Error('Build the preview renderer first. See the Windows instructions in README.md.');
  const temp = fs.mkdtempSync(path.join(path.dirname(dest), 'render-'));
  const mesh = path.join(temp, 'scene.mesh');
  try {
    const fd = fs.openSync(mesh, 'wx');
    try {
      let buf = '';
      for (const l of lines(model)) {
        buf += l;
        if (buf.length > 65536) {
          fs.writeFileSync(fd, buf);
          buf = '';
        }
      }
      if (buf) fs.writeFileSync(fd, buf);
    } finally {
      fs.closeSync(fd);
    }
    const png = path.join(temp, 'image.png');
    execFileSync(bin, [mesh, png, '900'], { windowsHide: true, timeout: 180000, stdio: 'inherit' });
    fs.copyFileSync(png, dest, fs.constants.COPYFILE_EXCL);
  } finally {
    fs.rmSync(temp, { recursive: true, force: true });
  }
}
module.exports = { render };
