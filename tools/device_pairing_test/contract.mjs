// A host-only contract test. No external sockets, saved credentials or real email.
import { strict as assert } from 'node:assert';
import { spawn, spawnSync } from 'node:child_process';
import { generateKeyPairSync, randomBytes } from 'node:crypto';
import { once } from 'node:events';
import { join, resolve } from 'node:path';
import { pathToFileURL } from 'node:url';

const [program, work] = process.argv.slice(2);
const web = resolve(process.env.TT_WEB_ROOT);
const { accounts, Denied } = await import(pathToFileURL(join(web, 'server/accounts/service.mjs')));
const file = join(work, 'accounts.sqlite');
let verify;
const service = accounts({
  file, signingKey: generateKeyPairSync('ml-dsa-65').privateKey, encryptionKey: randomBytes(32),
  sendMail: async (_, kind, value) => { if (kind === 'verify') verify = value; },
});
const call = (name, args, session) => service.request(name, args, 'fixture', session);
const child = spawn(program, [], { stdio: ['ignore', 'ignore', 'inherit', 'pipe'], timeout: 15000 });
const closed = once(child, 'close');
const channel = child.stdio[3];
const input = channel[Symbol.asyncIterator]();
let data = '';
async function read(n) {
  while (data.length < n) {
    const { value, done } = await input.next();
    assert(!done, 'unexpected end of fixture');
    data += value.toString('latin1');
  }
  const field = data.slice(0, n);
  data = data.slice(n);
  return field;
}

try {
  const user = { email: 'handheld@example.invalid', password: randomBytes(20).toString('hex') };
  await call('register', user);
  await call('verify', { token: verify });
  const { session } = await call('login', user);
  const browser = await call('ticket', {}, session);
  assert(await read(1) === 'S');
  const offer = await call('pair/start', {});
  assert(offer.code.length === 10 && offer.device.length === 43 && offer.expiresIn === 300);
  channel.write(offer.code + offer.device);
  const code = await read(10);
  assert(code === offer.code);
  await assert.rejects(call('pair/redeem', { device: await read(43) }), Denied);
  await call('pair/approve', { code, confirm: true }, session);
  channel.write('P');
  const approved = await call('pair/redeem', { device: await read(43) });
  assert(approved.ticket.length === 43);
  channel.write(approved.ticket);
  const paired = await read(43);
  assert((await closed)[0] === 0 && data === '');
  await assert.rejects(call('pair/redeem', { device: offer.device }), Denied);

  // Match the browser and 3DS accounts in the same patched backend.
  const backend = join(web, 'tools/server/.deps/open-toontown');
  const result = spawnSync('python3', ['-I', '-B', '-c', `
import json, sys
sys.path.insert(0, sys.argv[1])
from otp.login.AccountTicket import redeem
first, second = json.load(sys.stdin)
owner = redeem(sys.argv[2], first)
assert owner and owner.startswith('account-')
assert redeem(sys.argv[2], second) == owner
assert redeem(sys.argv[2], second) is None
`, backend, file], { input: JSON.stringify([browser.ticket, paired]) });
  assert(result.status === 0, 'ticket mismatch or missing patched backend');
  console.log('PASS pending, browser approval, paired account match and single-use grants');
} finally {
  if (child.exitCode === null) child.kill();
  service.close();
}
