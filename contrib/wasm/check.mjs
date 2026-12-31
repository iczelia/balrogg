//  Copyright (C) 2026-2027 Kamila Szewczyk
//
//  This program is free software; you can redistribute it and/or modify
//  it under the terms of the GNU General Public License as published by
//  the Free Software Foundation, version 3.
//
//  This program is distributed in the hope that it will be useful,
//  but WITHOUT ANY WARRANTY; without even the implied warranty of
//  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
//  GNU General Public License for more details.
//
//  You should have received a copy of the GNU General Public License
//  along with this program. If not, see <http://www.gnu.org/licenses/>.

//  Round-trip every file in DATA through the library module at LEVEL and,
//  given ARCHIVES, compare each archive with ARCHIVES/LEVEL-NAME.blr.
//
//    node contrib/wasm/check.mjs libbalrogg.wasm DATA [ARCHIVES [LEVEL]]

import { readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import { load, KIND } from './balrogg.mjs';

const [lib, data, ref, level = '1'] = process.argv.slice(2);
if (!data) {
  console.error('usage: check.mjs LIB.wasm DATA [ARCHIVES [LEVEL]]');
  process.exit(2);
}
const blr = await load(new Response(readFileSync(lib),
                                   { headers: { 'Content-Type': 'application/wasm' } }));
let n = 0, bad = 0;
const fail = (f, why) => { console.error(`FAIL ${f}: ${why}`);  bad++; };
try {
  blr.decode(new TextEncoder().encode('not an archive'));
  fail('junk', 'is accepted');
} catch (e) {
  if (!e.code) fail('junk', e.message);
}
for (const f of readdirSync(data).sort()) {
  const b = readFileSync(join(data, f));
  let a, d;
  n++;
  try { a = blr.encode(b, { level: +level }); } catch (e) { fail(f, e.message);  continue; }
  if (blr.detect(a) !== KIND.ARCHIVE) fail(f, 'the archive is not detected');
  try { d = blr.decode(a); } catch (e) { fail(f, e.message);  continue; }
  if (Buffer.compare(Buffer.from(d), b)) fail(f, 'does not round-trip');
  if (ref && Buffer.compare(Buffer.from(a), readFileSync(join(ref, `${level}-${f}.blr`))))
    fail(f, 'the archive differs from the command line');
}
console.log(`check.mjs: balrogg ${blr.version()}, ${n} files, ${bad} failed`);
process.exit(bad ? 1 : 0);
