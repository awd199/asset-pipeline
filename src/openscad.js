'use strict';

// Use trusted sources only. OpenSCAD can read local files.
const fs = require('node:fs');
const os = require('node:os');
const path = require('node:path');
const { execFileSync } = require('node:child_process');

const { MAX_INPUT_BYTES } = require('./limits.js');
const defaultWindows = 'C:/Program Files/OpenSCAD/openscad.com';

function compileSCAD(scadPath, executable) {
  const input = path.resolve(scadPath);
  const source = fs.statSync(input, { throwIfNoEntry: false });
  if (!source?.isFile()) throw new Error('SCAD file not found: ' + input);
  if (source.size > MAX_INPUT_BYTES) throw new Error('SCAD file exceeds 16 MiB.');

  const binary =
    executable ||
    process.env.OPENSCAD ||
    (process.platform === 'win32' && fs.existsSync(defaultWindows) ? defaultWindows : 'openscad');
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'asset-scad-'));
  try {
    const output = path.join(directory, 'model.off');
    try {
      execFileSync(binary, ['--hardwarnings', '-o', output, input], {
        shell: false,
        windowsHide: true,
        timeout: 60_000,
        maxBuffer: MAX_INPUT_BYTES,
        encoding: 'utf8',
        stdio: ['ignore', 'pipe', 'pipe'],
      });
    } catch (error) {
      if (error.code === 'ENOENT') {
        throw new Error(
          'OpenSCAD not found. Install it or set OPENSCAD to the executable path.'
        );
      }
      if (error.code === 'ETIMEDOUT') throw new Error('OpenSCAD timed out after 60 seconds.');
      const detail = (error.stderr || error.stdout || error.message).trim().slice(0, 1200);
      throw new Error('OpenSCAD failed: ' + detail);
    }
    const file = fs.lstatSync(output, { throwIfNoEntry: false });
    if (!file?.isFile() || !file.size) throw new Error('OpenSCAD did not generate an OFF file.');
    if (file.size > MAX_INPUT_BYTES) throw new Error('Generated OFF file exceeds 16 MiB.');
    return fs.readFileSync(output, 'utf8');
  } finally {
    fs.rmSync(directory, { recursive: true, force: true, maxRetries: 3 });
  }
}

module.exports = { compileSCAD };
