#!/usr/bin/env python3
"""Exercise private credential handling with synthetic values, without networking."""
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("ss_auth", ROOT / "scripts/screenscraper-auth.py")
AUTH = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(AUTH)


class AuthTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="minpocket-auth-test-")
        self.root = Path(self.temp.name)
        self.file = self.root / "account.env"
        self.file.write_text("user: fixture-player\npass: fixture-personal-pass\n"
                             "devid: fixture-app\ndevpassword: fixture-app-pass\n"
                             "devdebugpassword: fixture-debug-pass\n")
        self.file.chmod(0o600)

    def tearDown(self):
        self.temp.cleanup()

    def command(self, action, *extra):
        return subprocess.run(["python3", str(ROOT / "scripts/screenscraper-auth.py"),
                               action, str(self.file), *map(str, extra)],
                              capture_output=True)

    def test_check_never_discloses_values(self):
        result = self.command("check")
        self.assertEqual(result.returncode, 0)
        for value in AUTH.read_settings(self.file).values():
            self.assertNotIn(value.encode(), result.stdout + result.stderr)

    def test_debug_alias_and_duplicate_rejection(self):
        original = self.file.read_text()
        self.file.write_text(original.replace("devdebugpassword:", "debugpassword:"))
        self.assertEqual(AUTH.read_settings(self.file)["devdebugpassword"], "fixture-debug-pass")
        self.file.write_text(original + "debugpassword: conflicting-fixture\n")
        result = self.command("check")
        self.assertNotEqual(result.returncode, 0)
        self.assertNotIn(b"conflicting-fixture", result.stdout + result.stderr)

    def test_missing_developer_fields_do_not_generate(self):
        self.file.write_text("user: fixture-player\npass: fixture-personal-pass\n")
        output = self.root / "screenscraper-build-auth.inc"
        self.assertEqual(self.command("check").returncode, 2)
        self.assertNotEqual(self.command("generate", output).returncode, 0)
        self.assertFalse(output.exists())

    def test_reject_unsafe_permissions_and_symlink(self):
        self.file.chmod(0o644)
        self.assertNotEqual(self.command("check").returncode, 0)
        self.file.chmod(0o600)
        link = self.root / "link.env"
        self.file.rename(link)
        self.file.symlink_to(link)
        self.assertNotEqual(self.command("check").returncode, 0)

    def test_strict_parsing_without_evaluation(self):
        for content in ("user: one\nuser: two\n", "unexpected: fixture\n",
                        "pass: 'fixture\n", "pass: " + "a" * 256,
                        "pass: bad\x00value"):
            self.file.write_text(content)
            self.assertNotEqual(self.command("check").returncode, 0)
        self.file.write_text("user='fixture-player'\npass: 'literal=$no:execute'\n")
        self.assertEqual(AUTH.read_settings(self.file)["pass"], "literal=$no:execute")

    def test_generated_data_and_c_accessor(self):
        output = self.root / "screenscraper-build-auth.inc"
        result = self.command("generate", output)
        self.assertEqual(result.returncode, 0)
        self.assertEqual(output.stat().st_mode & 0o777, 0o600)
        for value in AUTH.read_settings(self.file).values():
            self.assertNotIn(value.encode(), output.read_bytes() + result.stdout + result.stderr)
        # Compile the module alone so fixture assertions cannot contribute plaintext.
        module = self.root / "auth.o"
        subprocess.run([os.environ.get("CC", "cc"), "-O3", "-std=c11", "-Wall", "-Wextra", "-Werror",
                        "-DMP_SCREENSCRAPER_APP_AUTH", "-I" + str(self.root),
                        "-c", str(ROOT / "native/screenscraper-auth.c"), "-o", str(module)],
                       check=True, capture_output=True)
        for value in AUTH.read_settings(self.file).values():
            self.assertNotIn(value.encode(), module.read_bytes())
        # T070: the pad is deterministic (same credentials, same Scraper.app binary and release identity);
        # different developer credentials (the only ones generated into the app) must give different data.
        first = output.read_bytes()
        self.assertEqual(self.command("generate", output).returncode, 0)
        self.assertEqual(first, output.read_bytes())
        settings = self.file.read_text()
        self.file.write_text(settings.replace("fixture-app-pass", "fixture-other-pass"))
        self.assertEqual(self.command("generate", output).returncode, 0)
        self.assertNotEqual(first, output.read_bytes())
        self.file.write_text(settings)
        self.assertEqual(self.command("generate", output).returncode, 0)
        fixture = self.root / "verify.c"
        fixture.write_text('''#include "screenscraper-auth.h"
#include <assert.h>
#include <string.h>
int main(void) {
 struct mp_ss_app_auth auth;
 memset(&auth, 0xa5, sizeof auth);
 assert(!mp_ss_app_auth_read(0));
#ifdef MP_SCREENSCRAPER_APP_AUTH
 assert(mp_ss_app_auth_read(&auth));
 assert(!strcmp(auth.id, "fixture-app"));
 assert(!strcmp(auth.password, "fixture-app-pass"));
#else
 assert(!mp_ss_app_auth_read(&auth));
#endif
 mp_ss_app_auth_clear(&auth);
 for (unsigned i=0; i<sizeof auth; i++) assert(!((unsigned char *)&auth)[i]);
 mp_ss_app_auth_clear(0);
 return 0;
}
''')
        for provisioned in (False, True):
            binary = self.root / ("ready" if provisioned else "empty")
            command = [os.environ.get("CC", "cc"), "-std=c11", "-O2", "-Wall", "-Wextra", "-Werror",
                       "-I" + str(ROOT / "native"), "-I" + str(self.root)]
            if provisioned:
                command += ["-DMP_SCREENSCRAPER_APP_AUTH"]
            subprocess.run(command + [str(fixture), str(ROOT / "native/screenscraper-auth.c"),
                                      "-o", str(binary)], check=True, capture_output=True)
            subprocess.run([str(binary)], check=True, capture_output=True)
            for value in (b"fixture-personal-pass", b"fixture-debug-pass"):
                self.assertNotIn(value, binary.read_bytes())

    def test_public_audit_guards(self):
        audit_path = ROOT / "scripts/audit-public.py"
        if not audit_path.exists():
            self.skipTest("Public audit belongs to the curated source checkout")
        spec = importlib.util.spec_from_file_location("public_audit", audit_path)
        audit = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(audit)
        self.assertTrue(audit.path_rules("native/screenscraper-build-auth.inc"))
        self.assertTrue(audit.path_rules("native/.screenscraper-auth-fixture"))
        self.assertTrue(audit.content_rules(b"/* MINPOCKET PRIVATE APPLICATION AUTH: synthetic */\n", "native/renamed.h"))
        self.assertTrue(audit.content_rules(b"devpassword: fixture-not-a-real-password\n", "native/renamed.txt"))
        self.assertTrue(audit.content_rules(b"devid=fixture-application-id\n", "native/renamed.txt"))
        self.assertTrue(audit.content_rules(b"devdebugpassword: fixture-debug-password\n", "native/renamed.txt"))


if __name__ == "__main__":
    unittest.main()
