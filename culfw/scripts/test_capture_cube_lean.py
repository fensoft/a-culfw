import io
import json
import socket
import time
import unittest
from unittest.mock import patch

import capture_cube_radio as base
import capture_cube_lean as lean
import test_capture_cube_radio as fixtures
from test_capture_cube_radio import QD, QL, Socket, Clock


class LeanCaptureTests(unittest.TestCase):
    def test_idle_wait_drains_input_and_retains_partial_line(self):
        left, right = socket.socketpair()
        try:
            console = lean.Console(left, deadline=time.monotonic()+1, gap=0)
            right.sendall(b'Z012345\r\nZpartial')
            console.idle_until(time.monotonic()+0.03)
            self.assertEqual(console.pending, b'Zpartial')
            self.assertEqual(console.background_bytes, 17)
            left.setblocking(False)
            with self.assertRaises(BlockingIOError):
                left.recv(1)
        finally:
            left.close(); right.close()

    def test_idle_wait_rejects_unbounded_partial_data(self):
        left, right = socket.socketpair()
        try:
            console=lean.Console(left,deadline=time.monotonic()+1,gap=0)
            right.sendall(b'X'*513)
            with self.assertRaises(ValueError):
                console.idle_until(time.monotonic()+0.03)
        finally:
            left.close();right.close()

    def test_idle_disconnect_is_retryable(self):
        left,right=socket.socketpair();right.close()
        try:
            with self.assertRaises(base.ConsoleDisconnected):
                lean.Console(left,gap=0).idle_until(time.monotonic()+1)
        finally:left.close()

    def test_deadline_is_not_extended_by_idle_wait(self):
        left,right=socket.socketpair()
        try:
            started=time.monotonic()
            console=lean.Console(left,deadline=started+0.03,gap=0)
            with self.assertRaises(base.CaptureDeadline):console.idle_until(started+10)
            self.assertLess(time.monotonic()-started,0.5)
        finally:left.close();right.close()

    def test_query_is_spaced_and_one_command_at_a_time(self):
        sock=Socket([b'00000001\n',b'00000002\n'])
        console=lean.Console(sock,gap=0.5)
        waits=[]
        with patch.object(console,'idle_until',side_effect=waits.append),patch.object(lean.time,'monotonic',return_value=10):
            self.assertEqual(console.query('t',lambda s:len(s)==8),'00000001')
            self.assertEqual(console.query('t',lambda s:len(s)==8),'00000002')
        self.assertEqual(waits,[0,10.5])
        self.assertEqual(sock.sent,[b't\n',b't\n'])

    def test_recovery_trigger_and_unobserved_delta_are_explicit(self):
        qd=QD.decode().strip();ql=QL.decode().strip()
        old=lean.signature(qd,ql)
        self.assertFalse(lean.details_needed(old,old))
        new=lean.signature(qd.replace('attempts=00000000','attempts=00000003'),ql)
        self.assertTrue(lean.details_needed(old,new))
        self.assertEqual(lean.recovery_delta(old,new),3)
        self.assertTrue(lean.details_needed(old,lean.signature(qd,ql.replace('guard=00','guard=01'))))
        self.assertTrue(lean.details_needed(old,lean.signature(qd.replace('mode=03','mode=00'),ql)))
        self.assertTrue(lean.details_needed(dict(old,rx_dropped=0),dict(old,rx_dropped=1)))

    def test_pipeline_counter_schema_is_strict(self):
        line='QR1 '+' '.join(key+'=00000000' for key in ('t','frames','invalid','crc','dropped','ack_busy','highwater','queued','max_gap','max_wait'))
        self.assertIsNotNone(base.QR.fullmatch(line))
        self.assertIsNone(base.QR.fullmatch(line.replace('queued=00000000','queued=oops')))
        self.assertIn('qr',base.COMMANDS)

    def test_rxpipe_capture_reads_new_counters_only_for_that_firmware(self):
        fixture=fixtures.CaptureTests();old=fixture.diag3(state='00')
        qr=('QR1 '+' '.join(key+'=00000000' for key in ('t','frames','invalid','crc','dropped','ack_busy','highwater','queued','max_gap','max_wait'))+'\n').encode()
        replies=[b'V v12.2.0 CUBe (Diagnostics: 4) (RX pipeline: 1)\n',b'00:11:22:33:44:55\n',QD,QL,qr]
        replies.extend(next(x for x in old if x.startswith(f'QE3 i={i:02X}'.encode())) for i in range(8))
        replies.extend([b'QX2 valid=00\n',next(x for x in old if x.startswith(b'QG3')),fixture.journal_status(sequence=0)])
        sock=Socket(replies);out=io.StringIO()
        with patch.object(lean.Console,'idle_until'):
            lean.collect(sock,'00:11:22:33:44:55',base.CaptureOutput(out),0,60)
        self.assertIn(b'qr\n',sock.sent)
        self.assertNotIn(b'qs\n',sock.sent)
        self.assertEqual(json.loads(out.getvalue().splitlines()[-1])['qr'],qr.decode().strip())

    def test_journal_export_can_be_limited_without_marking_other_slots_done(self):
        fixture=fixtures.CaptureTests()
        status=fixture.journal_status().replace(b'00000001,00000000',b'00000001,00000002',1)
        sock=Socket([status,*fixture.journal_replies(),status])
        slots={};out=io.StringIO()
        base.collect_journal(base.Console(sock),base.CaptureOutput(out),{},slots,('mac','version'),max_records=1)
        self.assertEqual(slots,{0:1})
        self.assertEqual(len([x for x in sock.sent if x.startswith(b'qh')]),8)
        self.assertEqual(json.loads(out.getvalue())['sequence'],1)

    def test_invalid_mac_stops_before_sample(self):
        sock=Socket([b'V 12.0.4-radio-diag4-tcpfix1 CUBe\n',b'00:11:22:33:44:55\n'])
        with patch.object(lean.Console,'idle_until'),self.assertRaises(ValueError):
            lean.collect(sock,'00:11:22:33:44:56',base.CaptureOutput(io.StringIO()),0,60)
        self.assertEqual(sock.sent,[b'V\n',b'Rim\n'])

    def test_seed_reuses_only_authenticated_matching_journal_records(self):
        import tempfile
        fixture=fixtures.CaptureTests()
        incident=dict(base.journal_record(fixture.journal_binary(),1),event='incident',slot=0,mac='mac',version='version')
        with tempfile.TemporaryDirectory() as folder:
            path=lean.Path(folder)/'prior.jsonl'
            path.write_text(json.dumps(incident)+'\n')
            sink=base.CaptureOutput(io.StringIO())
            self.assertEqual(lean.seed_journal(path,sink,'mac','version'),{0:1})
            self.assertEqual(lean.seed_journal(path,sink,'other','version'),{})
            self.assertEqual(len(sink.incident_ids),1)
            incident['raw_hex']='00'*256
            path.write_text(json.dumps(incident)+'\n')
            with self.assertRaises(ValueError):lean.seed_journal(path,sink,'mac','version')

    def test_steady_second_sample_omits_bulk_trace_and_keeps_original_deadline(self):
        fixture=fixtures.CaptureTests();old=fixture.diag3(state='00')
        zero=fixture.journal_status(sequence=0)
        replies=[b'V 12.0.4-radio-diag4-tcpfix1 CUBe\n',b'00:11:22:33:44:55\n',QD,QL,
                 *old[8:16],b'QX2 valid=00\n',old[16],zero,QD,QL,old[16],zero]
        # Locate event fixtures explicitly, independent of legacy sampling order.
        replies[4:12]=[next(x for x in old if x.startswith(f'QE3 i={i:02X}'.encode())) for i in range(8)]
        qg=next(x for x in old if x.startswith(b'QG3'))
        replies[13]=qg;replies[-2]=qg
        sock=Socket(replies);out=io.StringIO();clock=Clock()
        def wait(console,target):
            clock.now=max(clock.now,target)
            if console.deadline is not None and clock.now>=console.deadline:
                clock.now=console.deadline
                raise base.CaptureDeadline()
        with patch.object(lean.time,'monotonic',clock.monotonic),patch.object(lean.Console,'idle_until',wait):
            lean.collect(sock,'00:11:22:33:44:55',base.CaptureOutput(out),120,60,deadline=120)
        rows=[json.loads(x) for x in out.getvalue().splitlines()]
        samples=[x for x in rows if 'qd' in x]
        self.assertEqual(len(samples),2)
        self.assertTrue(samples[0]['detail_trigger'])
        self.assertFalse(samples[1]['detail_trigger'])
        self.assertEqual(sum(x.startswith(b'qe') for x in sock.sent),8)
        self.assertNotIn(b'C35\n',sock.sent)
        self.assertEqual(rows[-1]['event'],'deadline')
        self.assertEqual(clock.now,120)


if __name__=='__main__':unittest.main()
