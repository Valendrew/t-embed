// Host identity comes from the authenticated route, never the payload.
const bounds = {cpu:100, ram:100, temp:150, freeMiB:1e9, up:1e9,
  rxKiB:1e9, txKiB:1e9, shutdown:1};

function validMetrics(host, data) {
  const limits = host === 'pc' ? {...bounds, battery:100, charging:1}
                               : {...bounds, power:0xfffff, bot:3};
  return data && Object.keys(data).length === Object.keys(limits).length &&
    Object.entries(limits).every(([k,max]) => Number.isInteger(data[k]) &&
      data[k] >= (k === 'shutdown' ? 0 : -1) && data[k] <= max);
}

const reply = (status, data) => new Response(data && JSON.stringify(data), {
  status, headers: {'cache-control': 'no-store', 'content-type': 'application/json'}
});

function valid(row) {
  return row && (Object.keys(row).sort().join() === 'agent,id,state' ||
      (Object.keys(row).sort().join() === 'agent,box,id,state' && typeof row.box === 'string'
       && row.box.length <= 280 && row.box.length % 4 === 0 && /^[A-Za-z0-9+/]{40,280}={0,2}$/.test(row.box)))
    && typeof row.id === 'string' && /^[a-f0-9]{16}$/.test(row.id)
    && ['codex', 'claude'].includes(row.agent)
    && ['working', 'attention', 'finished', 'disconnected'].includes(row.state);
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.protocol !== 'https:' || url.search) return reply(400);
    const read = request.method === 'GET' && url.pathname === '/v1/state';
    const write = request.method === 'PUT' && url.pathname === '/v1/state/agents';
    const systems = request.method === 'GET' && url.pathname === '/v1/systems';
    const host = request.method === 'PUT' && /^\/v1\/systems\/(pc|pi)$/.exec(url.pathname)?.[1];
    if (!systems && !host && !read && !write) return reply(404);

    const key = read || systems ? env.READER : host === 'pc' ? env.PC_WRITER :
      host === 'pi' ? env.PI_WRITER : env.WRITER;
    const roles = [env.READER, env.WRITER, env.PC_WRITER, env.PI_WRITER].filter(Boolean);
    if (new Set(roles).size !== roles.length) return reply(503);
    if (env.READER === env.WRITER || !/^[a-f0-9]{64}$/.test(key)) return reply(503);
    const encoder = new TextEncoder();
    const actual = encoder.encode(request.headers.get('authorization') ?? '');
    const expected = encoder.encode('Bearer ' + key);
    if (actual.length !== expected.length || !crypto.subtle.timingSafeEqual(actual, expected))
      return reply(401);

    // Limit authenticated requests before touching D1. Never use a secret as a bucket key.
    if (!(await env.LIMIT.limit({key: host || (read || systems ? 'display' : 'companion')})).success)
      return reply(429);
    const now = Date.now();
    if (systems) {
      const {results} = await env.DB.prepare('SELECT host,received,metrics FROM systems').all();
      const data = {};
      for (const row of results)
        data[row.host] = {...JSON.parse(row.metrics), age:Math.max(0, Math.floor((now-row.received)/1000))};
      return reply(200,data);
    }
    if (read) {
      const row = await env.DB.prepare("SELECT received, sessions FROM snapshots WHERE source='agents'").first();
      if (!row) return reply(200, {status: 'unknown', sessions: []});
      const ageMs = Math.max(0, now - row.received);
      return reply(200, {ageMs, status: ageMs >= 90_000 ? 'stale' : 'online',
                         sessions: JSON.parse(row.sessions)});
    }

    if (request.headers.get('content-type') !== 'application/json') return reply(415);
    const length = Number(request.headers.get('content-length'));
    if (!length || length > 6144 || request.headers.has('content-encoding')) return reply(413);
    const body = await request.json().catch(() => null);
    if (host) {
      if (!body || Object.keys(body).sort().join() !== 'metrics,sent' ||
          !Number.isSafeInteger(body.sent) || Math.abs(now-body.sent)>30000 ||
          !validMetrics(host, body.metrics)) return reply(400);
      const result = await env.DB.prepare(`INSERT INTO systems VALUES (?, ?, ?, ?)
        ON CONFLICT(host) DO UPDATE SET sent=excluded.sent,received=excluded.received,
          metrics=excluded.metrics WHERE excluded.sent > systems.sent
          AND excluded.received >= systems.received + 1000`)
        .bind(host,body.sent,now,JSON.stringify(body.metrics)).run();
      return reply(result.meta.changes ? 204 : 409);
    }
    if (!body || Object.keys(body).sort().join() !== 'sent,sessions'
        || !Number.isSafeInteger(body.sent) || Math.abs(now - body.sent) > 30_000
        || !Array.isArray(body.sessions) || body.sessions.length > 16
        || !body.sessions.every(valid)
        || new Set(body.sessions.map(row => row.id)).size !== body.sessions.length) return reply(400);

    // Check ordering and rate in the same statement as the update.
    const result = await env.DB.prepare(`
      INSERT INTO snapshots VALUES ('agents', ?, ?, ?)
      ON CONFLICT(source) DO UPDATE SET sent=excluded.sent, received=excluded.received,
        sessions=excluded.sessions
      WHERE excluded.sent > snapshots.sent AND excluded.received >= snapshots.received + 200
    `).bind(body.sent, now, JSON.stringify(body.sessions)).run();
    return reply(result.meta.changes ? 204 : 409);
  }
};
