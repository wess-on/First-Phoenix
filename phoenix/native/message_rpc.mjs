// One explicitly selected channel. No account tokens, files, or gateway connections.
import { createHash, randomBytes, randomUUID } from 'node:crypto';
import { createConnection } from 'node:net';
import { join } from 'node:path';
import { pathToFileURL } from 'node:url';
import { once } from 'node:events';

const client_id = '1567123468107915326';
const scope = ['rpc', 'messages.read'];
const events = ['MESSAGE_CREATE', 'MESSAGE_UPDATE', 'MESSAGE_DELETE'];
const snowflake = /^[0-9]{15,20}$/;
const maxFrame = 1024 * 1024;

export function frame(op, data) {
    const body = Buffer.from(JSON.stringify(data));
    const header = Buffer.alloc(8);
    header.writeUInt32LE(op);
    header.writeUInt32LE(body.length, 4);
    return Buffer.concat([header, body]);
}

export function decoder(receive) {
    let pending = Buffer.alloc(0);
    return chunk => {
        pending = Buffer.concat([pending, chunk]);
        while (pending.length >= 8) {
            const op = pending.readUInt32LE();
            const size = pending.readUInt32LE(4);
            if (size > maxFrame) throw Error('oversize');
            if (pending.length < size + 8) break;
            const data = JSON.parse(pending.toString('utf8', 8, 8 + size));
            pending = pending.subarray(8 + size);
            receive(op, data);
        }
    };
}

export class Journal {
    #items = new Map();
    constructor(channel) {
        if (!snowflake.test(channel)) throw Error('channel');
        this.channel = channel;
    }
    accept({cmd,evt,data}) {
        if (cmd !== 'DISPATCH' || !events.includes(evt) || data?.channel_id !== this.channel) return;
        const m = data.message;
        if (typeof m?.id !== 'string' || !snowflake.test(m.id) || m.blocked) return;
        const old = this.#items.get(m.id);
        if (evt === 'MESSAGE_DELETE') {
            this.#items.delete(m.id);
            return old ? ['deleted', m.id, old] : undefined;
        }
        if (typeof m.content !== 'string' || !m.content || m.content.includes('\0') ||
            Buffer.byteLength(m.content) > 16384) {
            if (m.content !== undefined) this.#items.delete(m.id);
            return;
        }
        if (m.content === old) return;
        this.#items.delete(m.id);
        this.#items.set(m.id, m.content);
        if (this.#items.size > 100) this.#items.delete(this.#items.keys().next().value);
        if (old && evt === 'MESSAGE_UPDATE') return ['edited', m.id, old, m.content];
    }
}

export async function connect(socket, channel, emit, exchange = fetch) {
    const journal = new Journal(channel);
    let response, live = false;
    const closed = once(socket, 'close');
    function request(cmd, args, evt, timeout = 10000) {
        return new Promise((resolve,reject) => {
            const nonce = randomUUID();
            const timer = setTimeout(()=>reject(Error('timeout')),timeout);
            response = {
                nonce, cmd, evt,
                finish(data, error) {
                    clearTimeout(timer);
                    response = null;
                    if (error) reject(Error('rpc'));
                    else resolve(data);
                }
            };
            socket.write(cmd ? frame(1,{cmd,nonce,args,evt}) : frame(0,{v:1,client_id}));
        });
    }
    socket.on('close',()=>response?.finish(null,true));
    const parse = decoder((op,p) => {
        if (op === 3) return socket.write(frame(4,p));
        if (op === 2) return socket.destroy();
        if (op !== 1) return;
        if (response && (response.cmd ? p.nonce === response.nonce : p.evt === 'READY')) {
            response.finish(p.data, p.evt === 'ERROR' || (response.cmd &&
                (p.cmd !== response.cmd || (response.evt && response.evt !== (p.data?.evt ?? p.evt)))));
        } else if (live) {
            const entry = journal.accept(p);
            if (entry) emit(...entry);
        }
    });
    socket.on('data',chunk=>{try { parse(chunk); } catch { socket.destroy(); }});
    closed.catch(()=>{});
    let stage='ipc';
    try {
        await request(null);
        stage='authorize';
        emit('consent');
        const verifier=randomBytes(48).toString('base64url');
        const code_challenge=createHash('sha256').update(verifier).digest('base64url');
        const {code}=await request('AUTHORIZE',{client_id,scope,code_challenge,code_challenge_method:'S256',prompt:'consent'},undefined,120000);
        if (typeof code !== 'string' || !code) throw Error('code');
        stage='exchange';
        const result=await exchange('https://discord.com/api/oauth2/token',{
            method:'POST', redirect:'error', signal:AbortSignal.timeout(12000),
            body:new URLSearchParams({client_id,grant_type:'authorization_code',code,code_verifier:verifier})
        });
        if(!result.ok || socket.destroyed) throw Error('exchange');
        const {access_token}=await result.json();
        if(typeof access_token!=='string' || !access_token) throw Error('oauth');
        stage='auth';
        const auth=await request('AUTHENTICATE',{access_token});
        if(!Array.isArray(auth?.scopes) || !scope.every(s=>auth.scopes.includes(s))) throw Error('scope');
        stage='subscribe';
        for(const evt of events) await request('SUBSCRIBE',{channel_id:channel},evt);
        live=true;
        emit('live');
        stage='offline';
        await closed;
        emit(stage);
    } catch { emit(stage); }
    finally {socket.destroy();}
}

async function main() {
    // Parent closes the pipe when the session or Phoenix exits.
    process.stdin.resume();
    process.stdin.on('end',()=>process.exit(0));
    const emit=(kind,...args)=>process.stdout.write([kind,...args.map(s=>Buffer.from(s).toString('base64'))].join(' ')+'\n');
    const channel=process.argv[2];
    if(!snowflake.test(channel) || !process.env.XDG_RUNTIME_DIR) {process.stdin.pause();return emit("ipc");}
    const socket=createConnection(join(process.env.XDG_RUNTIME_DIR,'discord-ipc-0'));
    await connect(socket,channel,emit);
    process.stdin.pause();
}
if(process.argv[1] && import.meta.url===pathToFileURL(process.argv[1]).href)
    main().catch(()=>process.exit(1));
