"""Exercise profile switches with fake tools; no ARM, secrets or hardware."""
import json
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import time
import unittest


@unittest.skipUnless(shutil.which('make'), 'GNU make is not available')
class DiagnosticMakeTests(unittest.TestCase):
    def test_application_profiles_rebuild_c_and_assembly_without_leaking_diagnostics(self):
        source=Path(__file__).resolve().parents[1]/'Devices/CUBe/Makefile'
        with tempfile.TemporaryDirectory(prefix='cube-profile-make-') as folder:
            root=Path(folder);board=root/'Devices/CUBe';board.mkdir(parents=True)
            shutil.copyfile(source,board/'Makefile')
            for name,text in {
                'Devices/modern-gcc.mk':'# fixture\n',
                'Devices/CUBe/Make.conf':'SRCS := sample.c\nifeq ($(DIAGNOSTICS),1)\nTHUMBSRCS += diagnostics.c\nendif\n',
                'Devices/CUBe/sample.c':'fixture source\n',
                'Devices/CUBe/diagnostics.c':'fixture diagnostic source\n',
                'at91lib/board_cstartup.S':'fixture startup\n',
                'version.h':'fixture metadata\n',
                'Devices/CUBe/CUBE_BL_flash.lds':'fixture linker\n',
                'Devices/CUBe/fake.py':(
                    'import json,pathlib,sys\n'
                    'args=sys.argv[1:]\n'
                    'with open("commands.jsonl","a") as f:f.write(json.dumps(args)+"\\n")\n'
                    'p=pathlib.Path(args[args.index("-o")+1]);p.parent.mkdir(parents=True,exist_ok=True);p.write_text("fixture")\n'),
                'scripts/build_metadata.py':(
                    'import pathlib,sys\n'
                    'p=pathlib.Path(sys.argv[sys.argv.index("--output-header")+1]);s="fixture metadata\\n"\n'
                    'if not p.exists() or p.read_text()!=s:p.write_text(s)\n'),
            }.items():
                p=root/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_text(text)
            fake='"'+sys.executable.replace('\\','/')+'" fake.py'
            options=['CC='+fake+' compile','LD='+fake+' link','SIZE=echo','PYTHON='+sys.executable,
                     'OUTPUT=CUBE_BL','LINK=CUBE_BL','OBJDIR=obj','CUBE_BL.elf']
            def invoke(*args):
                result=subprocess.run(['make','--no-print-directory',*options,*args],cwd=board,capture_output=True,text=True)
                self.assertEqual(result.returncode,0,result.stdout+result.stderr)
                return [json.loads(x) for x in (board/'commands.jsonl').read_text().splitlines()]
            first=invoke('AUTO_RECOVERY=1')
            self.assertTrue(any('-DCUBE_AUTO_RECOVERY=1' in x for x in first if x[0]=='compile'))
            self.assertFalse(any('-DCUBE_DIAGNOSTICS=1' in x for x in first))
            self.assertTrue(any('-Wl,--defsym,CUBE_WATCHDOG_GUARD=1' in x for x in first))
            self.assertEqual(invoke('AUTO_RECOVERY=1'),first)
            time.sleep(1.05)
            enabled=invoke('AUTO_RECOVERY=1','DIAGNOSTICS=1','INCIDENT_PAGE=64','RECOVERY_STAGE_PAGE=128')[len(first):]
            c=[x for x in enabled if x[0]=='compile']
            self.assertTrue(any(any(s.endswith('sample.c') for s in x) for x in c))
            self.assertTrue(any(any(s.endswith('diagnostics.c') for s in x) for x in c))
            self.assertTrue(all('-DCUBE_DIAGNOSTICS=1' in x for x in c))
            self.assertTrue(any(any(s.endswith('board_cstartup.S') for s in x) for x in c))
            self.assertTrue(any('-Wl,--defsym,CUBE_RETENTION=1' in x for x in enabled))
            time.sleep(1.05)
            old_count=len(first)+len(enabled)
            disabled=invoke('AUTO_RECOVERY=1','DIAGNOSTICS=0')[old_count:]
            self.assertTrue(any(x[0]=='compile' for x in disabled))
            self.assertFalse(any('-DCUBE_DIAGNOSTICS=1' in x for x in disabled))
            self.assertFalse(any('diagnostics.thumb.o' in s for x in disabled if x[0]=='link' for s in x))
            for invalid_options in (['DIAGNOSTICS=2'],['DIAGNOSTICS=0','RADIO_DIAGNOSTICS=1']):
                invalid=subprocess.run(['make','--no-print-directory',*options,*invalid_options],cwd=board,capture_output=True,text=True)
                self.assertNotEqual(invalid.returncode,0)


if __name__=='__main__':unittest.main()
