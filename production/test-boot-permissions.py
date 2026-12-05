"""Focused controls for actual production newc permission normalization."""
import stat
import unittest
from boot_permissions import normalize_runtime_ancestors


def archive(entries):
    out = bytearray()
    for name, mode, uid, gid, data in [*entries, ('TRAILER!!!', 0, 0, 0, b'')]:
        name = name.encode() + b'\0'
        values = [1, mode, uid, gid, 1, 0, len(data), 0, 0, 0, 0, len(name), 0]
        out.extend(b'070701' + b''.join(f'{x:08x}'.encode() for x in values))
        out.extend(name); out.extend(bytes(-len(out) % 4))
        out.extend(data); out.extend(bytes(-len(out) % 4))
    out.extend(bytes(-len(out) % 512))
    return bytes(out)


class Permissions(unittest.TestCase):
    def test_exact_metadata_only_and_idempotence(self):
        raw = archive([('.', stat.S_IFDIR | 0o755, 0, 0, b''),
                       ('var', stat.S_IFDIR | 0o777, 0, 0, b''),
                       ('tmp', stat.S_IFDIR | 0o1777, 0, 0, b''),
                       ('sbin/launcher', stat.S_IFREG | 0o755, 0, 0, bytes(range(256)))])
        fixed, record = normalize_runtime_ancestors(raw)
        offset = record['mode_field_offset']
        self.assertTrue(record['changed'])
        self.assertEqual(fixed[:offset], raw[:offset])
        self.assertEqual(fixed[offset + 8:], raw[offset + 8:])
        self.assertEqual(fixed[offset:offset + 8], b'000041ed')
        self.assertEqual(len(fixed), len(raw))
        again, second = normalize_runtime_ancestors(fixed)
        self.assertEqual(again, fixed)
        self.assertFalse(second['changed'])

    def test_dot_prefix(self):
        self.assertTrue(normalize_runtime_ancestors(archive([('./var', stat.S_IFDIR | 0o777, 0, 0, b'')]))[1]['changed'])

    def test_missing_directory(self):
        with self.assertRaises(ValueError):
            normalize_runtime_ancestors(archive([('tmp', stat.S_IFDIR | 0o1777, 0, 0, b'')]))

    def test_owner_type_payload_and_special_modes(self):
        for mode, uid, gid, data in [(stat.S_IFDIR | 0o777, 1000, 0, b''),
                                     (stat.S_IFDIR | 0o777, 0, 1000, b''),
                                     (stat.S_IFLNK | 0o777, 0, 0, b'tmp'),
                                     (stat.S_IFREG | 0o644, 0, 0, b''),
                                     (stat.S_IFDIR | 0o1777, 0, 0, b''),
                                     (stat.S_IFDIR | 0o777, 0, 0, b'data')]:
            with self.subTest(mode=mode, uid=uid, gid=gid):
                with self.assertRaises(ValueError):
                    normalize_runtime_ancestors(archive([('var', mode, uid, gid, data)]))

    def test_duplicate_and_escaped_paths(self):
        for name in ['var', './var', '/var', '../var', 'other/../var']:
            with self.subTest(name=name):
                with self.assertRaises(ValueError):
                    normalize_runtime_ancestors(archive([('var', stat.S_IFDIR | 0o777, 0, 0, b''),
                                                         (name, stat.S_IFDIR | 0o755, 0, 0, b'')]))

    def test_truncation_and_trailing_data(self):
        raw = archive([('var', stat.S_IFDIR | 0o777, 0, 0, b'')])
        for value in [b'', raw[:200], raw + b'bad', raw.replace(b'070701', b'070702', 1)]:
            with self.assertRaises(ValueError):
                normalize_runtime_ancestors(value)

    def test_invalid_numeric_and_name_fields(self):
        raw = archive([('var', stat.S_IFDIR | 0o777, 0, 0, b'')])
        for offset, replacement in [(6, b'x'), (110, b'\0')]:
            with self.assertRaises(ValueError):
                normalize_runtime_ancestors(raw[:offset] + replacement + raw[offset + 1:])


if __name__ == '__main__':
    unittest.main()
