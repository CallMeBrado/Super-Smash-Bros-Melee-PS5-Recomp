# SPDX-License-Identifier: GPL-3.0-or-later
import secrets
import tempfile
import time
import unittest
from pathlib import Path

from server import Relay,Player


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

    def add(self):
        p=Player(None)
        key=secrets.token_hex(32)
        self.keys.append(key)
        self.server.handle(p,'HELLO 1 '+key+' 526179')
        self.users.append(p)
        return p

    def room(self,n,private=False):
        for i in range(n):
            p=self.add()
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
