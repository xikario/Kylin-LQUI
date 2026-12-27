"""Visible-text extraction without any native worker or office runtime."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'scripts'))
from rtf_text import visible_text


class RtfTextTests(unittest.TestCase):
    def test_visible_text_and_nested_destinations(self):
        self.assertEqual(visible_text(
            rb'{\rtf1{\fonttbl{\f0 Hidden;}}Hello {\b world}\par '
            rb'{\*\custom hidden}{\pict\bin3 {x}}{\field{\*\fldinst hidden}{\fldrslt Link}}\tab done}'),
            'Hello world\nLink\tdone')

    def test_literal_escapes_and_codepage(self):
        self.assertEqual(visible_text(rb"{\rtf1\ansi caf\'e9\~\{x\}\\\emdash end}"), 'café {x}\\—end')
        self.assertEqual(visible_text(rb"{\rtf1\ansicpg936 \'d6\'d0\'ce\'c4}"), '中文')

    def test_unicode_fallback_and_surrogate_pair(self):
        self.assertEqual(visible_text(rb'{\rtf1\uc2\u20013ab{\uc1\u25991?}\u-10179xy\u-8704zz}'), '中文😀')
        self.assertEqual(visible_text(rb'{\rtf1\uc0\u-10179}'), '\ufffd')

    def test_empty_truncated_and_malformed_input(self):
        self.assertEqual(visible_text(b''), '')
        self.assertEqual(visible_text(rb'{\rtf1}'), '')
        self.assertEqual(visible_text(b'{\\rtf1 truncated\\'), 'truncated')
        with self.assertRaisesRegex(ValueError, 'rtf_nesting_limit'):
            visible_text(b'{' * 257)
        with self.assertRaises(LookupError):
            visible_text(rb'{\rtf1\ansicpg99999 text}')
