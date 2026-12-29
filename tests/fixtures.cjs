'use strict';
const { read } = require('../src/project.js');
const { readFileSync } = require('node:fs');
const path = require('node:path');

function fixtures() {
  return ['radio', 'robot', 'stool', 'star'].map((name) =>
    read(readFileSync(path.join(__dirname, '..', 'examples', name + '.json'), 'utf8'))
  );
}

module.exports = { fixtures };
