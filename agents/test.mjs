import {test} from 'node:test';
import assert from 'node:assert/strict';
import {execFileSync} from 'node:child_process';
import {setTimeout as wait} from 'node:timers/promises';
import {exchange} from './companion.mjs';
import {local} from './local.mjs';
import {normalize} from './hook.mjs';
import {StateCoordinator} from './buddy/events.js';

test('question survives unrelated tools, child work and lease expiry are independent', () => {
  const c = new StateCoordinator();
  const event = (name, data = {}, now = 1) => {
    const {event,payload} = normalize('claude', {hook_event_name:name, session_id:'A', ...data});
    c.handle(event, payload, now);
  };
  event('PreToolUse', {tool_name:'AskUserQuestion'});
  event('PostToolUse', {tool_name:'Bash'});
  assert.equal(c.rows(1)[0].state,'attention');
  event('PostToolUse', {tool_name:'AskUserQuestion'});
  event('SubagentStart', {agent_id:'child'});
  event('Stop');
  assert.equal(c.rows(1)[0].state,'working');
  event('SubagentStop', {agent_id:'child'});
  assert.equal(c.rows(1)[0].state,'finished');
  event('UserPromptSubmit');
  assert.equal(c.rows(600001)[0].state,'disconnected');
  event('Interrupt');
  assert.deepEqual(c.rows(), []);
});

test('local HTTPS and D1 enforce role, schema, freshness and replay checks', async t => {
  const app = await local();
  t.after(app.close);
  const {send,reader,writer,db} = app;
  await assert.rejects(exchange(app.origin, undefined, 'test'), /self.signed|certificate/i);
  assert.equal((await app.read()).status, 'unknown');
  const body = {sent: Date.now(), sessions: []};
  assert.equal((await send(reader,body)).status,401);
  assert.equal((await send(writer)).status,401);
  assert.equal((await send('invalid')).status,401);
  assert.equal((await send(writer,{...body,prompt:'private'})).status,400);
  const row = {agent:'codex',id:'a'.repeat(16),state:'working'};
  for (const sessions of [[{...row,command:'test'}], [row,row], [{...row,id:'x'}]]) {
    assert.equal((await send(writer,{...body,sessions})).status,400);
  }
  assert.equal((await send(writer,{...body,sent:1})).status,400);
  assert.equal((await send(writer,{...body,padding:'x'.repeat(2100)})).status,413);
  assert.equal((await send(writer,body)).status,204);
  await wait(250);
  assert.equal((await send(writer,body)).status,409);
  assert.equal((await send(writer,{...body,sent:body.sent-1})).status,409);
  await db.prepare('UPDATE snapshots SET received=received-90000').run();
  assert.equal((await app.read()).status,'stale');
});

test('hook to HTTPS to D1 preserves concurrent sessions without raw data', async t => {
  const app = await local();
  t.after(app.close);
  await app.start();
  function hook(session_id, hook_event_name) {
    const input = JSON.stringify({session_id,hook_event_name,prompt:'canary',cwd:'/private',tool_input:{command:'private'}});
    assert.equal(execFileSync(process.execPath,['hook.mjs','codex',app.socket],{input}).length,0);
  }
  async function expect(states) {
    for (let i=0;i<30;i++) {
      const data = await app.read();
      if (data.status === 'online' && data.sessions.map(s=>s.state).join() === states) {
        assert.doesNotMatch(JSON.stringify(data), /canary|private|raw-session/);
        return data.sessions;
      }
      await wait(100);
    }
    assert.fail('Missing states ' + states);
  }
  hook('raw-session1','UserPromptSubmit');
  hook('raw-session2','UserPromptSubmit');
  hook('raw-session1','PermissionRequest');
  const before = await expect('attention,working');
  hook('raw-session2','Stop');
  hook('raw-session2','SessionEnd');
  const after = await expect('attention,finished');
  assert.deepEqual(before.map(r=>r.id),after.map(r=>r.id));
  hook('raw-session1','SessionEnd');
  await expect('finished');
});

test('completed turns expire, late attention takes priority in bounded display', () => {
  const c = new StateCoordinator();
  const first = {sessionId:'codex:first', clearAttention:true};
  c.handle('agentStop',first,1);
  c.handle('sessionEnd',first,2);
  assert.equal(c.rows(60_000)[0].state,'finished');
  assert.deepEqual(c.rows(60_001),[]);
  for (let i=0;i<20;i++) c.handle('userPromptSubmitted',{sessionId:'codex:'+i});
  c.handle('notification',first);
  assert.equal(c.rows().length,16);
  assert.equal(c.rows()[0].state,'attention');
});

test('missing companion and malformed input are silent and return no decisions', () => {
  for (const input of ['{', JSON.stringify({hook_event_name:'Stop',session_id:'abc'})]) {
    assert.equal(execFileSync(process.execPath,['hook.mjs','codex','./missing.sock'],{input}).length,0);
  }
});

test('board preview verifies TLS, limits access to authenticated reads', async t => {
  const {preview} = await import('./board.mjs');
  const app = await local();
  t.after(() => app.close());
  const {server,packet} = await preview(app,'127.0.0.1',0);
  t.after(() => { server.close(); server.closeAllConnections(); });
  const url = 'https://127.0.0.1:'+server.address().port;
  await assert.rejects(exchange(url,undefined,packet.reader));
  assert.equal((await exchange(url,packet.cert,app.writer)).status,401);
  assert.equal((await exchange(url,packet.cert,packet.reader,{})).status,404);
  const result = await exchange(url,packet.cert,packet.reader);
  assert.equal(result.status,200);
  assert.deepEqual(JSON.parse(result.text),{status:'unknown',sessions:[]});
});

test('authenticated reads and writes have independent edge limits', async t => {
  const app = await local(1);
  t.after(app.close);
  assert.equal((await app.send(app.writer)).status,401);
  assert.equal((await app.send(app.reader)).status,200);
  assert.equal((await app.send(app.reader)).status,429);
  assert.equal((await app.send(app.writer,{sent:Date.now(),sessions:[]})).status,204);
});

test('cloud provisioning keeps roles separate and never overwrites keys', async t => {
  const {mkdtempSync, mkdirSync, copyFileSync, readFileSync, statSync, rmSync} = await import('node:fs');
  const {tmpdir} = await import('node:os');
  const {join} = await import('node:path');
  const root = mkdtempSync(join(tmpdir(),'relay-'));
  t.after(() => rmSync(root,{recursive:true,force:true}));
  mkdirSync(join(root,'agents','buddy'),{recursive:true});
  for (const name of ['cloud.mjs','companion.mjs','buddy/events.js','wrangler.example.json'])
    copyFileSync(name,join(root,'agents',name));
  const run = (...args) => execFileSync(process.execPath,['agents/cloud.mjs',...args],{cwd:root,stdio:'pipe'});
  const init = () => run('init','00000000-0000-0000-0000-000000000001');
  assert.equal(init().length,0);
  assert.throws(init);
  assert.throws(() => run('bind','t-embed-agents.example.workers.dev.evil'));
  const host = 't-embed-agents.example.workers.dev';
  assert.equal(run('bind',host).length,0);
  function config(name) {
    const file = join(root,'private','c4',name+'.json');
    assert.equal(statSync(file).mode & 0o777,0o600);
    return JSON.parse(readFileSync(file,'utf8'));
  }
  const {READER,WRITER} = config('secrets');
  assert.notEqual(READER,WRITER);
  assert.deepEqual(config('reader'),{host,reader:READER});
  assert.deepEqual(config('writer'),{host,writer:WRITER});
});
