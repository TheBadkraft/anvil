// v0.14.2-rc: run from a scratch project that has the packaged anvil.js installed (check-v0142.sh).
import { createRequire } from 'node:module';
import { readFileSync } from 'node:fs';
import vm from 'node:vm';

const require = createRequire(import.meta.url);
const pkg = './node_modules/anvil.js';
const sandbox = { window: {}, TextEncoder, TextDecoder, crypto: globalThis.crypto };
vm.runInNewContext(readFileSync(pkg + '/dist/anvil.global.js', 'utf8'), sandbox);
const builds = {
   require: require('anvil.js'),
   import: await import('anvil.js'),
   'dist/anvil.mjs': await import(pkg + '/dist/anvil.mjs'),
   'dist/anvil.global.js': sandbox.window.anvl,
};
let chain = '#!aml\na0 := { x := 1; };\n';
for (let i = 1; i < 4000; i++) chain += `a${i} : a${i - 1} := { y${i} := 1; };\n`;
let failed = 0;
for (const [name, mod] of Object.entries(builds)) {
   const a = mod.parse ? mod : mod.default;
   const check = (what, fn) => {
      let ok = false;
      try { ok = fn() === true; } catch (e) { what += ` (${e.message})`; }
      console.log(`${ok ? 'PASS' : 'FAIL'} v0142 ${name}: ${what}`);
      if (!ok) failed++;
   };
   check('refuseIncludes: 4207, and the reader is not called', () => {
      let reads = 0;
      a.setIo({ read: () => { reads++; return 'y := 2;'; } });
      const doc = a.parse('#!aml\ninclude "other.anvl";\nx := 1;\n', { refuseIncludes: true });
      return doc === null && a.lastError().code === 4207 && reads === 0;
   });
   check('getIo returns the installed reader, then null', () => {
      const io = { read: () => null };
      a.setIo(io); const same = a.getIo() === io;
      a.setIo(null); return same && a.getIo() === null;
   });
   check('257 nested arrays are 4023', () => a.parse(`#!aml\nx := ${'['.repeat(257)}1${']'.repeat(257)};\n`) === null && a.lastError().code === 4023);
   check('a chain of 4000 inheriting statements loads', () => a.parse(chain) !== null);
}
process.exit(failed ? 1 : 0);
