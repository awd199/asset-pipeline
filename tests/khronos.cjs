'use strict';
const { validateBytes } = require('gltf-validator');
const { execFileSync } = require('node:child_process');
const fs = require('node:fs');
const path = require('node:path');
const os = require('node:os');

async function validate(file) {
  const { issues } = await validateBytes(fs.readFileSync(file), { maxIssues: 20 });
  console.log(file, issues.numErrors, 'errors,', issues.numWarnings, 'warnings');
  if (issues.numErrors || issues.numWarnings) {
    console.error(issues.messages);
    process.exitCode = 1;
  }
}

async function main() {
  const cli = path.resolve('bin', process.platform === 'win32' ? 'asset-pipeline.exe' : 'asset-pipeline');
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'asset-glb-'));
  try {
    for (const name of ['stool', 'radio', 'robot', 'star']) {
      const dir = path.join(tmp, name);
      execFileSync(cli, [`examples/${name}.json`, dir], { stdio: 'inherit' });
      await validate(path.join(dir, 'model.glb'));
      if (name !== 'star') await validate(path.join(dir, 'model-low.glb'));
    }
    for (const file of process.argv.slice(2)) await validate(file);
  } finally {
    fs.rmSync(tmp, { recursive: true, force: true });
  }
}
main().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
