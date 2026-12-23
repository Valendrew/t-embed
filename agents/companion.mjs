import {seal} from './metadata.mjs';
import {createServer} from 'node:net';
import {request} from 'node:https';
import {StateCoordinator} from './buddy/events.js';

export function exchange(origin, ca, token, body, path) {
  const url = new URL(path ?? (body ? '/v1/state/agents' : '/v1/state'), origin);
  return new Promise((resolve, reject) => {
    const headers = {authorization: 'Bearer ' + token};
    if (body) headers['content-type'] = 'application/json';
    const req = request(url, {ca, headers, method: body ? 'PUT' : 'GET',
      signal: AbortSignal.timeout(4000)}, res => {
      let text = '';
      res.on('data', chunk => { text += chunk; });
      res.on('error', reject);
      res.on('end', () => resolve({status: res.statusCode, text}));
    });
    req.on('error', reject);
    req.end(body && JSON.stringify(body));
  });
}

export async function companion(path, publish, displayKey) {
  const coordinator = new StateCoordinator();
  const server = createServer(socket => {
    socket.setTimeout(1000, () => socket.destroy());
    socket.on('error', () => {});
    let text = '';
    socket.on('data', chunk => {
      text += chunk;
      if (text.length > 4096) socket.destroy();
    });
    socket.on('end', () => {
      try {
        const {event, payload} = JSON.parse(text);
        if (!/^(codex|claude):/.test(payload.sessionId)) return;
        coordinator.handle(event, payload);
      } catch { /* Drop malformed local events. */ }
    });
  });
  await new Promise((resolve, reject) => server.once('error', reject).listen(path, resolve));
  let last, success = 0, retryAt = 0, delay = 1000, busy = false;
  async function tick() {
    const now = Date.now();
    if (busy || now < retryAt) return;
    const sessions = coordinator.rows(now, !!displayKey);
    const key = JSON.stringify(sessions);
    if (key === last && now - success < 30_000) return;
    busy = true;
    try {
      const result = await publish({sent: now, sessions: displayKey
        ? sessions.map(({details,...row}) => seal(displayKey,row,details,now)) : sessions});
      if (result.status !== 204) throw Error();
      last = key;
      success = now;
      delay = 1000;
    } catch {
      console.error('Snapshot unavailable. Retrying.');
      retryAt = Date.now() + delay;
      delay = Math.min(30_000, delay * 2);
    } finally { busy = false; }
  }
  const timer = setInterval(tick, 300);
  return () => { clearInterval(timer); server.close(); };
}
