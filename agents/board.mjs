import {execFileSync, spawn} from 'node:child_process';
import {randomBytes, timingSafeEqual} from 'node:crypto';
import {once} from 'node:events';
import {readFileSync} from 'node:fs';
import {createServer} from 'node:https';
import {isIPv4} from 'node:net';
import {join} from 'node:path';
import {setTimeout as wait} from 'node:timers/promises';
import {local} from './local.mjs';

// Keep Miniflare and the writer on loopback. Only this read route is reachable on Wi-Fi.
export async function preview(app, host, port) {
  const key = join(app.dir, 'board.key'), pem = join(app.dir, 'board.pem');
  execFileSync('openssl', ['req','-x509','-newkey','ec','-pkeyopt','ec_paramgen_curve:prime256v1',
    '-nodes','-days','1','-subj','/CN='+host,'-addext','subjectAltName=IP:'+host+',DNS:'+host,
    '-keyout',key,'-out',pem], {stdio:'ignore'});
  const cert = readFileSync(pem,'utf8'), reader = randomBytes(32).toString('hex');
  const expected = Buffer.from('Bearer '+reader);
  const server = createServer({cert, key:readFileSync(key), minVersion:'TLSv1.2',
    handshakeTimeout:5000, requestTimeout:5000, maxHeaderSize:2048}, async (req,res) => {
    res.setHeader('cache-control','no-store');
    if (req.method !== 'GET' || req.url !== '/v1/state') return res.writeHead(404).end();
    const auth = Buffer.from(req.headers.authorization ?? '');
    if (auth.length !== expected.length || !timingSafeEqual(auth,expected))
      return res.writeHead(401).end();
    try {
      const body = JSON.stringify(await app.read());
      res.writeHead(200, {'content-type':'application/json'}).end(body);
    } catch { res.writeHead(503).end(); }
  });
  server.maxConnections = 4;
  server.listen(port,host);
  await once(server,'listening');
  return {server, packet:{host,reader,cert}};
}

async function usb(packet) {
  const child = spawn('python3',['../tools/board.py','agents'],{stdio:['pipe','inherit','inherit']});
  child.stdin.on('error', () => {});
  child.stdin.end(packet+'\n');
  if ((await once(child,'close'))[0] !== 0) throw Error('USB pairing failed');
}

if (import.meta.main) {
  const [, ,host, mode] = process.argv;
  if (!isIPv4(host) || !/^(10\.|172\.(1[6-9]|2\d|3[01])\.|192\.168\.)/.test(host)
      || (mode && !['--check','--demo'].includes(mode))) {
    console.error('Usage: node board.mjs <private Wi-Fi IPv4> [--check|--demo]');
    process.exit(1);
  }
  const app = await local();
  let server, pairing = false;
  // Miniflare can call process.exit directly on Ctrl-C. Exit callbacks must be synchronous.
  function clearPairing() {
    if (!pairing) return;
    pairing = false;
    try {
      execFileSync('python3',['../tools/board.py','agents'], {
        input:'CLEAR\n', stdio:['pipe','ignore','pipe'], timeout:45000
      });
      console.log('Board pairing cleared.');
    } catch {
      console.error('Could not confirm cleanup. Reboot the board to forget the pairing.');
      process.exitCode = 1;
    }
  }
  process.once('exit',clearPairing);
  try {
    await app.start();
    function event(session_id, hook_event_name) {
      execFileSync(process.execPath,['hook.mjs','codex',app.socket], {
        input:JSON.stringify({session_id,hook_event_name})
      });
    }
    if (mode) event('preview','UserPromptSubmit');
    if (mode === '--demo') {
      event('waiting','UserPromptSubmit');
      event('waiting','PermissionRequest');
      event('done','UserPromptSubmit');
      event('done','Stop');
    }
    const expected = mode === '--demo' ? 3 : mode ? 1 : 0;
    for (let i=0; ; ++i) {
      const snapshot = await app.read();
      if (snapshot.status === 'online' && snapshot.sessions.length === expected) break;
      if (i >= 20) throw Error('Local relay not ready');
      await wait(200);
    }
    const lan = await preview(app,host,8443);
    server = lan.server;
    pairing = true;
    await usb(JSON.stringify(lan.packet));
    if (mode !== '--check') {
      console.log('Private hook socket',app.socket);
      await new Promise(resolve => {
        process.once('SIGINT',resolve);
        process.once('SIGTERM',resolve);
      });
    }
  } finally {
    server?.close();
    server?.closeAllConnections();
    await app.close();
    clearPairing();
  }
}
