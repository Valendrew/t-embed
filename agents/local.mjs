import {Miniflare, convertV4MiniflareOptions} from 'miniflare';
import {mkdtempSync, readFileSync, rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import {join} from 'node:path';
import {execFileSync} from 'node:child_process';
import {randomBytes} from 'node:crypto';
import {companion, exchange} from './companion.mjs';

export async function local(limit = 120) {
  const dir = mkdtempSync(join(tmpdir(), 'agents-'));
  const socket = join(dir, 'events.sock');
  const key = join(dir, 'key.pem'), cert = join(dir, 'cert.pem');
  const reader = randomBytes(32).toString('hex'), writer = randomBytes(32).toString('hex');
  const pc = randomBytes(32).toString('hex'), pi = randomBytes(32).toString('hex');
  let mf, stop;
  const cleanup = () => rmSync(dir, {recursive:true, force:true});
  process.once('exit', cleanup);
  async function close() {
    stop?.();
    await mf?.dispose();
    cleanup();
    process.off('exit', cleanup);
  }
  try {
    execFileSync('openssl', ['req','-x509','-newkey','rsa:2048','-nodes','-days','1',
      '-subj','/CN=localhost','-addext','subjectAltName=IP:127.0.0.1',
      '-keyout',key,'-out',cert], {stdio:'ignore'});
    const ca = readFileSync(cert, 'utf8');
    mf = new Miniflare(convertV4MiniflareOptions({
      host: '127.0.0.1', https: true, httpsKey: readFileSync(key,'utf8'), httpsCert: ca,
      workers: [{name:'relay', modules: true, scriptPath: 'worker.js', compatibilityDate: '2026-05-01',
        ratelimits: {LIMIT:{namespace_id:'721345', simple:{limit,period:60}}},
        d1Databases: ['DB'], bindings: {READER: reader, WRITER: writer, PC_WRITER: pc, PI_WRITER: pi}}]
    }));
    const origin = await mf.ready;
    const db = await mf.getD1Database('DB');
    await db.prepare(readFileSync('schema.sql','utf8')).run();
    await db.prepare(readFileSync('systems.sql','utf8')).run();
    const send = (token, body, path) => exchange(origin, ca, token, body, path);
    const read = async () => JSON.parse((await send(reader)).text);
    const start = async key => { stop = await companion(socket, body => send(writer, body), key); };
    return {pc, pi, start, close, read, send, reader, writer, db, socket, dir, origin};
  } catch (error) {
    await close();
    throw error;
  }
}

if (import.meta.main) {
  const app = await local();
  await app.start();
  console.log('Private hook socket', app.socket);
  let previous;
  const timer = setInterval(async () => {
    const {status, sessions} = await app.read().catch(() => ({status: 'unreachable'}));
    const view = JSON.stringify({status, sessions});
    if (previous !== view) console.log(view);
    previous = view;
  }, 500);
  for (const signal of ['SIGINT','SIGTERM']) process.once(signal, async () => {
    clearInterval(timer);
    await app.close();
  });
}
