'use strict';
const test = require('node:test');
const assert = require('node:assert/strict');
const { execFileSync } = require('node:child_process');
const fs = require('node:fs');
const path = require('node:path');

// The core and the firmware project in the current directory.
const dirs = [path.resolve(__dirname, '../../web/src'), path.resolve('web/src'), __dirname];
const files = dirs.filter((d) => fs.existsSync(d)).flatMap((d) =>
  fs.readdirSync(d).filter((f) => f.endsWith('.js')).map((f) => path.join(d, f)));

test('there are JS files to check', () => {
  assert.ok(files.some((f) => f.endsWith('core.js')));
});

for (const f of files) {
  test(`node --check ${path.basename(f)}`, () => {
    execFileSync(process.execPath, ['--check', f], { stdio: 'pipe' });
  });
}
