"""CLI: --merge-db, the three-way merge of two edited copies of a database with their base.

The fixtures merge-base, merge-lhs and merge-rhs share their accounts' UUIDs; see the
comments in them for what each copy changed.
"""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import e2elib  # noqa: E402

EXIT_CONFLICT = 2
OTHER_PASSWORD = "another database password"

# merge-base merged with merge-lhs and merge-rhs
MERGED = [
    ("Banking", "Chequing", "alice", "pw-cheq-new", "Main account"),
    ("Banking", "Savings", "alice", "pw-sav-new", ""),
    ("Email", "Personal mail", "alice@example.com", "pw-mail-3", ""),
    ("Email", "Work mail", "a.smith", "pw-work-4", "VPN and MFA required"),
    ("Streaming", "Netflix", "alice", "pw-netflix-9", ""),
    ("Travel", "Car rental", "alice", "pw-car-8", ""),
    ("Work", "CI server", "ci", "pw-ci-7", ""),
]

REPORT = """\
Merged base.dat (base), lhs.dat (lhs), and rhs.dat (rhs)
into out.dat: 7 accounts

Added
  + Streaming/Netflix     rhs
  + Travel/Car rental     lhs
Changed
  ~ Banking/Chequing      Password (rhs)
  ~ Banking/Savings       Password (lhs, rhs, same change)
  ~ Email/Work mail       User (lhs), Notes (rhs)
  ~ Work/CI server        Title (lhs, was Build server)
Deleted
  - Shopping/Bookstore    lhs
  - Travel/Hotel rewards  rhs
Unchanged from base
    1 account
"""


class MergeDbTestCase(e2elib.E2ETestCase):

    def make_copies(self, lhs="merge-lhs", rhs="merge-rhs", rhs_password=e2elib.SMALL_PASSWORD):
        """Build base.dat, lhs.dat and rhs.dat, returns base's password file."""
        _, pw = self.make_db("merge-base", name="base.dat")
        self.make_db(lhs, name="lhs.dat")
        self.make_db(rhs, password=rhs_password, name="rhs.dat")
        return pw

    def variant(self, name, old, new, spec="merge-base"):
        """A spec file: fixture `spec` with the text `old` replaced by `new`."""
        text = e2elib.spec_path(spec).read_text(encoding="utf-8")
        self.assertIn(old, text)
        return self.write_file(f"{name}.tsv", text.replace(old, new))

    def merge(self, *args, out="out.dat", pw=None):
        """Run --merge-db on base.dat, lhs.dat and rhs.dat in the temp dir, without a terminal."""
        password = ["--password-file", pw] if pw else []
        return self.run_ncpwsafe("--merge-db", "--base=base.dat", "--lhs=lhs.dat", "--rhs=rhs.dat",
                                 "-o", out, *password, *args)


class MergeDbTest(MergeDbTestCase):

    def test_merge(self):
        pw = self.make_copies()
        proc = self.merge(pw=pw)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(proc.stdout, REPORT)
        self.assertEqual(proc.stderr, "")
        self.assertDbContains(self.tmp / "out.dat", pw, MERGED)
        # The copies are unchanged
        self.assertDbContains(self.tmp / "lhs.dat", pw, e2elib.read_spec("merge-lhs"))

    def test_keeps_uuids(self):
        pw = self.make_copies()
        self.assertEqual(self.merge(pw=pw).returncode, 0)
        out = self.tmp / "out.csv"
        self.run_ncpwsafe("--export-db", "--password-file", pw, "-o", out, "out.dat")
        uuids = sorted(line.split(",", 1)[0] for line in out.read_text(encoding="utf-8").splitlines()[1:])
        self.assertEqual(uuids, [f"{n:032X}" for n in (1, 2, 3, 4, 7, 8, 9)])

    def test_no_changes(self):
        _, pw = self.make_db("merge-base", name="base.dat")
        self.make_db("merge-base", name="lhs.dat")
        self.make_db("merge-base", name="rhs.dat")
        proc = self.merge(pw=pw)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(proc.stdout, "No changes: out.dat is a copy of base.dat (7 accounts)\n")
        self.assertDbContains(self.tmp / "out.dat", pw, e2elib.read_spec("merge-base"))

    def test_out_is_lhs(self):
        pw = self.make_copies()
        proc = self.merge("--force", out="lhs.dat", pw=pw)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertDbContains(self.tmp / "lhs.dat", pw, MERGED)

    def test_out_is_base(self):
        pw = self.make_copies()
        proc = self.run_ncpwsafe("--merge-db", "--base", "base.dat", "--lhs", "lhs.dat", "--rhs", "rhs.dat",
                                 "--out=base.dat", "--force", "--password-file", pw)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertDbContains(self.tmp / "base.dat", pw, MERGED)

    def test_output_exists(self):
        self.make_copies()
        out = self.write_file("out.dat", "keep me\n")
        # Without a password file: nothing is read, so there's no prompt to fail
        proc = self.merge()
        self.assertEqual(proc.returncode, e2elib.PRC_ERR_FAIL)
        self.assertIn("out.dat exists: pass --force to overwrite it", proc.stderr)
        self.assertNotIn("terminal", proc.stderr)
        self.assertEqual(out.read_text(encoding="utf-8"), "keep me\n")

    def test_output_exists_force(self):
        pw = self.make_copies()
        self.write_file("out.dat", "overwrite me\n")
        proc = self.merge("--force", pw=pw)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertDbContains(self.tmp / "out.dat", pw, MERGED)

    def test_same_name_warning(self):
        # Both copies added an account called Travel/Car rental, with different UUIDs
        rhs = self.variant("rhs-car", "\n00000000000000000000000000000007",
                           "\n0000000000000000000000000000000A\tTravel\tCar rental\tbob\tpw-car-a\n"
                           "00000000000000000000000000000007")
        pw = self.make_copies(rhs=rhs)
        proc = self.merge(pw=pw)
        self.assertEqual(proc.returncode, 0, proc.stderr)
        self.assertEqual(proc.stderr,
                         "Warning: 2 accounts are named Travel/Car rental, added in lhs and in rhs.\n"
                         "Open out.dat and rename or delete one of them.\n")
        rows = self.export(self.tmp / "out.dat", pw)
        self.assertEqual(sum(1 for row in rows if row[:2] == ("Travel", "Car rental")), 2)


class MergeDbConflictTest(MergeDbTestCase):

    def conflicting_copies(self):
        """lhs changes Work mail's user to a.smith, rhs to smith.a"""
        rhs = self.variant("rhs-conflict", "\tasmith\t", "\tsmith.a\t")
        return self.make_copies(rhs=rhs)

    def test_conflict(self):
        pw = self.conflicting_copies()
        proc = self.merge(pw=pw)
        self.assertEqual(proc.returncode, EXIT_CONFLICT, proc.stderr)
        self.assertEqual(proc.stdout, "")
        self.assertIn("ncpwsafe: 1 conflict, out.dat was not written\n\n"
                      "  Email/Work mail\n"
                      "    User          changed in lhs.dat and in rhs.dat, to different values\n", proc.stderr)
        self.assertIn("To resolve a conflict, open lhs.dat or rhs.dat in ncpwsafe", proc.stderr)
        # Never a field's value
        self.assertNotIn("smith", proc.stderr)
        self.assertFalse((self.tmp / "out.dat").exists())

    def test_conflict_leaves_output_unchanged(self):
        pw = self.conflicting_copies()
        lhs = self.tmp / "lhs.dat"
        before = lhs.read_bytes()
        proc = self.merge("--force", out="lhs.dat", pw=pw)
        self.assertEqual(proc.returncode, EXIT_CONFLICT, proc.stderr)
        self.assertEqual(lhs.read_bytes(), before)

    def test_deleted_and_changed(self):
        # rhs deleted Bookstore, which lhs changed
        lhs = self.variant("lhs-bookstore", "\tbob\tpw-book-5", "\tbob\tpw-book-new")
        rhs = self.variant("rhs-bookstore", "00000000000000000000000000000005\tShopping\tBookstore\tbob\tpw-book-5\n", "")
        pw = self.make_copies(lhs=lhs, rhs=rhs)
        proc = self.merge(pw=pw)
        self.assertEqual(proc.returncode, EXIT_CONFLICT, proc.stderr)
        self.assertIn("  Shopping/Bookstore\n    deleted in rhs.dat, but changed in lhs.dat (Password)\n",
                      proc.stderr)


class MergeDbErrorTest(MergeDbTestCase):

    def test_option_missing(self):
        pw = self.make_copies()
        proc = self.run_ncpwsafe("--merge-db", "--base=base.dat", "--lhs=lhs.dat", "-o", "out.dat",
                                 "--password-file", pw)
        self.assertEqual(proc.returncode, e2elib.PRC_ERR_FAIL)
        self.assertNotCrashed(proc)
        self.assertIn("--merge-db needs --base, --lhs, --rhs, and -o; --rhs is missing", proc.stderr)
        self.assertFalse((self.tmp / "out.dat").exists())

    def test_options_missing(self):
        proc = self.run_ncpwsafe("--merge-db", "--base=base.dat", "--rhs=rhs.dat")
        self.assertEqual(proc.returncode, e2elib.PRC_ERR_FAIL)
        self.assertNotCrashed(proc)
        self.assertIn("--merge-db needs --base, --lhs, --rhs, and -o; --lhs and -o are missing", proc.stderr)

    def test_database_argument(self):
        pw = self.make_copies()
        proc = self.merge("base.dat", pw=pw)
        self.assertEqual(proc.returncode, e2elib.PRC_ERR_FAIL)
        self.assertIn("--merge-db takes its files with --base, --lhs, --rhs, and -o, not as base.dat", proc.stderr)

    def test_merge_options_without_merge_db(self):
        _, pw = self.make_db()
        proc = self.run_ncpwsafe("--export-db", "--base=small.dat", "--password-file", pw, "-o", "out.csv",
                                 "small.dat")
        self.assertEqual(proc.returncode, e2elib.PRC_ERR_FAIL)
        self.assertFalse((self.tmp / "out.csv").exists())

    def test_input_missing(self):
        pw = self.make_copies()
        (self.tmp / "rhs.dat").unlink()
        proc = self.merge(pw=pw)
        self.assertEqual(proc.returncode, e2elib.PRC_ERR_FAIL)
        self.assertIn("Account database file rhs.dat does not exist", proc.stderr)

    def test_not_a_database(self):
        pw = self.make_copies()
        self.write_file("rhs.dat", "not a database\n")
        proc = self.merge(pw=pw)
        self.assertEqual(proc.returncode, e2elib.PRC_ERR_FAIL)
        self.assertNotCrashed(proc)
        self.assertIn("rhs.dat", proc.stderr)
        self.assertFalse((self.tmp / "out.dat").exists())

    def test_wrong_password(self):
        self.make_copies()
        proc = self.merge(pw=self.password_file("not the password"))
        self.assertEqual(proc.returncode, e2elib.PRC_ERR_FAIL)
        self.assertIn("ncpwsafe: incorrect password for base.dat", proc.stderr)
        self.assertFalse((self.tmp / "out.dat").exists())

    def test_copy_password_without_terminal(self):
        pw = self.make_copies(rhs_password=OTHER_PASSWORD)
        proc = self.merge(pw=pw)
        self.assertEqual(proc.returncode, e2elib.PRC_ERR_FAIL)
        self.assertNotCrashed(proc)
        self.assertIn("the password of --password-file doesn't open rhs.dat, and there is no terminal to"
                      " prompt for its password on", proc.stderr)
        self.assertFalse((self.tmp / "out.dat").exists())

    def test_no_password_file_without_terminal(self):
        self.make_copies()
        proc = self.merge()
        self.assertEqual(proc.returncode, e2elib.PRC_ERR_FAIL)
        self.assertIn("No terminal to prompt for the password on, use --password-file", proc.stderr)

    def test_unrelated_database(self):
        pw = self.make_copies(rhs="small")
        proc = self.merge(pw=pw)
        self.assertEqual(proc.returncode, e2elib.PRC_ERR_FAIL)
        self.assertIn("ncpwsafe: rhs.dat has no account in common with base.dat", proc.stderr)
        self.assertFalse((self.tmp / "out.dat").exists())


@unittest.skipUnless(e2elib.HAS_PTY, "needs a pseudo-terminal")
class MergeDbPromptTest(MergeDbTestCase):

    def start_merge(self, *args):
        return self.start_on_terminal("--merge-db", "--base=base.dat", "--lhs=lhs.dat", "--rhs=rhs.dat",
                                      "-o", "out.dat", *args)

    def test_one_prompt_for_a_shared_password(self):
        pw = self.make_copies()
        app = self.start_merge()
        app.answer("Password for base.dat: ", e2elib.SMALL_PASSWORD)
        self.assertEqual(app.wait(), 0, app.output)
        self.assertNotIn("Password for lhs.dat", app.output)
        self.assertNotIn("Password for rhs.dat", app.output)
        self.assertDbContains(self.tmp / "out.dat", pw, MERGED)

    def test_prompt_for_a_copy_with_another_password(self):
        self.make_copies(rhs_password=OTHER_PASSWORD)
        pw = self.tmp / "base.pw"
        app = self.start_merge("--password-file", pw)
        app.answer("Password for rhs.dat: ", OTHER_PASSWORD)
        self.assertEqual(app.wait(), 0, app.output)
        self.assertNotIn("Password for lhs.dat", app.output)
        # rhs changed the database password, so the merged database has rhs's
        self.assertIn("~ Database password (rhs)", app.output)
        self.assertDbContains(self.tmp / "out.dat", self.password_file(OTHER_PASSWORD), MERGED)

    def test_wrong_password_for_a_copy(self):
        self.make_copies(rhs_password=OTHER_PASSWORD)
        app = self.start_merge("--password-file", self.tmp / "base.pw")
        app.answer("Password for rhs.dat: ", "not the password")
        self.assertEqual(app.wait(), e2elib.PRC_ERR_FAIL)
        self.assertIn("incorrect password for rhs.dat", app.output)
        self.assertFalse((self.tmp / "out.dat").exists())


if __name__ == "__main__":
    e2elib.main()
