import struct
import unittest
from decode_cube_crash import decode

def record(kind=3, status=0x13):
    words=list(range(13))+[0x110108,status,0x1b if kind==1 else 0x17,0x20ff40,0x110200,kind]
    seal=0x43524432
    for word in words: seal^=word
    return struct.pack('<20I',*words,seal)

class CrashTests(unittest.TestCase):
    def test_data_abort_pc_and_registers(self):
        value=decode(record());self.assertEqual(value['instruction_address'],'0x00110100')
        self.assertEqual(value['registers']['r12'],'0x0000000C')
    def test_undefined_thumb_pc(self):
        self.assertEqual(decode(record(1,0x33))['instruction_address'],'0x00110106')
    def test_prefetch_pc(self):
        self.assertEqual(decode(record(2))['instruction_address'],'0x00110104')
    def test_invalid_length_checksum_and_kind(self):
        for data in (b'',record()[:-1],bytes(80),record(4),bytes([record()[0]^1])+record()[1:]):
            with self.subTest(data=data[:4]),self.assertRaises(ValueError):decode(data)

if __name__=='__main__':unittest.main()
