'use strict';
const { validateBytes, version } = require('gltf-validator');
const { fixtures } = require('./fixtures.cjs');
const { generate } = require('../src/geometry.js');
const { exportGLB } = require('../src/glb.js');
const fs = require('node:fs');
async function validate(name, data) {
  const r = await validateBytes(data, { maxIssues: 20 });
  console.log(
    name,
    '·',
    r.issues.numErrors,
    'errors,',
    r.issues.numWarnings,
    'warnings,',
    r.issues.numInfos,
    'notes'
  );
  if (r.issues.numErrors || r.issues.numWarnings) {
    console.log(r.issues.messages.slice(0, 3));
    process.exitCode = 1;
  }
}
async function main() {
  console.log('glTF Validator', version());
  for (const scene of fixtures()) {
    const full = generate(scene);
    await validate(scene.name + ' LOD0', exportGLB(full));
    if (full.hasLod) await validate(scene.name + ' LOD1', exportGLB(generate(scene, 1), 1));
  }
  for (const f of process.argv.slice(2)) await validate(f, fs.readFileSync(f));
}
main().catch((e) => {
  console.error(e);
  process.exitCode = 1;
});
