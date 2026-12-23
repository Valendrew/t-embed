import {createCipheriv, randomBytes} from 'node:crypto';
import {existsSync, readFileSync, statSync} from 'node:fs';
import {homedir, tmpdir} from 'node:os';
import {basename, dirname, isAbsolute, join, normalize} from 'node:path';

// Only the name index. A thread preview or its first message is not a title.
let stamp, names = new Map();
export function codexTitle(id, home = process.env.CODEX_HOME || join(homedir(),'.codex')) {
  const path = join(home,'session_index.jsonl');
  try {
    const {mtimeMs,size} = statSync(path);
    if (size > 8*1024*1024) return;
    const version = path+':'+mtimeMs+':'+size;
    if (version !== stamp) {
      const next = new Map();
      for (const line of readFileSync(path,'utf8').split('\n')) {
        try {
          const {id,thread_name} = JSON.parse(line);
          next.set(id,thread_name);
        } catch { /* An append may still be in progress. */ }
      }
      names = next;
      stamp = version;
    }
    return names.get(id);
  } catch { return; }
}

function clean(value,limit) {
  if (typeof value !== 'string') return '';
  const text = value.slice(0,512).replace(/[\p{Cc}\p{Cf}\s]+/gu,' ').trim();
  let result = '';
  for (const c of text) {
    if (Buffer.byteLength(result+c)>limit) break;
    result+=c;
  }
  return result;
}

export function project(cwd) {
  if (typeof cwd !== 'string' || !isAbsolute(cwd)) return '';
  const folder = normalize(cwd);
  for (let dir=folder; dir!==dirname(dir) && dir!==homedir(); dir=dirname(dir)) {
    if (existsSync(join(dir,'.git'))) return clean(basename(dir),40);
  }
  if (folder===homedir() || folder===tmpdir() || folder.startsWith(tmpdir()+'/')) return '';
  return clean(basename(folder),40);
}

// The only wire representation of descriptive fields. Bind each box to its public row.
export function seal(key, row, details, now) {
  const {id,agent,state} = row;
  const title = agent==='codex' ? codexTitle(details.sessionId.slice(6)) : details.title;
  const seconds = Math.max(0,Math.floor(((details.ended ?? now)-details.started)/1000));
  const name = clean(title,96) || (agent==='codex' ? 'Codex ' : 'Claude ') + details.number;
  const plain = [name,clean(details.project,40),clean(details.model,32),seconds].join('\n');
  const nonce = randomBytes(12);
  const cipher = createCipheriv('aes-256-gcm',key,nonce);
  cipher.setAAD(Buffer.from([id,agent,state].join(':')));
  const box = Buffer.concat([nonce,cipher.update(plain,'utf8'),cipher.final(),cipher.getAuthTag()]);
  return {id,agent,state,box:box.toString('base64')};
}
