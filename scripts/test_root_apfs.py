"""Integration checks with three local inputs from one build."""
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

if __package__:
    from . import root_apfs as root
else:
    import root_apfs as root


@unittest.skipUnless(__name__ == "__main__", "run directly with local miro images")
class RootTest(unittest.TestCase):
    def run_tool(self, *args, success=True):
        proc = subprocess.run([sys.executable, root.__file__, *args], capture_output=True)
        self.assertEqual(proc.returncode == 0, success, proc.stderr)

    def test_round_trip(self):
        with tempfile.TemporaryDirectory() as tmp:
            extracted = Path(tmp) / "root.apfs"
            original = raw.read_bytes()
            self.run_tool(boot, "-o", extracted, "--sha256", root.verify(original))
            self.assertEqual(extracted.read_bytes(), original)
            self.run_tool(standalone, "-o", extracted, success=False)
            self.run_tool(raw, "--sha256", "0" * 64, success=False)
            data, slot = root.payload(standalone.read_bytes())
            self.assertEqual(data[slot], original)
            # Synthetic byte change for a packaging test only. Never boot this.
            modified = original[:-1] + bytes([original[-1] ^ 1])
            extracted.write_bytes(modified)
            out = Path(tmp) / "test.bin"
            self.run_tool(boot, "--replace", extracted, "-o", out, success=False)
            self.run_tool(standalone, "--replace", extracted, "-o", out)
            self.assertEqual(out.read_bytes(), data[:slot.start] + modified + data[slot.stop:])

    def test_bad_inputs(self):
        with self.assertRaises(ValueError):
            root.payload(standalone.read_bytes()[:-1])
        with self.assertRaises(ValueError):
            root.verify(bytes(root.ROOT_SIZE))
        with self.assertRaises(ValueError):
            root.verify(bytes(8) + raw.read_bytes()[8:])


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit("usage: test_root_apfs.py boot.img standalone.bin root.apfs")
    boot, standalone, raw = map(Path, sys.argv[1:])
    unittest.main(argv=sys.argv[:1])
