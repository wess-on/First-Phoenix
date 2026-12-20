import {test} from 'node:test';
import assert from 'node:assert/strict';
import {EventEmitter} from 'node:events';
import {createHash} from 'node:crypto';
import {connect,frame,decoder,Journal} from '../../phoenix/native/message_rpc.mjs';

const channel='111111111111111111', id='222222222222222222';
function event(evt,content,channel_id=channel,mid=id){
    return {cmd:'DISPATCH',evt:'MESSAGE_'+evt,data:{channel_id,message:{id:mid,content}}};
}
test('only explicit message events change the selected chat',()=>{
    const j=new Journal(channel);
    assert.equal(j.accept(event('DELETE')),undefined);
    j.accept(event('CREATE','one'));
    assert.equal(j.accept(event('UPDATE','one')),undefined);
    assert.equal(j.accept(event('UPDATE',undefined)),undefined);
    assert.equal(j.accept(event('DELETE',undefined,id)),undefined);
    assert.equal(j.accept(event('HIDE')),undefined);
    assert.deepEqual(j.accept(event('UPDATE','два')),['edited',id,'one','два']);
    assert.deepEqual(j.accept(event('DELETE')),['deleted',id,'два']);
    assert.equal(j.accept(event('DELETE')),undefined);
    for(let i=0;i<101;i++)j.accept(event('CREATE','hi',channel,String(100000000000000000n+BigInt(i))));
    assert.equal(j.accept(event('DELETE',undefined,channel,'100000000000000000')),undefined);
});
test('partial, combined and oversized frames',()=>{
    const got=[], read=decoder((...args)=>got.push(args));
    const data=Buffer.concat([frame(1,{a:1}),frame(3,{b:2})]);
    read(data.subarray(0,5));read(data.subarray(5));
    assert.deepEqual(got,[[1,{a:1}],[3,{b:2}]]);
    assert.throws(()=>read(Buffer.alloc(8,255)));
});
for(const failure of ['authorize','auth','subscribe',null]){
    test('local RPC fixture '+(failure??'success'),async()=>{
        const socket=new EventEmitter(), log=[], subscriptions=[];
        let challenge;
        socket.destroy=()=>{if(!socket.destroyed){socket.destroyed=true;socket.emit('close')}};
        socket.write=decoder((op,{nonce,cmd,args,evt})=>{
            let data={};
            if(op===0)evt='READY';
            if(cmd==='AUTHORIZE'){
                challenge=args.code_challenge;
                if(failure==='authorize')evt='ERROR';
                data.code='fixture';
            }
            if(cmd==='AUTHENTICATE')data.scopes=failure==='auth'?['rpc']:['rpc','messages.read'];
            if(cmd==='SUBSCRIBE'){
                assert.equal(args.channel_id,channel);
                subscriptions.push(evt);
                data.evt=evt;
                evt=failure==='subscribe'?'ERROR':undefined;
            }
            queueMicrotask(()=>socket.emit('data',frame(1,{nonce,cmd,evt,data})));
        });
        await connect(socket,channel,(...args)=>{
            log.push(args);
            if(args[0]==='live'){
                socket.emit('data',frame(1,event('CREATE','before')));
                socket.emit('data',frame(1,event('DELETE')));
                socket.destroy();
            }
        },async(url,{body})=>{
            assert.equal(url,'https://discord.com/api/oauth2/token');
            assert.equal(challenge,createHash('sha256').update(body.get('code_verifier')).digest('base64url'));
            return {ok:true,json:async()=>({access_token:'mock'})};
        });
        if(failure)assert.deepEqual(log,[['consent'],[failure]]);
        else {
            assert.deepEqual(subscriptions,['MESSAGE_CREATE','MESSAGE_UPDATE','MESSAGE_DELETE']);
            assert.deepEqual(log,[['consent'],['live'],['deleted',id,'before'],['offline']]);
        }
    });
}
