"""tools/cheats.py on the game's main (build/v130/exefs, skipped without it): a cheat file with a heading, a data cheat,
a code cheat, a restore and a button cheat goes through the tool, and the patch file it writes loads in recomp/patches.py.

Run: .venv/Scripts/python tests/cheats_test.py
"""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tools'))
sys.path.insert(0, str(ROOT / 'recomp'))
import cheats  # noqa: E402
import layout  # noqa: E402
import patches  # noqa: E402

EXEFS = ROOT / 'build' / 'v130' / 'exefs'


def first_add(m):
    """Offset of the first `add xN, xN, #imm` in main's .text (no flags, any value: a nop can replace it)."""
    start, size = m.text
    for off in range(start, start + size, 4):
        w = m.word(off)
        if w & 0xFF800000 == 0x91000000 and w & 0x1F == (w >> 5) & 0x1F and w & 0x1F != 31:
            return off
    raise AssertionError('no add in main')


@unittest.skipUnless((EXEFS / 'main').is_file(), 'needs build/v130/exefs/main')
class CheatsTest(unittest.TestCase):
    def test_file(self):
        m = cheats.Main(EXEFS / 'main')
        a = first_add(m)
        orig = m.word(a)
        hi, lo = a >> 32, a & 0xFFFFFFFF
        text = (f'[Group]\n\n'
                f'[Data]\n04100000 00001000 0000270F\n\n'
                f'[Code]\n040000{hi:02X} {lo:08X} D503201F\n\n'
                f'[Restore]\n040000{hi:02X} {lo:08X} {orig:08X}\n\n'
                f'[Key]\n80000040\n040000{hi:02X} {lo:08X} D503201F\n21000000\n040000{hi:02X} {lo:08X} {orig:08X}\n'
                f'20000000\n')
        with tempfile.TemporaryDirectory() as tmp:
            tmp = Path(tmp)
            bid = cheats.build_id(EXEFS / 'main')
            (tmp / 'mods' / 'Mine' / 'cheats').mkdir(parents=True)
            (tmp / 'mods' / 'Mine' / 'cheats' / f'{bid.lower()}.txt').write_text(text, encoding='utf-8')
            out, status = tmp / 'patches.txt', tmp / 'cheats.status'
            subprocess.run([sys.executable, str(ROOT / 'tools' / 'cheats.py'), '--exefs', str(EXEFS), '--mods',
                            str(tmp / 'mods'), '--patches', str(ROOT / 'recomp' / 'patches-v130.txt'), '--out',
                            str(out), '--status', str(status)], check=True, capture_output=True)
            kinds = [line.split('\t')[2] for line in status.read_text(encoding='utf-8').splitlines()]
            self.assertEqual(kinds, ['heading', 'data', 'code', 'restore', 'key'])
            key = cheats.fnv(b'Mine/Code')
            body = out.read_text(encoding='utf-8')
            self.assertIn(f'set cheat_{key.lower()} ACR_CHEAT_{key} 0', body)
            self.assertIn(f'site cheat_{key.lower()} main {a:x} {orig:08x} d503201f', body)
            table = patches.load(out, layout.layout(EXEFS))
            self.assertTrue(any(s[0] == f'cheat_{key.lower()}' for s in table.sets))


if __name__ == '__main__':
    unittest.main()
