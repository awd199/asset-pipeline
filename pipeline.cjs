#!/usr/bin/env node
'use strict';

const fs = require('node:fs');
const path = require('node:path');
const project = require('./src/project.js');
const { generate } = require('./src/geometry.js');
const { exportGLB } = require('./src/glb.js');
const { compileSCAD } = require('./src/openscad.js');
const { render } = require('./src/render.js');
const { MAX_INPUT_BYTES } = require('./src/limits.js');

const usage = 'Usage: node pipeline.cjs <input> <output> [--png]';

function readSource(file) {
  const extension = path.extname(file).toLowerCase();
  if (!['.json', '.scad', '.off'].includes(extension)) throw Error('Expected a JSON, OFF or SCAD file.');
  if (extension === '.scad') return { off: compileSCAD(file) };

  const info = fs.statSync(file);
  if (!info.isFile() || info.size > MAX_INPUT_BYTES) throw Error('Input must be a file of up to 16 MiB.');
  const text = fs.readFileSync(file, 'utf8');
  return extension === '.off' ? { off: text } : { scene: project.read(text) };
}

function writeMesh(directory, mesh, level) {
  const file = level === 0 ? 'model.glb' : 'model-low.glb';
  fs.writeFileSync(path.join(directory, file), exportGLB(mesh, level), { flag: 'wx' });
  const { min, max } = mesh.bounds;
  return {
    level,
    file,
    triangles: mesh.triangles,
    vertices: mesh.parts.reduce((n, p) => n + p.positions.length / 3, 0),
    dimensions: max.map((x, i) => x - min[i]),
  };
}

function run(args) {
  if (!args.length || (args.length === 1 && ['-h', '--help'].includes(args[0]))) {
    console.log(usage);
    console.log('  <input>   JSON project, OFF mesh or SCAD model (requires OpenSCAD for SCAD).');
    console.log('  <output>  New directory for model.glb, optional model-low.glb, project.json and manifest.json.');
    console.log('  --png     Render preview.png at 900 × 900 pixels using the native renderer.');
    return;
  }
  const [input, output, option] = args;
  if (!output || output.startsWith('--') || args.length > 3 || (option !== undefined && option !== '--png')) {
    throw Error(usage);
  }
  const destination = path.resolve(output);
  if (fs.existsSync(destination)) throw Error('Output directory already exists. Choose a new path.');

  const { off, scene } = readSource(input);
  const model = off === undefined ? scene : project.fromOFF(off, project.nameFromFile(input));
  const mesh = generate(model);
  const parent = path.dirname(destination);
  fs.mkdirSync(parent, { recursive: true });
  const staging = fs.mkdtempSync(path.join(parent, '.asset-'));
  try {
    const save = (name, data) => fs.writeFileSync(path.join(staging, name), data, { flag: 'wx' });
    if (off !== undefined) save('source.off', off);
    save('project.json', project.serialize(model));
    const lods = [writeMesh(staging, mesh, 0)];
    if (mesh.hasLod) lods.push(writeMesh(staging, generate(model, 1), 1));
    const manifest = {
      name: model.name,
      parts: mesh.parts.length,
      materials: new Set(mesh.parts.map((part) => part.material)).size,
      lods,
    };
    save('manifest.json', JSON.stringify(manifest, null, 2) + '\n');
    if (option) render(mesh, path.join(staging, 'preview.png'));
    fs.renameSync(staging, destination);
    console.log(model.name, '·', lods.map((lod) => lod.triangles).join(' / '), 'triangles ·', output);
  } catch (error) {
    fs.rmSync(staging, { recursive: true, force: true });
    throw error;
  }
}

if (require.main === module) {
  try {
    run(process.argv.slice(2));
  } catch (error) {
    console.error(error.message);
    process.exitCode = 1;
  }
}
module.exports = { run };
