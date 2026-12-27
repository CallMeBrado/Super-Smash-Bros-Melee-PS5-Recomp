# SPDX-License-Identifier: GPL-3.0-or-later
"""Melee revision 2 input relay. One authenticated fighter per connection."""
import asyncio
import contextlib
import hashlib
import os
import re
import secrets
import sqlite3
import time

from aiohttp import web, WSMsgType

STAGES = (2, 3, 8, 28, 31, 32)
# External GALE01 roster IDs. Alternate forms are handled by the game.
ROSTER = frozenset(range(26))
DELAY = 5
MAX_TICKS = 18000
LIMIT = 96


class RecordBook:
    def __init__(self, path):
        self.db = sqlite3.connect(path)
        self.db.executescript("""
            PRAGMA journal_mode=WAL;
            CREATE TABLE IF NOT EXISTS players(
                id TEXT PRIMARY KEY, xp INTEGER NOT NULL DEFAULT 0,
                wins INTEGER NOT NULL DEFAULT 0, losses INTEGER NOT NULL DEFAULT 0,
                kos INTEGER NOT NULL DEFAULT 0, falls INTEGER NOT NULL DEFAULT 0,
                singles INTEGER NOT NULL DEFAULT 0, doubles INTEGER NOT NULL DEFAULT 0,
                forfeits INTEGER NOT NULL DEFAULT 0, draws INTEGER NOT NULL DEFAULT 0);
            CREATE TABLE IF NOT EXISTS results(
                match_id TEXT PRIMARY KEY, created INTEGER, mode INTEGER, stage INTEGER,
                winner INTEGER, reason TEXT, frames INTEGER);
        """)

    def profile(self, key):
        uid = hashlib.sha256(bytes.fromhex(key)).hexdigest()
        with self.db:
            self.db.execute("INSERT OR IGNORE INTO players(id) VALUES(?)", (uid,))
        return uid

    def stats(self, uid):
        return self.db.execute("SELECT xp,wins,losses,kos,falls,singles,doubles,forfeits,draws "
                               "FROM players WHERE id=?", (uid,)).fetchone()

    def finish(self, room, winner, reason, falls, kos, leaving):
        with self.db:
            row = self.db.execute("INSERT OR IGNORE INTO results VALUES(?,?,?,?,?,?,?)",
                                  (room.match, int(time.time()), room.size, room.stage,
                                   winner, reason, room.tick))
            if row.rowcount != 1:
                return
            for i, p in enumerate(room.seats):
                win, loss = winner == i % 2, winner == 1 - i % 2
                xp = 0 if p is leaving else 10 + 20 * win + 2 * min(kos[i], 6)
                self.db.execute("""UPDATE players SET xp=xp+?, wins=wins+?, losses=losses+?,
                    kos=kos+?, falls=falls+?, singles=singles+?, doubles=doubles+?,
                    forfeits=forfeits+?, draws=draws+? WHERE id=?""",
                    (xp, win, loss, kos[i], falls[i], room.size == 2, room.size == 4,
                     p is leaving, winner == 2, p.uid))


class Player:
    def __init__(self, ws):
        self.ws = ws
        self.room = self.uid = None
        self.name = ''
        self.queue = asyncio.Queue(128)
        self.vote = -1
        self.fighter = self.seq = 0
        self.ready = False

    def send(self, *fields):
        try:
            self.queue.put_nowait(' '.join(map(str, fields)).encode())
        except asyncio.QueueFull:
            if not self.ws.closed:
                asyncio.create_task(self.ws.close(code=1013))

    async def writer(self):
        try:
            while True:
                await asyncio.wait_for(self.ws.send_bytes(await self.queue.get()), 3)
        except (TimeoutError, ConnectionError, RuntimeError):
            await self.ws.close()


class Room:
    def __init__(self, relay, size, code):
        self.relay = relay
        self.size = size
        self.code = code
        self.seats = [None] * size
        self.state = 'lobby'
        self.deadline = 0
        self.stages = secrets.SystemRandom().sample(STAGES, 4)
        self.frames = {}
        self.scores = {}
        self.tick = 0
        self.match = ''
        self.stage = 0

    def members(self):
        return [p for p in self.seats if p]

    def broadcast(self, *msg):
        for p in self.members():
            p.send(*msg)

    def lobby(self):
        if not self.members():
            self.relay.rooms.discard(self)
            return
        if self.state != 'lobby':
            return
        if None in self.seats:
            self.deadline = 0
        elif not self.deadline:
            self.deadline = time.monotonic()+12
        entries = []
        for i,p in enumerate(self.seats):
            if not p:
                continue
            xp,w,l,*_ = self.relay.book.stats(p.uid)
            entries.extend([i,p.name,p.fighter,xp//100+1,w,l,p.vote])
        for i,p in enumerate(self.seats):
            if p:
                remaining = max(0, int(self.deadline-time.monotonic()+.99))
                p.send('ROOM',self.size,self.code,i,remaining,*self.stages,len(self.members()),*entries)
        if None not in self.seats and all(p.vote >= 0 for p in self.seats):
            self.start()

    def join(self,p,fighter):
        self.seats[self.seats.index(None)] = p
        p.room, p.fighter, p.vote = self,fighter,-1
        self.lobby()

    def start(self):
        if self.state!='lobby' or None in self.seats:
            return
        votes = [sum(p.vote==n for p in self.seats) for n in range(4)]
        self.stage = secrets.choice([s for i,s in enumerate(self.stages) if votes[i]==max(votes)])
        self.match = secrets.token_hex(16)
        self.deadline = time.monotonic()+50
        self.state = 'loading'
        self.tick = 0
        self.frames.clear()
        self.scores.clear()
        seed = secrets.randbelow(2**31-1)+1
        for i,p in enumerate(self.seats):
            p.seq, p.ready = 0,False
            p.send('BEGIN', self.size, i, seed, self.stage, *(a.fighter for a in self.seats))

    def frame(self,p,seq,pad,check):
        if self.state!='live' or p in self.scores or seq!=p.seq or seq>self.tick+DELAY+2 or seq>MAX_TICKS:
            raise ValueError("out-of-order input")
        if not re.fullmatch('[0-9a-f]{16}',pad) or int(pad[:4],16)&0xf000:
            raise ValueError("invalid input")
        if not re.fullmatch('[0-9a-f]{8}',check):
            raise ValueError("invalid check")
        p.seq+=1
        frame=self.frames.setdefault(seq,{})
        frame[p]=(pad,check)
        if len(frame)==self.size:
            if len({v[1] for v in frame.values()})!=1:
                self.cancel('Games lost sync')
                return
            self.broadcast('F',seq,''.join(frame[a][0] for a in self.seats))
            del self.frames[seq]
            self.tick+=1
            self.deadline=time.monotonic()+10

    def score(self,p,args):
        if self.state!='live' or p in self.scores or len(args)!=2*self.size+2:
            raise ValueError("invalid score")
        values=tuple(map(int,args))
        ticks,winner=values[:2]
        falls=values[2:2+self.size]
        kos=values[2+self.size:]
        if (ticks!=p.seq or ticks<120 or ticks>MAX_TICKS or winner not in (0,1,2)
            or any(x<0 or x>3 for x in falls) or any(x<0 or x>6 for x in kos)
            or sum(kos)>sum(falls)):
            raise ValueError("impossible score")
        alive = [sum(3-falls[i] for i in range(team,self.size,2)) for team in (0,1)]
        if ticks<MAX_TICKS and min(alive)>0:
            raise ValueError("unfinished match")
        if alive[0]!=alive[1] and winner!=int(alive[1]>alive[0]):
            raise ValueError("wrong winner")
        self.scores[p]=values
        if len(self.scores)==self.size:
            if len(set(self.scores.values()))!=1:
                self.cancel('Results did not match')
            else:
                self.finish(winner,'complete',falls,kos)

    def finish(self,winner,reason,falls,kos,leaving=None):
        if self.state!='live':
            return
        self.relay.book.finish(self,winner,reason,falls,kos,leaving)
        self.state='result'
        # The first two seconds are the native GAME/TIME finish. Leave
        # room for the results scene to load and play the winning pose.
        self.deadline=time.monotonic()+(11 if reason=='complete' and winner!=2 else 8)
        for p in self.seats:
            if p is not leaving:
                p.send('RESULT',winner,reason,*self.relay.book.stats(p.uid))

    def cancel(self,text):
        self.state='closed'
        self.relay.rooms.discard(self)
        for p in self.members():
            p.room=None
            p.send('ERROR',text)
        self.seats=[None]*self.size

    def leave(self,p):
        if self.state=='live' and self.tick>=180 and not self.scores:
            self.finish(1-self.seats.index(p)%2,'forfeit',[0]*self.size,[0]*self.size,p)
        self.seats[self.seats.index(p)]=None
        p.room=None
        if self.state in ('loading','live'):
            self.cancel('Opponent disconnected')
        else:
            self.lobby()

    def update(self,now):
        if not self.deadline or now<self.deadline:
            return
        if self.state=='lobby':
            self.start()
        elif self.state=='result':
            # Keep teams, character picks and seats for both kinds of
            # room. Public matchmaking can fill any vacated public slot.
            self.stages=secrets.SystemRandom().sample(STAGES,4)
            self.state='lobby'
            self.deadline=0
            self.frames.clear()
            self.scores.clear()
            for p in self.members():
                p.vote=-1
            self.lobby()
        else:
            self.cancel('Match timed out')


class Relay:
    def __init__(self,path):
        self.book=RecordBook(path)
        self.rooms=set()
        self.players={}

    def handle(self,p,msg):
        fields=msg.split()
        if not fields:
            raise ValueError()
        op,*args=fields
        if not p.uid:
            if op!='HELLO' or len(args)!=3 or args[0]!='1' or not re.fullmatch('[0-9a-f]{64}',args[1]):
                raise ValueError('Version or profile error')
            if not re.fullmatch('[0-9a-f]{2,48}',args[2]) or len(args[2])%2:
                raise ValueError('Invalid name')
            uid=self.book.profile(args[1])
            if uid in self.players:
                p.send('ERROR','Already connected')
                return
            p.uid=uid
            self.players[uid]=p
            p.name=args[2]
            p.send('ME',len(self.players),*self.book.stats(uid))
            return
        room=p.room
        if op=='PING' and not args:
            p.send('PONG',len(self.players))
        elif op=='PLAY' and len(args)==3 and not room:
            size,fighter,code=args
            if size not in ('2','4') or int(fighter) not in ROSTER:
                raise ValueError('Missing selection')
            size=int(size)
            if code=='-':
                room=next((r for r in self.rooms if r.size==size and r.code=='-' and r.state=='lobby' and None in r.seats),None)
                if not room:
                    room=Room(self,size,code)
                    self.rooms.add(room)
            elif code=='HOST':
                while True:
                    code=f'{secrets.randbelow(10**6):06d}'
                    if not any(r.code==code for r in self.rooms): break
                room=Room(self,size,code)
                self.rooms.add(room)
            elif re.fullmatch('[0-9]{6}',code):
                room=next((r for r in self.rooms if r.code==code and r.size==size and r.state=='lobby' and None in r.seats),None)
                if not room:
                    p.send('ERROR','Check room code and mode')
                    return
            else:
                raise ValueError('Invalid code')
            room.join(p,int(fighter))
        elif op=='LEAVE' and not args:
            if room: room.leave(p)
            p.send('LEFT')
        elif room and room.state=='result' and op in ('I','END','READY','VOTE'):
            # A forfeit can cross in-flight controller packets.
            return
        elif room and op=='TEAM' and len(args)==1 and room.size==4:
            if room.state!='lobby': return
            team=int(args[0])
            if team not in (0,1): raise ValueError('Invalid team')
            slot=next((i for i in (team,team+2) if room.seats[i] is None),None)
            if slot is not None:
                room.seats[room.seats.index(p)]=None
                room.seats[slot]=p
                room.lobby()
        elif room and op=='VOTE' and len(args)==1 and int(args[0]) in range(4):
            if room.state=='lobby':
                p.vote=int(args[0])
                room.lobby()
        elif room and op=='READY' and not args and room.state=='loading':
            p.ready=True
            if all(a.ready for a in room.seats):
                room.state='live'
                room.deadline=time.monotonic()+10
                room.broadcast('GO')
        elif room and op=='I' and len(args)==3:
            room.frame(p,int(args[0]),args[1],args[2])
        elif room and op=='END':
            room.score(p,args)
        else:
            raise ValueError('Bad command')

    async def connection(self,request):
        if len(self.players)>=LIMIT:
            raise web.HTTPServiceUnavailable()
        ws=web.WebSocketResponse(max_msg_size=384,compress=False,autoping=True,timeout=2)
        await ws.prepare(request)
        p=Player(ws)
        task=asyncio.create_task(p.writer())
        try:
            budget=160
            previous=time.monotonic()
            while True:
                m=await ws.receive(timeout=20 if p.uid else 5)
                if m.type!=WSMsgType.BINARY: break
                now=time.monotonic()
                budget=min(160,budget+(now-previous)*(95 if p.room and p.room.state=='live' else 8))-1
                previous=now
                if budget<0: break
                self.handle(p,m.data.decode('ascii'))
        except (ValueError,TimeoutError,ConnectionError):
            pass
        finally:
            if p.uid:
                self.players.pop(p.uid,None)
                if p.room: p.room.leave(p)
            task.cancel()
            with contextlib.suppress(asyncio.CancelledError):
                await task
        return ws

    async def timers(self):
        while True:
            await asyncio.sleep(.25)
            for room in list(self.rooms):
                room.update(time.monotonic())

    async def lifespan(self,app):
        task=asyncio.create_task(self.timers())
        yield
        task.cancel()
        with contextlib.suppress(asyncio.CancelledError):
            await task
        self.book.db.close()

    def application(self):
        app=web.Application()
        async def health(request):
            return web.Response(text='ok\n')
        app.router.add_get('/healthz',health)
        app.router.add_get('/match',self.connection)
        app.cleanup_ctx.append(self.lifespan)
        return app


if __name__=='__main__':
    web.run_app(Relay(os.getenv('ARENA_DB','/data/arena.sqlite3')).application(),
                host=os.getenv('ARENA_BIND','127.0.0.1'),port=int(os.getenv('ARENA_PORT','31944')),
                access_log=None)
