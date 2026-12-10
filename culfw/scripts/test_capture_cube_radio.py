import io
import json
import tempfile
import struct
import zlib
import unittest
from unittest.mock import patch
import capture_cube_radio as capture

QD = (b'QD1 t=00000010 mode=03 state=0D gdo=00 rx=00 tx=00 stage=00 ack=00 '
      b'since=00000000 tasks=00000001 task_t=00000010 checks=00000001 '
      b'busy=00000000 high=00000000 frames=00000000 frame_t=00000000 '
      b'inits=00000001 attempts=00000000 returns=00000000 attempt_t=00000000 '
      b'fault=00 fault_rx=00 fault_tx=00 waiting=00\n')
QL = (b'QL2 t=00000010 loops=00000001 phase=07 phase_t=00000010 max=00000001 '
      b'irq=00000002 usb=00000000 reset=00010000 svc_free=0218 irq_free=0054 '
      b'guard=00 seq=00 count=00\n')

class Socket:
    def __init__(self, replies): self.replies=iter(replies); self.sent=[]
    def sendall(self, value): self.sent.append(value)
    def recv(self, size): return next(self.replies, b'')
    def close(self): pass

class Clock:
    def __init__(self): self.now=0; self.delays=[]
    def monotonic(self): return self.now
    def sleep(self,delay): self.delays.append(delay); self.now+=delay

class CaptureTests(unittest.TestCase):
    def test_explicit_diagnostic_capability_does_not_require_version_suffix(self):
        replies=self.diag4()
        replies[0]=b'V v12.2.0 a-culfw CUBe (Diagnostics: 4) (Incident journal: 1)\n'
        out=io.StringIO()
        capture.collect(Socket(replies),'00:11:22:33:44:55',out,0,5)
        identity=next(json.loads(x) for x in out.getvalue().splitlines() if '"diagnostic"' in x)
        self.assertTrue(identity['diag4'])

    def test_ram_only_capability_does_not_query_flash_journal(self):
        replies=self.diag3(state='00')
        replies[0]=b'V v12.2.0 a-culfw CUBe (Diagnostics: 4)\n'
        sock=Socket(replies);out=io.StringIO()
        printed=io.StringIO()
        with patch('sys.stdout',printed):
            capture.collect(sock,'00:11:22:33:44:55',out,0,5)
        self.assertIn('RAM observation',printed.getvalue())
        self.assertNotIn(b'qs\n',sock.sent)
        identity=next(json.loads(x) for x in out.getvalue().splitlines() if '"diagnostic"' in x)
        self.assertFalse(identity['journal'])

    def journal_status(self, sequence=1, ready=True):
        ids=[sequence]+[0]*15
        return ('QS1 ready='+('01' if ready else '00')+' ids='+
                ','.join(f'{value:08X}' for value in ids)+'\n').encode()

    def journal_binary(self, **changes):
        fields=dict(magic=b'CJI1',schema=1,reason=2,length=5,sequence=1,tick=10,reset=0x10000)
        fields.update(changes)
        header=struct.pack('<4sBBHIII',*fields.values())
        payload=bytes([1,2,3,4,5])
        crc=zlib.crc32(header+payload)
        return header+struct.pack('<I',crc)+payload+bytes([255])*227

    def journal_replies(self, raw=None):
        raw=self.journal_binary() if raw is None else raw
        return [(f'QH1 slot=00 chunk={i:02X} valid=01 seq=00000001 data='+
                 raw[i*32:(i+1)*32].hex().upper()+'\n').encode() for i in range(8)]

    def diag4(self, raw=None):
        replies=self.diag3(state='00')
        replies[0]=b'V 12.0.4-radio-diag4-watchdog CUBe\n'
        return replies+[self.journal_status(),*self.journal_replies(raw),self.journal_status()]

    def test_journal_exports_coherent_binary_once_with_readable_header(self):
        # Fixed on-wire fixture: independent CRC 0x139c9531 over first20+payload5.
        raw=bytes.fromhex('434a493101020500010000000a0000000000010031959c130102030405')+b'\xff'*227
        sock=Socket(self.diag4(raw));out=io.StringIO()
        capture.collect(sock,'00:11:22:33:44:55',out,0,5)
        rows=[json.loads(line) for line in out.getvalue().splitlines()]
        incidents=[row for row in rows if row.get('event')=='incident']
        self.assertEqual(len(incidents),1)
        self.assertEqual(incidents[0]['sequence'],1)
        self.assertEqual(incidents[0]['reason'],2)
        self.assertEqual(incidents[0]['tick'],10)
        self.assertEqual(incidents[0]['raw_hex'],raw.hex())
        self.assertEqual(incidents[0]['crc32'],'139c9531')
        self.assertIn(b'qh0007\n',sock.sent)
        self.assertIn(b'qg\n',sock.sent)

    def test_journal_rejects_bad_binary_before_export(self):
        good=self.journal_binary()
        bad=[self.journal_binary(magic=b'FAIL'),self.journal_binary(schema=2),
             self.journal_binary(reason=0),self.journal_binary(length=233),self.journal_binary(sequence=0),
             self.journal_binary(sequence=2),good[:24]+b'X'+good[25:]]
        for raw in bad:
            with self.subTest(raw=raw[:24]),self.assertRaises(ValueError):
                capture.collect(Socket(self.diag4(raw)),'00:11:22:33:44:55',io.StringIO(),0,5)

    def test_journal_rejects_wrong_slot_chunk_sequence_and_changed_slot(self):
        for index,value in [(19,b'QH1 slot=01 chunk=00 valid=01 seq=00000001 data='),
                            (19,b'QH1 slot=00 chunk=01 valid=01 seq=00000001 data='),
                            (19,b'QH1 slot=00 chunk=00 valid=01 seq=00000002 data='),
                            (19,b'QH1 slot=00 chunk=00 valid=00 seq=00000000\n'),
                            (27,self.journal_status(2))]:
            replies=self.diag4()
            if value.endswith(b'data='):value+=self.journal_binary()[:32].hex().encode()+b'\n'
            replies[index]=value
            out=io.StringIO()
            with self.subTest(index=index,value=value[:55]),self.assertRaises(ValueError):
                capture.collect(Socket(replies),'00:11:22:33:44:55',out,0,5)
            self.assertNotIn('"event": "incident"',out.getvalue())

    def test_journal_partial_disconnect_is_preserved_and_retry_can_export(self):
        out=io.StringIO();sink=capture.CaptureOutput(out)
        with self.assertRaises(capture.ConsoleDisconnected):
            capture.collect(Socket(self.diag4()[:22]),'00:11:22:33:44:55',sink,0,5)
        rows=[json.loads(line) for line in out.getvalue().splitlines()]
        self.assertEqual(len(rows[-1]['journal_partial']['chunks']),3)
        capture.collect(Socket(self.diag4()),'00:11:22:33:44:55',sink,0,5)
        self.assertEqual(out.getvalue().count('"event": "incident"'),1)

    def test_journal_dedup_survives_reconnect_but_revalidates_chunks(self):
        out=io.StringIO();sink=capture.CaptureOutput(out)
        for _ in range(2):
            sock=Socket(self.diag4())
            capture.collect(sock,'00:11:22:33:44:55',sink,0,5)
            self.assertIn(b'qh0007\n',sock.sent)
        self.assertEqual(out.getvalue().count('"event": "incident"'),1)
        # A distinct CRC for a reused sequence must not be suppressed.
        capture.collect(Socket(self.diag4(self.journal_binary(tick=11))),
                        '00:11:22:33:44:55',sink,0,5)
        self.assertEqual(out.getvalue().count('"event": "incident"'),2)

    def test_journal_unchanged_status_skips_repeat_chunks(self):
        replies=self.diag4()+self.diag4()[2:19]
        sock=Socket(replies);clock=Clock();out=io.StringIO()
        with patch.object(capture.time,'monotonic',clock.monotonic), \
             patch.object(capture.time,'sleep',clock.sleep):
            capture.collect(sock,'00:11:22:33:44:55',out,5,5)
        self.assertEqual(sock.sent.count(b'qh0000\n'),1)
        self.assertEqual(sock.sent.count(b'qs\n'),3)

    def test_journal_failed_fsync_never_deduplicates(self):
        with tempfile.TemporaryFile(mode='w+',encoding='utf-8') as out:
            sink=capture.CaptureOutput(out)
            with patch('os.fsync',side_effect=[None,OSError('disk failure'),None]):
                with self.assertRaises(OSError):
                    capture.collect(Socket(self.diag4()),'00:11:22:33:44:55',sink,0,5)
            self.assertEqual(sink.incident_ids,set())
            capture.collect(Socket(self.diag4()),'00:11:22:33:44:55',sink,0,5)
            self.assertEqual(len(sink.incident_ids),1)

    def test_journal_malformed_families_fail_without_reconnect(self):
        cases=[(18,self.journal_status(1,False)),
               (18,self.journal_status().replace(b'QS1',b'QS2')),
               (18,self.journal_status().replace(b',00000000',b',00000001',1)),
               (18,self.journal_status()[:-10]+b'\n'),
               (19,self.journal_replies()[0][:-4]+b'\n'),
               (19,self.journal_replies()[0].replace(b'QH1',b'QH2')),
               (19,b'QH1 '+b'X'*32769)]
        for index,bad in cases:
            replies=self.diag4();replies[index]=bad;out=io.StringIO();attempts=[]
            def connect(*args,**kwargs):attempts.append(1);return Socket(replies)
            with self.subTest(index=index,bad=bad[:40]),self.assertRaises(ValueError):
                capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',out,60,5,
                                    connector=connect)
            self.assertEqual(attempts,[1])

    def test_journal_empty_unready_status_is_valid(self):
        replies=self.diag4()[:18]+[self.journal_status(0,False)]
        sock=Socket(replies);out=io.StringIO()
        capture.collect(sock,'00:11:22:33:44:55',out,0,5)
        self.assertEqual(sock.sent[-1],b'qs\n')
        self.assertNotIn('"event": "incident"',out.getvalue())

    def test_journal_mode_is_identified_to_operator(self):
        stdout=io.StringIO()
        with patch('sys.stdout',stdout):
            capture.collect(Socket(self.diag4()),'00:11:22:33:44:55',io.StringIO(),0,5)
        self.assertIn('radio diagnostic v4 (durable incident journal)',stdout.getvalue())

    def test_journal_allowlist_is_fixed_uppercase_and_read_only(self):
        sock=Socket([])
        for command in ('qh1000','qh0008','qh0a00','qh0000 clear','qs reset','qh0000\nZr'):
            with self.subTest(command=command),self.assertRaises(ValueError):
                capture.query(sock,command,lambda line:True)
        self.assertEqual(sock.sent,[])

    def test_journal_deadline_mid_export_preserves_partial_without_retry(self):
        clock=Clock();out=io.StringIO()
        class ExpiringSocket(Socket):
            def recv(self,size):
                reply=super().recv(size)
                if reply.startswith(b'QH1 slot=00 chunk=02'):clock.now=10
                return reply
        sock=ExpiringSocket(self.diag4());attempts=[]
        def connect(*args,**kwargs):attempts.append(1);return sock
        with patch.object(capture.time,'monotonic',clock.monotonic), \
             patch.object(capture.time,'sleep',clock.sleep):
            capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',out,10,5,
                                connector=connect)
        row=json.loads(out.getvalue().splitlines()[-1])
        self.assertEqual(row['event'],'deadline')
        self.assertEqual(len(row['journal_partial']['chunks']),2)
        self.assertEqual(attempts,[1])
        self.assertNotIn(b'qh0003\n',sock.sent)

    def test_journal_export_shares_original_output_cap(self):
        out=io.StringIO();sink=capture.CaptureOutput(out,2000)
        sink.write({'prior':'x'*900})
        with self.assertRaisesRegex(ValueError,'size'):
            capture.collect(Socket(self.diag4()),'00:11:22:33:44:55',sink,0,5)
        self.assertEqual(sink.incident_ids,set())
        self.assertLessEqual(len(out.getvalue().encode()),2000)
        rows=[json.loads(line) for line in out.getvalue().splitlines()]
        self.assertEqual(sum(row.get('error')=='size_limit' for row in rows),1)

    def test_journal_one_shot_uses_all_sixteen_slots_and_fixed_chunks(self):
        # The highest valid physical slot must be reachable.
        replies=self.diag4();status=self.journal_status().decode()
        status=status.replace('ids=00000001,','ids=00000000,')
        status=status.rstrip()[:-8]+'00000001\n'
        replies[18]=replies[27]=status.encode()
        for i in range(19,27):replies[i]=replies[i].replace(b'slot=00',b'slot=0F')
        sock=Socket(replies);out=io.StringIO()
        capture.collect(sock,'00:11:22:33:44:55',out,0,5)
        self.assertIn(b'qh0F07\n',sock.sent)
        self.assertIn('"slot": 15',out.getvalue())

    def test_cli_duration_zero_captures_one_full_sample(self):
        sock=Socket(self.replies())
        with tempfile.TemporaryDirectory() as directory:
            path=capture.Path(directory)/'once.jsonl'
            with patch('sys.argv',['capture','--host','example.invalid','--expect-mac',
                       '00:11:22:33:44:55','--out',str(path),'--duration','0']), \
                 patch.object(capture.socket,'create_connection',return_value=sock) as connect, \
                 patch.object(capture.time,'sleep') as sleep:
                capture.main()
            rows=[json.loads(line) for line in path.read_text().splitlines()]
        self.assertEqual(sock.sent[:2],[b'V\n',b'Rim\n'])
        self.assertEqual(sock.sent.count(b't\n'),1)
        self.assertIn('qx',rows[-1]);self.assertEqual(connect.call_count,1)
        sleep.assert_not_called()

    def test_duration_zero_never_retries_connect_or_sample_failure(self):
        for connected in (False,True):
            clock=Clock();sock=Socket(self.replies()[:3]);out=io.StringIO()
            with self.subTest(connected=connected), \
                 patch.object(capture.socket,'create_connection',
                     side_effect=None if connected else TimeoutError(),return_value=sock) as connect, \
                 patch.object(capture.time,'sleep',clock.sleep):
                with self.assertRaises(capture.ConsoleDisconnected if connected else TimeoutError):
                    capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',out,0,10)
                self.assertEqual(connect.call_count,1)
                self.assertEqual(clock.delays,[])

    def test_malformed_structured_families_are_fatal_without_raw_export(self):
        cases=[(6,b'QD1 garbage\n'),(7,b'QL2 t=00000010\n'),
               (8,b'QE3 i=00 seq=01 valid=01\n'),
               (17,b'QJ3 i=00 seq=01 valid=01\n'),
               (-1,b'QX2 valid=01 kind=00000001\n'),
               (-1,b'QX2 valid=02\n'),
               (16,self.diag3()[16].replace(b'count=08',b'count=09')),
               (8,self.diag3()[8].replace(b'valid=01',b'valid=02'))]
        for index,bad in cases:
            replies=self.diag3();replies[index]=bad;sock=Socket(replies);out=io.StringIO()
            clock=Clock()
            with self.subTest(bad=bad[:40]), \
                 patch.object(capture.time,'monotonic',clock.monotonic), \
                 patch.object(capture.time,'sleep',clock.sleep), \
                 patch.object(capture.socket,'create_connection',return_value=sock) as connect:
                with self.assertRaises(ValueError):
                    capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',out,60,10)
                self.assertEqual(connect.call_count,1)
                self.assertNotIn(bad.decode().strip(),out.getvalue())

    def test_diag2_full_valid_event_and_exception_records(self):
        replies=self.replies()
        replies[8]=b'QE2 i=00 seq=01 valid=01 t=00000008 event=01 a=00 b=0000\n'
        replies[-1]=(b'QX2 valid=01 kind=00000001 fault_lr=00012340 spsr=00000013 '
                     b'cpsr=0000001B sp=0020FFF0 bank_lr=00012300 regs='+
                     b','.join([b'00000000']*13)+b' seal=12345678\n')
        out=io.StringIO()
        capture.collect(Socket(replies),'00:11:22:33:44:55',out,0,10)
        sample=json.loads(out.getvalue().splitlines()[-1])
        self.assertIn('valid=01',sample['qe0'])
        self.assertIn('seal=12345678',sample['qx'])

    def test_short_invalid_event_records_are_accepted(self):
        replies=self.diag3(count=7)
        replies[8]=b'QE3 i=00 seq=01 valid=00\n'
        out=io.StringIO()
        capture.collect(Socket(replies),'00:11:22:33:44:55',out,0,10)
        sample=json.loads(out.getvalue().splitlines()[-1])
        self.assertEqual(sample['qj7'],'QJ3 i=07 seq=01 valid=00')

    def test_incoherent_frozen_frames_or_missing_v3_seq_are_fatal(self):
        cases=[(8,b'QE3 i=00 valid=00\n'),(17,b'QJ3 i=00 valid=00\n'),
               (17,self.diag3()[17].replace(b'seq=01',b'seq=02')),
               (17,b'QJ3 i=00 seq=01 valid=00\n'),
               (20,self.diag3()[20]),
               (16,self.diag3()[16].replace(b'count=08',b'count=00'))]
        for index,bad in cases:
            replies=self.diag3(count=3) if index==20 else self.diag3()
            replies[index]=bad;sock=Socket(replies);out=io.StringIO();clock=Clock()
            with self.subTest(index=index,bad=bad[:40]), \
                 patch.object(capture.time,'monotonic',clock.monotonic), \
                 patch.object(capture.time,'sleep',clock.sleep), \
                 patch.object(capture.socket,'create_connection',return_value=sock) as connect:
                with self.assertRaises(ValueError):
                    capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',out,60,10)
                self.assertEqual(connect.call_count,1)
                self.assertEqual(json.loads(out.getvalue().splitlines()[-1])['error'],'ValueError')

    def test_short_frozen_frame_retains_valid_prefix_and_invalid_tail(self):
        out=io.StringIO()
        capture.collect(Socket(self.diag3(count=3)),'00:11:22:33:44:55',out,0,10)
        sample=json.loads(out.getvalue().splitlines()[-1])
        self.assertIn('valid=01',sample['qj2'])
        self.assertEqual(sample['qj3'],'QJ3 i=03 seq=01 valid=00')
        self.assertEqual(sample['qj7'],'QJ3 i=07 seq=01 valid=00')

    def test_only_legacy_qe2_accepts_missing_sequence_on_invalid_entry(self):
        replies=self.replies();replies[8]=b'QE2 i=00 valid=00\n';out=io.StringIO()
        capture.collect(Socket(replies),'00:11:22:33:44:55',out,0,10)
        self.assertEqual(json.loads(out.getvalue().splitlines()[-1])['qe0'],
                         'QE2 i=00 valid=00')

    def diag3(self, state='02', frozen='00000009', count=None):
        if count is None: count=8 if state=='02' else 0
        replies=self.replies('12.0.5-radio-diag3')[:-1]
        replies=[reply.replace(b'QE2',b'QE3') for reply in replies]
        event=(' seq=01 valid=01 t=00000008 event=01 a=00 b=0000 '
               'pc=00012345 origin=01 source=11 cmd=71 conn=01\n')
        for i in range(8):
            replies[8+i]=(f'QE3 i={i:02X}'+event).encode()
        replies.append((f'QG3 state={state} off_t=00000008 frozen_t={frozen} seq=01 '
                        f'count={count:02X} observer_source=02 observer_conn=01\n').encode())
        if state=='02':
            replies.extend((f'QJ3 i={i:02X}'+(event if i<count else
                           ' seq=01 valid=00\n')).encode() for i in range(8))
        return replies+[b'QX2 valid=00\n']

    def test_diag3_latched_frame_is_exported_once_per_connection(self):
        replies=self.diag3();second=self.diag3()[2:]
        second=[line for line in second if not line.startswith(b'QJ3')]
        sock=Socket(replies+second);clock=Clock();out=io.StringIO()
        with patch.object(capture.time,'monotonic',clock.monotonic), \
             patch.object(capture.time,'sleep',clock.sleep):
            capture.collect(sock,'00:11:22:33:44:55',out,5,5)
        records=[json.loads(line) for line in out.getvalue().splitlines()]
        self.assertIn('qj7',records[1]);self.assertNotIn('qj0',records[2])
        self.assertIn('pc=00012345 origin=01 source=11 cmd=71 conn=01',records[1]['qj7'])
        self.assertEqual(sock.sent.count(b'qg\n'),2)
        self.assertEqual(sock.sent.count(b'qj0\n'),1)

    def test_diag3_unlatched_does_not_export_frozen_ring(self):
        sock=Socket(self.diag3(state='00'));out=io.StringIO()
        capture.collect(sock,'00:11:22:33:44:55',out,0,5)
        self.assertIn(b'qg\n',sock.sent)
        self.assertNotIn(b'qj0\n',sock.sent)

    def test_changed_frozen_identity_exports_again(self):
        sock=Socket(self.diag3()+self.diag3(frozen='0000000A')[2:])
        clock=Clock()
        with patch.object(capture.time,'monotonic',clock.monotonic), \
             patch.object(capture.time,'sleep',clock.sleep):
            capture.collect(sock,'00:11:22:33:44:55',io.StringIO(),5,5)
        self.assertEqual(sock.sent.count(b'qj7\n'),2)

    def test_transient_connect_failure_then_success(self):
        clock=Clock();sock=Socket(self.replies('12.0.4-radio-diag')[:7]);out=io.StringIO()
        def connect(*args,**kwargs):
            if clock.now==0: raise OSError('secret')
            clock.now=9
            return sock
        with patch.object(capture.time,'monotonic',clock.monotonic), \
             patch.object(capture.time,'sleep',clock.sleep):
            capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',out,10,10,
                                connector=connect)
        self.assertIn('QD1',out.getvalue());self.assertNotIn('secret',out.getvalue())
        self.assertEqual(clock.now,10)

    def test_malformed_or_oversize_reply_never_reconnects(self):
        for reply in (b'QG3 malformed\n', b'x'*32769):
            sock=Socket(self.diag3()[:16]+[reply]);out=io.StringIO()
            with self.subTest(reply=reply[:20]), \
                 patch.object(capture.socket,'create_connection',return_value=sock) as connect:
                with self.assertRaises(ValueError):
                    capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',out,10,10)
                self.assertEqual(connect.call_count,1)

    def test_disk_sync_failure_does_not_reconnect(self):
        with tempfile.TemporaryFile(mode='w+',encoding='utf-8') as output, \
             patch('os.fsync',side_effect=OSError('disk failure')), \
             patch.object(capture.socket,'create_connection') as connect:
            with self.assertRaises(OSError):
                capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',output,10,10)
            connect.assert_not_called()

    def test_reconnect_reverifies_identity_and_replays_frozen_frame(self):
        clock=Clock();first=Socket(self.diag3());second=Socket(self.diag3())
        connections=iter([first,second]);out=io.StringIO()
        def connect(*args,**kwargs):
            sock=next(connections)
            if sock is second: clock.now=19
            return sock
        with patch.object(capture.time,'monotonic',clock.monotonic), \
             patch.object(capture.time,'sleep',clock.sleep):
            capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',out,20,10,
                                connector=connect)
        self.assertEqual(second.sent[:2],[b'V\n',b'Rim\n'])
        self.assertIn(b'qj7\n',second.sent)
        records=[json.loads(line) for line in out.getvalue().splitlines()]
        samples=[row for row in records if 'qj7' in row]
        self.assertEqual([row['connection'] for row in samples],[1,2])
        self.assertTrue(any(row.get('event')=='disconnect' for row in records))

    def test_wrong_mac_after_disconnect_is_fatal_before_sampling(self):
        clock=Clock();first=Socket(self.replies()[:3]);wrong=self.replies()
        wrong[1]=b'00:11:22:33:44:66\n';second=Socket(wrong)
        connections=iter([first,second]);out=io.StringIO()
        with patch.object(capture.time,'monotonic',clock.monotonic), \
             patch.object(capture.time,'sleep',clock.sleep):
            with self.assertRaisesRegex(ValueError,'identity'):
                capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',out,60,10,
                                    connector=lambda *a,**kw: next(connections))
        self.assertEqual(second.sent,[b'V\n',b'Rim\n'])
        self.assertNotIn('00:11:22:33:44:66',out.getvalue())

    def test_retry_backoff_shares_original_deadline(self):
        clock=Clock();out=io.StringIO();attempts=[]
        def fail(*args,**kwargs): attempts.append(clock.now);raise TimeoutError('secret')
        with patch.object(capture.time,'monotonic',clock.monotonic), \
             patch.object(capture.time,'sleep',clock.sleep):
            capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',out,200,10,
                                connector=fail)
        self.assertEqual(clock.delays,[5,10,20,40,60,60,5])
        self.assertEqual(attempts,[0,5,15,35,75,135,195])
        self.assertNotIn('secret',out.getvalue())

    def test_deadline_does_not_start_another_sample(self):
        clock=Clock();sock=Socket(self.replies('12.0.4-radio-diag')[:7])
        with patch.object(capture.time,'monotonic',clock.monotonic), \
             patch.object(capture.time,'sleep',clock.sleep):
            capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',io.StringIO(),5,10,
                                connector=lambda *a,**kw:sock)
        self.assertEqual(sock.sent.count(b't\n'),1)

    def test_deadline_in_sample_preserves_partial_record_without_retry(self):
        clock=Clock()
        class ExpiringSocket(Socket):
            def recv(self,size):
                reply=super().recv(size)
                if reply.startswith(b'C35'):clock.now=10
                return reply
        sock=ExpiringSocket(self.replies());out=io.StringIO()
        with patch.object(capture.time,'monotonic',clock.monotonic), \
             patch.object(capture.time,'sleep',clock.sleep):
            capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',out,10,10,
                                connector=lambda *a,**kw:sock)
        row=json.loads(out.getvalue().splitlines()[-1])
        self.assertEqual(row['event'],'deadline')
        self.assertEqual(row['ticks'],'00000010')
        self.assertNotIn(b'C3A\n',sock.sent)

    def test_output_failure_after_verified_identity_is_not_retryable(self):
        sock=Socket(self.replies())
        with tempfile.TemporaryFile(mode='w+',encoding='utf-8') as output, \
             patch('os.fsync',side_effect=[None,None,OSError('disk failure')]), \
             patch.object(capture.socket,'create_connection',return_value=sock) as connect:
            with self.assertRaises(OSError):
                capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',output,10,10)
            self.assertEqual(connect.call_count,1)

    def test_terminal_size_record_cannot_be_written_twice(self):
        out=io.StringIO();sink=capture.CaptureOutput(out,1024)
        with self.assertRaises(ValueError):sink.write({'data':'x'*1000})
        before=out.getvalue()
        with self.assertRaises(ValueError):sink.error('sample',ValueError())
        self.assertEqual(out.getvalue(),before)

    def test_repeated_connect_errors_share_cap_and_stop(self):
        clock=Clock();out=io.StringIO()
        with patch.object(capture.time,'monotonic',clock.monotonic), \
             patch.object(capture.time,'sleep',clock.sleep):
            with self.assertRaisesRegex(ValueError,'size'):
                capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',out,3600,10,
                                    max_bytes=1024,connector=lambda *a,**kw: (_ for _ in ()).throw(TimeoutError()))
        self.assertLessEqual(len(out.getvalue().encode()),1024)
        rows=[json.loads(line) for line in out.getvalue().splitlines()]
        self.assertEqual(sum(row.get('error')=='size_limit' for row in rows),1)

    def replies(self, version='12.0.4-radio-diag2'):
        return [f'V {version} CUBe\n'.encode(), b'00:11:22:33:44:55\n',
                b'00000010\n', b'C35 = 01 / 1\n', b'C3A = 00 / 0\n',
                b'C3B = 00 / 0\n', QD, QL,
                *[f'QE2 i={i:02X} seq=00 valid=00\n'.encode() for i in range(8)], b'QX2 valid=00\n']

    def test_diag2_full_snapshot_fragmented_and_coalesced(self):
        data=b''.join(self.replies())
        sock=Socket([data[:11], data[11:29], data[29:]])
        out=io.StringIO()
        capture.collect(sock,'00:11:22:33:44:55',out,0,5)
        sample=json.loads(out.getvalue().splitlines()[-1])
        self.assertEqual(sock.sent[-11:], [b'qd\n', b'ql\n',
                         *[f'qe{i}\n'.encode() for i in range(8)], b'qx\n'])
        self.assertEqual(sample['qe7'], 'QE2 i=07 seq=00 valid=00')
        self.assertEqual(sample['qx'], 'QX2 valid=00')

    def test_identity_failure_records_no_unverified_identity(self):
        sock=Socket(self.replies())
        out=io.StringIO()
        with self.assertRaises(ValueError):
            capture.collect(sock,'00:11:22:33:44:66',out,0,5)
        error=json.loads(out.getvalue())
        self.assertEqual(error['stage'], 'identity')
        self.assertNotIn('00:11', out.getvalue())
        self.assertNotIn('CUBe', out.getvalue())
        self.assertEqual(sock.sent, [b'V\n',b'Rim\n'])

    def test_initial_connection_failure_is_recorded(self):
        with tempfile.TemporaryDirectory() as directory:
            path=capture.Path(directory)/'capture.jsonl'
            with patch('sys.argv', ['capture','--host','example.invalid','--expect-mac',
                       '00:11:22:33:44:55','--out',str(path),'--duration','0']), \
                 patch.object(capture.socket,'create_connection',side_effect=OSError('private host')):
                with self.assertRaises(OSError): capture.main()
            record=json.loads(path.read_text().splitlines()[-1])
            self.assertEqual(record['stage'],'connect')
            self.assertNotIn('private host',path.read_text())

    def test_capture_is_fsynced_after_identity_and_each_sample(self):
        with tempfile.TemporaryFile(mode='w+', encoding='utf-8') as output:
            with patch('os.fsync') as sync:
                capture.collect(Socket(self.replies()),'00:11:22:33:44:55',output,0,5)
            self.assertEqual(sync.call_count,2)

    def test_disconnect_preserves_partial_sample_and_fsyncs_error(self):
        with tempfile.TemporaryFile(mode='w+', encoding='utf-8') as output:
            sock=Socket(self.replies()[:4])
            with patch('os.fsync') as sync:
                with self.assertRaises(ConnectionError):
                    capture.collect(sock,'00:11:22:33:44:55',output,0,5)
            output.seek(0)
            sample=json.loads(output.readlines()[-1])
            self.assertEqual(sample['ticks'],'00000010')
            self.assertEqual(sample['stage'],'sample')
            self.assertEqual(sample['error'],'ConsoleDisconnected')
            self.assertEqual(sync.call_count,2)

    def test_extended_allowlist_has_no_index_or_command_escape(self):
        sock=Socket([])
        for command in ('qe8','qe-1','qx clear','Zr','en','qd\nZr'):
            with self.subTest(command=command), self.assertRaises(ValueError):
                capture.query(sock,command,lambda line: True)
        self.assertEqual(sock.sent,[])

    def test_cli_rejects_non_integer_or_out_of_bounds_before_connect(self):
        with patch.object(capture.socket,'create_connection') as connect, \
             patch('sys.stderr',io.StringIO()):
            for flag,value in [('--interval','NaN'),('--interval','-1'),
                               ('--duration','259201'),('--duration','2.5'),
                               ('--max-bytes','33554433'),('--max-bytes','-1')]:
                with self.subTest(flag=flag,value=value), \
                     patch('sys.argv',['capture','--host','example.invalid','--expect-mac',
                          '00:11:22:33:44:55','--out','unused.jsonl',flag,value]), \
                     self.assertRaises(SystemExit):
                    capture.main()
            connect.assert_not_called()

    def test_size_cap_records_terminal_error_and_stops(self):
        replies=self.replies()
        out=io.StringIO();sock=Socket(replies)
        with self.assertRaisesRegex(ValueError,'size'):
            capture.collect(sock,'00:11:22:33:44:55',out,0,5,max_bytes=1200)
        self.assertLessEqual(len(out.getvalue().encode()),1200)
        self.assertEqual(json.loads(out.getvalue().splitlines()[-1])['error'],'size_limit')

    def test_extended_duration_and_strict_integer_bounds(self):
        for duration,interval in [(-1,5),(259201,5),(float('nan'),5),(0,5.5),(0,-5)]:
            with self.subTest(duration=duration, interval=interval):
                sock=Socket([])
                with self.assertRaises(ValueError):
                    capture.collect(sock,'00:11:22:33:44:55',io.StringIO(),duration,interval)
                self.assertEqual(sock.sent,[])
        # A long finite session is accepted, without waiting or touching a network.
        now=[0]
        def finish_wait(delay): now[0]=300000
        with patch.object(capture.time,'monotonic',side_effect=lambda: now[0]), \
             patch.object(capture.time,'sleep',finish_wait):
            capture.run_capture('example.invalid',2323,'00:11:22:33:44:55',
                                io.StringIO(),259200,5,connector=lambda *a,**kw:
                                Socket(self.replies('12.0.4-radio-diag')))

    def test_identity_mismatch_stops_before_sampling(self):
        sock=Socket([b'V 12.0.4-radio-diag CUBe\r\n',b'00:11:22:33:44:55\r\n'])
        with self.assertRaisesRegex(ValueError,'identity'):
            capture.collect(sock,'00:11:22:33:44:66',io.StringIO(),0,5)
        self.assertEqual(sock.sent,[b'V\n',b'Rim\n'])

    def test_baseline_never_sends_debug_or_reset(self):
        sock=Socket([b'V 12.0.3-roadmap-dev CUBe\n',b'00:11:22:33:44:55\n',
                     b'00000010\n',b'C35 = 01 / 1\n',b'C3A = 00 / 0\n',b'C3B = 00 / 0\n'])
        out=io.StringIO();capture.collect(sock,'00:11:22:33:44:55',out,0,5)
        self.assertEqual(sock.sent,[b'V\n',b'Rim\n',b't\n',b'C35\n',b'C3A\n',b'C3B\n'])
        self.assertIn('roadmap-dev',out.getvalue())

    def test_diagnostic_snapshot_and_allowlist(self):
        sock=Socket([b'V 12.0.4-radio-diag CUBe\n',b'00:11:22:33:44:55\n',
                     b'00000010\n',b'C35 = 01 / 1\n',b'C3A = 00 / 0\n',b'C3B = 00 / 0\n',
                     b'Z112233\r\n'+QD])
        out=io.StringIO();capture.collect(sock,'00:11:22:33:44:55',out,0,5)
        self.assertEqual(sock.sent[-1],b'qd\n');self.assertIn('QD1',out.getvalue())
        with self.assertRaises(ValueError): capture.query(sock,'Zr',lambda line: True)
        self.assertNotIn(b'Zr\n',sock.sent)

    def test_closed_and_unbounded_reply_fail(self):
        with self.assertRaises(ConnectionError): capture.query(Socket([]),'V',lambda line: False)
        with self.assertRaises(ValueError): capture.query(Socket([b'x'*32769]),'V',lambda line: False)

if __name__=='__main__': unittest.main()
