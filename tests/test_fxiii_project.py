"""Round trip FX III through the firmware's companion reader and writer."""
import json
from pathlib import Path
import subprocess
import tempfile
import unittest

from test_projects import host_writer
from test_sample_services import HOST_CXX


@unittest.skipUnless(HOST_CXX, 'No working host C++ compiler')
class SendProject(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.temp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(cls.temp.cleanup)
        root = Path(cls.temp.name)
        flags = ('-DOPXY_FXIII',)
        cls.writer = host_writer(root, 'project_companion.cpp', flags)
        cls.reader = host_writer(root, 'project_load.cpp', flags)

    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.song = Path(folder.name) / 'workspace.xy'
        self.side = self.song.with_suffix('.oxy')
        subprocess.run([self.writer, self.song, '1'], check=True)
        self.doc = json.loads(self.side.read_bytes())
        self.state = self.doc['sections']['open-xy.fxiii']

    def load(self, success='1'):
        self.side.write_text(json.dumps(self.doc))
        return subprocess.check_output([self.reader, self.song, success], text=True).strip()

    def test_exact_controls(self):
        self.assertEqual(self.state, dict(version=1, enabled=True, effect='reverb',
                                         parameters=[0, 1, 123456789, 2147483647]))
        self.assertEqual(self.load(), 'reverb 1 0 1 123456789 2147483647')
        self.state['enabled'] = False
        self.assertEqual(self.load(), 'reverb 0 0 1 123456789 2147483647')

    def test_binding_and_load(self):
        self.assertEqual(self.load('0'), '')
        self.song.write_bytes(bytes(5000))
        self.assertEqual(self.load(), '')

    def test_missing_or_invalid(self):
        sections = self.doc['sections']
        del sections['open-xy.fxiii']
        self.assertEqual(self.load(), '')
        for patch in (dict(version=2), dict(enabled=1), dict(effect=''), dict(effect='a\x00b'),
                      dict(parameters=[0]*3), dict(parameters=[1]*5), dict(parameters=[0, 0, -1, 0]),
                      dict(parameters=[1, 2, 3, 2147483648]), dict(parameters=[0.25, 1, 2, 3])):
            with self.subTest(patch=patch):
                sections['open-xy.fxiii'] = dict(self.state, **patch)
                self.assertEqual(self.load(), '')
