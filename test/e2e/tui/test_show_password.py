"""TUI: "Show password" in the dialogs that take a password."""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import e2elib  # noqa: E402

e2elib.require_tmux()


class ShowPasswordTest(e2elib.TuiTestCase):

    def open_change_password(self):
        """Open Change Password for the account Chequing."""
        app, db, pw = self.open_db()
        app.send("Down", "Down", "Down")
        app.wait_highlighted("Chequing")
        app.send("Enter")
        app.wait_for("View Account")
        app.send("C-c")
        app.wait_for("Change Password")
        return app, db, pw

    def save_account_and_exit(self, app):
        app.send("C-s")
        app.wait_gone("View Account")
        app.send("C-s")
        self.assertEqual(app.wait_exit(), 0)

    def expected(self, password):
        return [r if r[1] != "Chequing" else r[:3] + (password,) + r[4:] for r in e2elib.read_spec()]

    def test_unlock_shows_bullets_then_password(self):
        db, _ = self.make_db()
        app = self.start(db)
        screen = app.wait_for("Unlock Database")
        self.assertIn("[ ] Show password", screen)
        app.type(e2elib.SMALL_PASSWORD)
        # A bullet for each character typed
        app.wait_for("Password: " + "•" * len(e2elib.SMALL_PASSWORD) + " ")
        self.assertNotIn(e2elib.SMALL_PASSWORD, app.text())
        app.send("C-v")
        app.wait_for("Password: " + e2elib.SMALL_PASSWORD)
        self.assertIn("[x] Show password", app.text())
        app.send("C-v")
        app.wait_gone(e2elib.SMALL_PASSWORD)
        self.assertIn("[ ] Show password", app.text())
        # Enter in the password field still unlocks
        app.send("Enter")
        app.wait_for("Enter View")

    def test_unlock_check_box_toggled_with_space(self):
        db, _ = self.make_db()
        app = self.start(db)
        app.wait_for("Unlock Database")
        app.type(e2elib.SMALL_PASSWORD)
        app.send("Tab", "Space")
        app.wait_for("[x] Show password")
        app.wait_for("Password: " + e2elib.SMALL_PASSWORD)
        app.send("Space")
        app.wait_for("[ ] Show password")
        self.assertNotIn(e2elib.SMALL_PASSWORD, app.text())

    def test_shown_password_has_no_confirmation(self):
        app, db, pw = self.open_change_password()
        self.assertIn("Confirm password:", app.text())
        app.send("C-v")
        app.wait_gone("Confirm password:")
        app.type("pw-shown-9")
        app.wait_for(r"New password: +pw-shown-9", regex=True)
        app.send("C-s")
        app.wait_gone("Change Password")
        self.save_account_and_exit(app)
        self.assertDbContains(db, pw, self.expected("pw-shown-9"))

    def shrink_dialog(self, cols, rows):
        """Take the confirmation out of a dialog: the row that the shorter dialog uncovers
        must be drawn again."""
        app, _, _ = self.open_db()
        app.resize(cols, rows)
        app.wait_until(lambda: app.screen()[rows - 2].startswith("mqq"), f"layout at {cols}x{rows}")
        before = app.screen()
        app.send("C-c")
        app.wait_for("Confirm password:")
        app.send("C-v")
        app.wait_gone("Confirm password:")
        # One top border, and the bottom borders of the dialog and the main window
        app.wait_until(lambda: app.text().count("Change Account Database Password") == 1, "one title")
        app.wait_until(lambda: sum("mqqq" in line for line in app.screen()) == 2, "one bottom border")
        # The list is as it was above and below the dialog
        screen = app.screen()
        top = next(i for i, line in enumerate(screen) if "Change Account Database Password" in line)
        bottom = next(i for i, line in enumerate(screen) if "mqqq" in line)
        self.assertEqual(screen[:top], before[:top])
        self.assertEqual(screen[bottom + 1:rows - 1], before[bottom + 1:rows - 1])

    # The dialog is centred, so the row it uncovers is above or below it, depending on the size

    def test_dialog_that_shrinks_from_the_top(self):
        self.shrink_dialog(80, 24)

    def test_dialog_that_shrinks_from_the_bottom(self):
        self.shrink_dialog(80, 25)

    def test_unchecking_clears_confirmation(self):
        app, _, _ = self.open_change_password()
        app.type("pw-a")
        app.send("Down")
        app.type("pw-a")
        app.send("C-v")
        app.wait_gone("Confirm password:")
        app.send("C-v")
        app.wait_for("Confirm password:")
        # The password must be typed twice again
        app.send("C-s")
        app.wait_for("Passwords do not match")
        app.send("Enter")
        app.wait_gone("Passwords do not match")

    def test_generated_password_is_shown(self):
        app, db, pw = self.open_change_password()
        app.send("C-p")
        app.wait_for("Generate Password")
        app.send("C-s")
        app.wait_gone("Generate Password")
        # The dialog stays open, showing the password, with no confirmation
        screen = app.wait_for("[x] Show password")
        self.assertIn("Change Password", screen)
        self.assertNotIn("Confirm password:", screen)
        line = next(line for line in app.screen() if "New password:" in line)
        generated = line.split("New password:")[1].split()[0]
        self.assertNotIn("•", generated)
        app.send("C-s")
        app.wait_gone("Change Password")
        self.save_account_and_exit(app)
        self.assertDbContains(db, pw, self.expected(generated))

    def test_esc_closes_generate_password(self):
        app, _, _ = self.open_change_password()
        for key in ("Escape", "C-x"):
            with self.subTest(key=key):
                app.send("C-p")
                app.wait_for("Generate Password")
                app.send(key)
                app.wait_gone("Generate Password")
                # The generated password isn't used
                app.wait_for("^P Generate")
                screen = app.text()
                self.assertIn("[ ] Show password", screen)
                self.assertRegex(screen, r"New password: +x")
                self.assertRegex(screen, r"Confirm password: +x")

    def test_generate_password_help(self):
        app, _, _ = self.open_change_password()
        app.send("C-p")
        app.wait_for("Generate Password")
        app.send("C-g")
        app.wait_for(" Keys ")
        # Not in the command bar
        self.assertIn("^X", app.text())
        # The generator's window is replaced while the help is open over it
        app.resize(80, 24)
        app.wait_until(lambda: app.screen()[22].startswith("mqq"), "layout at 80x24")
        app.wait_for(" Keys ")
        app.send("Escape")
        app.wait_gone(" Keys ")
        app.wait_for("Generate Password")
        app.wait_for("^S Use")
        app.send("Escape")
        app.wait_gone("Generate Password")

    def test_change_db_password_shown(self):
        app, db, _ = self.open_db()
        app.send("C-c")
        app.wait_for("Change Account Database Password")
        app.type(e2elib.SMALL_PASSWORD)
        app.send("Down")
        app.type("new-db-pw")
        app.wait_for(r"New password: +" + "•" * len("new-db-pw") + " ", regex=True)
        app.send("C-v")
        # Every password is shown, and the confirmation is taken out
        app.wait_for(r"New password: +new-db-pw", regex=True)
        screen = app.wait_for(r"Current password: +" + re.escape(e2elib.SMALL_PASSWORD), regex=True)
        self.assertNotIn("Confirm password:", screen)
        app.send("C-s")
        app.wait_gone("Change Account Database Password")
        app.wait_for("Enter View")
        app.send("C-x")
        app.wait_exit()
        self.assertDbContains(db, self.password_file("new-db-pw"), e2elib.read_spec())


if __name__ == "__main__":
    e2elib.main()
