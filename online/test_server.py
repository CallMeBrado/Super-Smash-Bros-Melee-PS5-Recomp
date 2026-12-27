# SPDX-License-Identifier: GPL-3.0-or-later
import asyncio
import secrets
import tempfile
import time
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import AsyncMock, patch

from aiohttp import WSMsgType

from server import MAX_TICKS, TEST_TICKS, Relay,Player


class TestArena(unittest.TestCase):
    def setUp(self):
        self.tmp=tempfile.TemporaryDirectory(dir='build')
        self.path=Path(self.tmp.name)/'profiles.sqlite3'
        self.server=Relay(self.path)
        self.keys=[]
        self.users=[]

    def tearDown(self):
        self.server.book.db.close()
        self.tmp.cleanup()

    def add(self,diagnostic=False,key=None):
        p=Player(None)
        key=key or secrets.token_hex(32)
        self.keys.append(key)
        version='2T' if diagnostic else '2'
        self.server.handle(p,f'HELLO {version} {key} 526179')
        self.users.append(p)
        return p

    def room(self,n,private=False,diagnostic=False):
        for i in range(n):
            p=self.add(diagnostic)
            word=(code if i else 'HOST') if private else '-'
            self.server.handle(p,f'PLAY {n} {i} {word}')
            if i==0:
                code=p.room.code
                if private: self.assertRegex(code,'^[0-9]{6}$')
            self.server.handle(p,'VOTE 0')
        r=p.room
        self.assertTrue(all(a.room==r for a in self.users))
        self.assertEqual(r.stage,r.stages[0])
        self.assertEqual(len(set(r.stages)),4)
        for a in self.users: self.server.handle(a,'READY')
        self.assertEqual(r.state,'live')
        return r

    def play(self,n):
        for k in range(n):
            for i,p in enumerate(self.users):
                self.server.handle(p,f'I {k} {i:016x} 00000000')
            for p in self.users:
                while not p.queue.empty():
                    packet=p.queue.get_nowait()
                    if packet.startswith(b'F '):
                        self.assertTrue(packet.endswith(''.join(f'{i:016x}' for i in range(len(self.users))).encode()))

    def test_private_doubles(self):
        r=self.room(4,True)
        code=r.code
        self.play(185)
        for p in self.users:
            self.server.handle(p,'END 185 1 3 2 3 1 2 3 1 3')
        self.assertEqual(r.state,'result')
        for i,p in enumerate(self.users):
            stats=self.server.book.stats(p.uid)
            self.assertEqual(stats[1:3],(i%2,1-i%2))
            self.assertEqual(stats[5:7],(0,1))
            self.server.handle(p,'END 185 1 3 2 3 1 2 3 1 3')
            self.assertEqual(self.server.book.stats(p.uid),stats)
        r.update(time.monotonic()+20)
        self.assertEqual(r.state,'lobby')
        self.assertEqual(r.code,code)
        self.assertTrue(all(p.vote==-1 for p in self.users))
        self.server.book.db.close()
        self.server=Relay(self.path)
        self.assertEqual(self.server.book.stats(self.server.book.profile(self.keys[1]))[1],1)

    def test_return_and_rematch(self):
        for n in (2,4):
            for private in (True,False):
                with self.subTest(size=n,private=private):
                    self.users.clear()
                    room=self.room(n,private)
                    initial=room.match
                    seats=list(room.seats)
                    self.play(190)
                    payload='END 190 1 '+'3 0 '*(n//2)+'0 3 '*(n//2)
                    for p in seats: self.server.handle(p,payload)
                    room.update(room.deadline-.01)
                    self.assertEqual(room.state,'result')
                    room.update(room.deadline+.01)
                    self.assertEqual(room.state,'lobby')
                    self.assertEqual(room.seats,seats)
                    self.assertTrue(all(p.room is room and p.vote==-1 for p in seats))
                    for p in seats: self.server.handle(p,'VOTE 2')
                    self.assertEqual(room.state,'loading')
                    self.assertNotEqual(room.match,initial)
                    self.assertEqual(room.stage,room.stages[2])
                    for p in seats: self.server.handle(p,'READY')
                    self.play(190)
                    for p in seats: self.server.handle(p,payload)
                    for i,p in enumerate(seats):
                        self.assertEqual(self.server.book.stats(p.uid)[1:3],(2*(i%2),2*(1-i%2)))

    def agree(self,msg):
        for p in self.users:
            self.server.handle(p,msg)

    def results(self):
        return self.server.book.db.execute(
            'SELECT match_id,mode,winner,reason,frames FROM results ORDER BY rowid').fetchall()

    def resume(self,room):
        self.assertEqual(room.state,'loading')
        self.assertEqual(room.tick,0)
        self.assertFalse(room.frames or room.scores)
        self.assertEqual(room.limit,MAX_TICKS)
        for i,p in enumerate(self.users):
            self.assertFalse(p.ready)
            self.assertEqual(p.seq,0)
            self.assertEqual(p.queue.get_nowait(),b'SUDDEN')
            self.assertTrue(p.queue.empty())
            self.server.handle(p,'READY')
            if i<len(self.users)-1:
                self.assertEqual(room.state,'loading')
                self.assertTrue(p.queue.empty())
        self.assertEqual(room.state,'live')
        for p in self.users:
            self.assertEqual(p.queue.get_nowait(),b'GO')

    def test_singles_timeout_and_rematch(self):
        room=self.room(2)
        old=room.match
        old_stage=room.stage
        self.assertEqual(room.limit,18000)
        self.play(MAX_TICKS)
        p,q=self.users
        self.server.handle(p,'TIE 18000 2 2 1 2 3')
        self.assertEqual(room.state,'live')
        self.assertTrue(q.queue.empty())
        self.server.handle(q,'TIE 18000 2 2 1 2 3')
        self.assertEqual(room.match,old)
        self.assertEqual(room.stage,old_stage)
        self.assertEqual(self.results(),[])
        for person in self.users:
            self.assertFalse(any(self.server.book.stats(person.uid)))
        self.resume(room)
        self.play(40)
        self.agree('END 40 0 0 1 1 0')
        self.assertEqual(self.results(),[(old,2,0,'complete',18040)])
        self.assertEqual(self.server.book.stats(p.uid),(34,1,0,2,2,1,0,0,0))
        self.assertEqual(self.server.book.stats(q.uid),(14,0,1,2,3,1,0,0,0))
        self.agree('END 40 0 0 1 1 0')  # In-flight duplicate.
        room.update(room.deadline+1)
        self.assertEqual(room.seats,self.users)
        self.agree('VOTE 1')
        self.assertEqual(room.completed_ticks,0)
        self.assertEqual(room.stocks,[3,3])
        self.agree('READY')
        self.play(180)
        self.agree('END 180 1 3 0 0 3')
        self.assertEqual(self.server.book.stats(p.uid),(44,1,1,2,5,2,0,0,0))
        self.assertEqual(self.server.book.stats(q.uid),(50,1,1,5,3,2,0,0,0))
        self.assertEqual(len(self.results()),2)
        self.assertEqual(self.results()[1][-1],180)

    def test_doubles_spectators_and_second_tie(self):
        room=self.room(4,True,True)
        match,code,stage=room.match,room.code,room.stage
        self.assertEqual(room.limit,360)
        self.play(TEST_TICKS)
        for mask in (0,1,5,7,15,19):
            with self.assertRaises(ValueError):
                self.server.handle(self.users[0],f'TIE 360 1 1 3 3 3 0 1 0 {mask}')
        self.agree('TIE 360 1 1 3 3 3 0 1 0 3')
        self.assertEqual(room.stocks,[1,1,0,0])
        self.resume(room)
        self.play(1)
        for msg in ('END 1 1 1 0 1 0 0 1 0 0',  # spectator falls
                    'END 1 1 1 0 0 0 0 0 0 1',  # spectator KO
                    'END 1 1 2 0 0 0 0 1 0 0',  # too many stocks
                    'TIE 1 1 1 0 0 1 1 0 0 15'):  # spectator restored
            with self.assertRaises(ValueError):
                self.server.handle(self.users[0],msg)
        self.agree('TIE 1 1 1 0 0 1 1 0 0 3')
        self.assertEqual(room.completed_ticks,361)
        self.assertEqual(self.results(),[])
        self.resume(room)
        self.play(1)
        self.agree('END 1 1 1 0 0 0 0 1 0 0')
        self.assertEqual(self.results(),[(match,4,1,'complete',362)])
        self.assertEqual(room.code,code)
        self.assertEqual(room.stage,stage)
        for i,p in enumerate(self.users):
            stats=self.server.book.stats(p.uid)
            self.assertEqual(stats[1:3],(i%2,1-i%2))
            self.assertEqual(stats[3:5],((4,3),(2,2),(1,3),(0,3))[i])
            self.assertEqual(stats[5:],(0,1,0,0))
        room.update(room.deadline+1)
        self.assertEqual(room.state,'lobby')
        self.assertEqual(room.seats,self.users)
        self.assertTrue(all(p.vote==-1 for p in self.users))
        self.agree('VOTE 0')
        self.assertEqual(room.stocks,[3]*4)
        self.assertEqual(room.limit,TEST_TICKS)

    def test_simultaneous_final_ko(self):
        room=self.room(4,True)
        self.play(180)
        self.agree('TIE 180 3 3 3 3 0 0 0 0 9')
        self.assertEqual(room.stocks,[1,0,0,1])
        self.resume(room)
        self.play(12)
        self.agree('END 12 0 0 0 0 1 1 0 0 0')
        self.assertEqual(self.results(),[(room.match,4,0,'complete',192)])

    def test_bad_tie_and_inconsistent_scores(self):
        r=self.room(2)
        self.play(180)
        p,q=self.users
        for msg in ('END 180 2 3 3 0 0','END 180 0 3 3 0 0','TIE 180 3 3 0 0',
                    'TIE 180 3 3 0 0 7','TIE 180 2 3 0 0 3','TIE 180 1 1 0 0 3',
                    'TIE 180 3 3 -1 0 3','TIE 180 3 3 3 4 3','TIE 179 3 3 0 0 3'):
            with self.assertRaises(ValueError):
                self.server.handle(p,msg)
        self.server.handle(p,'TIE 180 3 3 0 0 3')
        self.server.handle(q,'END 180 1 3 2 0 0')
        self.assertEqual(r.state,'closed')
        self.assertFalse(p.room or q.room)
        self.assertEqual(self.results(),[])

    def test_tie_lineup_disagreement(self):
        room=self.room(4)
        self.play(180)
        for p,mask in zip(self.users,(3,9)):
            self.server.handle(p,f'TIE 180 3 3 3 3 0 0 0 0 {mask}')
        self.assertEqual(room.state,'closed')
        self.assertEqual(self.results(),[])

    def test_sudden_transition_forfeit(self):
        room=self.room(2,True)
        self.play(180)
        self.agree('TIE 180 3 3 2 1 3')
        p,q=self.users
        self.server.handle(p,'READY')
        room.leave(q)
        self.server.handle(p,'READY')
        self.assertEqual(self.results(),[(room.match,2,0,'forfeit',180)])
        self.assertEqual(self.server.book.stats(q.uid),(0,0,1,1,3,1,0,1,0))
        self.assertEqual(self.server.book.stats(p.uid),(34,1,0,2,3,1,0,0,0))

    def test_sudden_live_forfeit(self):
        room=self.room(2)
        self.play(180)
        self.agree('TIE 180 3 3 0 0 3')
        self.resume(room)
        self.play(1)
        room.leave(self.users[0])
        self.assertEqual(self.results(),[(room.match,2,1,'forfeit',181)])

    def test_sudden_load_timeout(self):
        room=self.room(2)
        self.play(180)
        self.agree('TIE 180 3 3 0 0 3')
        with self.assertRaises(ValueError):
            self.server.handle(self.users[0],'I 180 0000000000000000 00000000')
        self.server.handle(self.users[0],'READY')
        room.update(room.deadline+1)
        self.assertEqual(room.state,'closed')
        self.assertFalse(any(p.room for p in self.users))
        self.assertEqual(self.results(),[])
        for p in self.users:
            self.server.handle(p,'PLAY 2 0 -')
        self.assertIs(self.users[0].room,self.users[1].room)

    def test_sudden_desync(self):
        room=self.room(2)
        self.play(180)
        self.agree('TIE 180 3 3 0 0 3')
        self.resume(room)
        for i,p in enumerate(self.users):
            self.server.handle(p,f'I 0 0000000000000000 {i:08x}')
        self.assertEqual(room.state,'closed')
        self.assertEqual(self.results(),[])

    def test_diagnostics_isolated(self):
        normal=self.add()
        test=self.add(True,self.keys[0])
        self.assertNotEqual(normal.uid,test.uid)
        self.server.handle(test,'PLAY 2 2 -')
        self.assertIsNone(test.room)
        self.server.handle(normal,'PLAY 2 2 HOST')
        self.server.handle(test,'PLAY 2 2 '+normal.room.code)
        self.assertIsNone(test.room)
        self.server.handle(test,'PLAY 2 2 HOST')
        second=self.add()
        self.server.handle(second,'PLAY 2 2 '+test.room.code)
        self.assertIsNone(second.room)
        guest=self.add(True)
        self.server.handle(guest,'PLAY 2 3 '+test.room.code)
        self.users=[test,guest]
        self.agree('VOTE 3')
        self.agree('READY')
        self.play(360)
        self.agree('END 360 0 1 2 1 1')
        self.assertEqual(self.server.book.stats(test.uid)[0],32)
        self.assertFalse(any(self.server.book.stats(normal.uid)))

    def test_old_protocol_gets_update_message(self):
        hello=b'HELLO 1 '+b'a'*64+b' 526179'
        ws=AsyncMock()
        ws.receive.return_value=SimpleNamespace(type=WSMsgType.BINARY,data=hello)
        with patch('server.web.WebSocketResponse',return_value=ws):
            asyncio.run(self.server.connection(None))
        ws.send_bytes.assert_awaited_once_with(b'ERROR Update Melee to play online.')
        self.assertFalse(self.server.players)

    def test_desync(self):
        r=self.room(2)
        self.server.handle(self.users[0],'I 0 0000000000000000 00000000')
        self.server.handle(self.users[1],'I 0 0000000000000000 abcdef00')
        self.assertEqual(r.state,'closed')
        self.assertEqual(self.server.book.stats(self.users[0].uid)[0],0)

    def test_forfeit_and_replay(self):
        r=self.room(2,True)
        self.play(185)
        p,q=self.users
        r.leave(p)
        self.server.handle(q,'I 185 0000000000000000 00000000')
        self.assertEqual(self.server.book.stats(p.uid)[7],1)
        self.assertEqual(self.server.book.stats(q.uid)[1],1)

    def test_invalid_input_and_outcome(self):
        self.room(2)
        p=self.users[0]
        for msg in ('I 4 0000000000000000 00000000','I 0 1000000000000000 00000000',
                    'END 0 0 0 3 3 0','I 0 ffffffffffffffff 00000000'):
            with self.assertRaises(ValueError): self.server.handle(p,msg)
        self.play(140)
        with self.assertRaises(ValueError): self.server.handle(p,'END 140 0 3 0 3 0')
        self.server.handle(p,'END 140 0 0 3 3 0')
        self.server.handle(self.users[1],'END 140 1 3 0 0 3')
        self.assertFalse(p.room)
        self.assertEqual(self.server.book.stats(p.uid)[0],0)

    def test_queues_and_two_teammates(self):
        p=self.add()
        self.server.handle(p,'PLAY 4 2 -')
        q=self.add()
        self.server.handle(q,'PLAY 4 3 -')
        self.server.handle(q,'TEAM 0')
        self.assertEqual(p.room.seats[2],q)
        a=self.add()
        self.server.handle(a,'PLAY 2 5 -')
        self.assertNotEqual(a.room,p.room)
        b=self.add()
        self.server.handle(b,'PLAY 2 6 -')
        a.room.update(time.monotonic()+20)
        self.assertEqual(a.room.state,'loading')
        a.room.update(time.monotonic()+80)
        self.assertFalse(a.room)
        self.assertEqual(p.room.state,'lobby')


if __name__=='__main__':
    unittest.main()
