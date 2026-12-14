"""Test production backup functions with ephemeral keys, without opening Keychain."""
import pathlib
import subprocess
import tempfile
import unittest


class BackupTest(unittest.TestCase):
    def test_roundtrip_and_tampering(self):
        source = (pathlib.Path(__file__).resolve().parents[1]/'tools/Account.swift').read_text()
        with tempfile.TemporaryDirectory() as folder:
            test = pathlib.Path(folder)/'test.swift'
            test.write_text(source.split('let args = CommandLine.arguments')[0] + '''
let key = SymmetricKey(size: .bits256)
let pw = UUID().uuidString + "ş"
let data = try Backup.seal(key, password: pw)
let copy = try Backup.open(data, password: pw)
precondition(copy == key)
let other = try Backup.seal(key, password: pw)
precondition(data != other)
precondition((try? Backup.open(data, password: pw + "x")) == nil)
for offset in [0, 5, 22, 33, 79] {
    var bad = data
    bad[offset] ^= 1
    precondition((try? Backup.open(bad, password: pw)) == nil)
}
precondition((try? Backup.open(data.dropLast(), password: pw)) == nil)
''')
            subprocess.run(['swift',str(test)], cwd=folder, check=True)
