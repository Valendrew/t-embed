import {execFileSync} from 'node:child_process';
import {randomBytes} from 'node:crypto';
import {mkdirSync, readFileSync, statSync, writeFileSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {join} from 'node:path';
import {companion, exchange} from './companion.mjs';

const dir = fileURLToPath(new URL('../.scratch/c4/',import.meta.url));
const file = name => join(dir,name);
const save = (name, data) => writeFileSync(file(name),JSON.stringify(data),{mode:0o600,flag:'wx'});
function read(name) {
  if (statSync(file(name)).mode & 0o077) throw Error('Require private files (mode 600)');
  return JSON.parse(readFileSync(file(name),'utf8'));
}
function validHost(host) {
  return typeof host === 'string' && /^t-embed-agents\.[a-z0-9-]{1,63}\.workers\.dev$/.test(host);
}
function role(name) {
  const data = read(name+'.json');
  if (!validHost(data.host) || !/^[0-9a-f]{64}$/.test(data[name]))
    throw Error('Invalid relay configuration');
  return data;
}
function displayKey() {
  const key = read('display.json').key;
  if (!/^[0-9a-f]{64}$/.test(key)) throw Error('Invalid display key');
  return key;
}
function usb(packet) {
  execFileSync('python3',[fileURLToPath(new URL('../tools/board.py',import.meta.url)),'agents'],
    {input:packet+'\n',stdio:['pipe','inherit','inherit']});
}
const [, ,action,arg] = process.argv;
process.umask(0o077);
mkdirSync(dir,{recursive:true,mode:0o700});
if (statSync(dir).mode & 0o077) throw Error('Require a private directory (mode 700)');
if (action === 'init') {
  if (!/^[a-f0-9]{8}(?:-[a-f0-9]{4}){3}-[a-f0-9]{12}$/.test(arg)) throw Error('Expected D1 UUID');
  const config = JSON.parse(readFileSync(new URL('./wrangler.example.json',import.meta.url)));
  config.d1_databases[0].database_id = arg;
  save('wrangler.json',config);
  save('secrets.json',{READER:randomBytes(32).toString('hex'),WRITER:randomBytes(32).toString('hex')});
} else if (action === 'bind') {
  if (!validHost(arg)) throw Error('Expected Worker hostname');
  const {READER,WRITER} = read('secrets.json');
  save('reader.json',{host:arg,reader:READER});
  save('writer.json',{host:arg,writer:WRITER});
} else if (action === 'keygen') {
  save('display.json',{key:randomBytes(32).toString('hex')});
} else if (action === 'start') {
  const {host,writer} = role('writer');
  const socket = file('events.sock');
  const stop = await companion(socket, body => exchange('https://'+host,undefined,writer,body),
    Buffer.from(displayKey(),'hex'));
  console.log('Private hook socket',socket);
  for (const signal of ['SIGINT','SIGTERM']) process.once(signal,stop);
} else if (action === 'pair') {
  usb(JSON.stringify({...role('reader'),display:displayKey()}));
} else if (action === 'forget') {
  usb('FORGET');
} else {
  throw Error('Expected init <D1 UUID>, bind <hostname>, keygen, start, pair or forget');
}
