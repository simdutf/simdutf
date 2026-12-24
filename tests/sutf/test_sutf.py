#!/usr/bin/env python3
"""Tests for the sutf command-line tool. Usage: python test_sutf.py <sutf>"""

import os
import subprocess
import sys
import tempfile
import unittest

SUTF = None
CHUNK_SIZE = 65536

ENCODINGS = {
    'UTF-8': 'utf-8',
    'UTF-16LE': 'utf-16-le',
    'UTF-16BE': 'utf-16-be',
    'UTF-32LE': 'utf-32-le',
}

# sutf leaves these to the simdutf functions that check their input.
PAIRS = [(f, t) for f in ENCODINGS for t in ENCODINGS if f != t]
CHECKED_PAIRS = [(f, t) for f, t in PAIRS
                 if not (f.startswith('UTF-16') and t.startswith('UTF-16'))]

INVALID = {
    'UTF-8': [b'\xff', b'\xc3', b'\xf0\x9f\x98', b'\x80'],
    'UTF-16LE': [b'\x3d\xd8', b'\x00\xde'],
    'UTF-16BE': [b'\xd8\x3d', b'\xde\x00'],
    'UTF-32LE': [b'\x3d\xd8\x00\x00', b'\x00\x00\x11\x00'],
}


class SutfTest(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.addCleanup(self.dir.cleanup)

    def path(self, name):
        return os.path.join(self.dir.name, name)

    def convert(self, source, target, *inputs):
        names = []
        for i, data in enumerate(inputs):
            names.append(self.path(f'input{i}'))
            with open(names[-1], 'wb') as f:
                f.write(data)
        output = self.path('output')
        r = subprocess.run([SUTF, '-f', source, '-t', target, '-o', output]
                           + names, stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, timeout=60)
        with open(output, 'rb') as f:
            return r.returncode, f.read(), r.stderr

    def check(self, source, target, text, *cuts):
        data = text.encode(ENCODINGS[source])
        cuts = [0, *cuts, len(data)]
        inputs = [data[a:b] for a, b in zip(cuts, cuts[1:])]
        code, output, error = self.convert(source, target, *inputs)
        self.assertEqual(error, b'')
        self.assertEqual(code, 0)
        self.assertTrue(output == text.encode(ENCODINGS[target]))

    def test_empty(self):
        for source, target in PAIRS:
            with self.subTest(source=source, target=target):
                self.check(source, target, '')

    def test_characters_across_chunks(self):
        for source, target in PAIRS:
            for character in ('\u00e9', '\u9999', '\U0001f600'):
                size = len(character.encode(ENCODINGS[source]))
                count = 2 * CHUNK_SIZE // size + 5
                for before in range(5):
                    with self.subTest(source=source, target=target,
                                      character=character, before=before):
                        self.check(source, target,
                                   'a' * before + character * count + 'z')

    def test_characters_across_files(self):
        for source, target in PAIRS:
            text = 'a\U0001f600\u9999\u00e9' * 20000
            size = len(text.encode(ENCODINGS[source]))
            for cut in list(range(20)) + [CHUNK_SIZE - 2, CHUNK_SIZE,
                                          CHUNK_SIZE + 2]:
                with self.subTest(source=source, target=target, cut=cut):
                    self.check(source, target, text, cut, size - cut)

    def check_failure(self, source, target, *inputs):
        code, output, error = self.convert(source, target, *inputs)
        self.assertEqual(code, 1)
        self.assertIn(b'Could not convert', error)
        self.assertIn(b'input', error)
        # A chunk can hold the content of several files.
        self.assertEqual(b'input files' in error, len(inputs) > 1)
        return output

    def test_invalid_at_the_end(self):
        for source, target in CHECKED_PAIRS:
            a = 'a'.encode(ENCODINGS[source])
            for invalid in INVALID[source]:
                for count in (0, 1, 100, CHUNK_SIZE // len(a) - 1,
                              CHUNK_SIZE // len(a), CHUNK_SIZE):
                    with self.subTest(source=source, target=target,
                                      invalid=invalid, count=count):
                        self.check_failure(source, target, a * count + invalid)

    def test_invalid_before_other_files(self):
        for source, target in CHECKED_PAIRS:
            encoding = ENCODINGS[source]
            for invalid in INVALID[source]:
                with self.subTest(source=source, target=target,
                                  invalid=invalid):
                    self.check_failure(source, target, invalid,
                                       'valid'.encode(encoding), b'')

    def test_invalid_before_the_end(self):
        for source, target in CHECKED_PAIRS:
            encoding = ENCODINGS[source]
            a = 'a'.encode(encoding)
            for invalid in INVALID[source]:
                with self.subTest(source=source, target=target,
                                  invalid=invalid):
                    output = self.check_failure(
                        source, target, invalid + a * 2 * CHUNK_SIZE,
                        'second'.encode(encoding), 'third'.encode(encoding))
                    self.assertEqual(output, b'')


if __name__ == '__main__':
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    SUTF = os.path.abspath(sys.argv.pop(1))
    unittest.main()
