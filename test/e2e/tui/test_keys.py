"""TUI: the keys shared by every window: Esc backs out, buttons in dialogs, ^W and Alt-W search."""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))
import e2elib  # noqa: E402

e2elib.require_tmux()


class KeysTest(e2elib.TuiTestCase):

    def open_mono(self, *args, **kwargs):
        """Open the database without colour: the focused field and button are then reverse
        video, which `highlighted()` finds."""
        self.env["NO_COLOR"] = "1"
        return self.open_db(*args, **kwargs)

    def test_esc_cancels_dialog(self):
        app, _, _ = self.open_db()
        app.send("Enter")
        app.wait_for("View Account")
        app.send("Escape")
        app.wait_gone("View Account")
        # Back in the list, which takes keys
        app.send("Down")
        app.wait_highlighted("Wiki")

    def test_esc_asks_before_discarding_changes(self):
        app, _, _ = self.open_db()
        app.send("Enter")
        app.wait_for("View Account")
        app.type("x")
        app.send("Escape")
        app.wait_for("Discard changes?")
        app.send("Escape")  # No
        app.wait_gone("Discard changes?")
        self.assertIn("View Account", app.text())
        app.send("Escape")
        app.wait_for("Discard changes?")
        app.send("y")
        app.wait_gone("View Account")

    def test_esc_does_nothing_in_list(self):
        app, _, _ = self.open_db()
        app.send("Escape", "Escape", "Down")
        app.wait_highlighted("Wiki")
        self.assertIn("Enter View", app.screen()[-1])

    def test_esc_alone_is_not_alt(self):
        # An Esc that no key follows at once is Esc, not the start of an Alt key: the
        # dialog closes, and the w typed afterwards isn't taken for Alt-W
        app, _, _ = self.open_db()
        app.send("C-w")
        app.wait_for("Search:")
        app.type("book")
        app.wait_highlighted("Bookstore")
        app.send("Escape")
        app.wait_gone("Search:")
        app.wait_highlighted("Router")
        app.type("w")
        app.send("Down")
        app.wait_highlighted("Wiki")
        self.assertNotIn("Search:", app.text())

    def test_esc_closes_message_box(self):
        app, _, _ = self.open_db()
        app.send("C-a")
        app.wait_for("View Account")
        app.send("C-s")  # No title
        app.wait_for("Account title is required")
        app.send("Escape")
        app.wait_gone("Account title is required")
        self.assertIn("View Account", app.text())

    def test_esc_answers_no(self):
        app, _, _ = self.open_db()
        app.send("C-d")
        app.wait_for("Delete account Router?")
        app.send("Escape")
        app.wait_gone("Delete account Router?")
        self.assertIn("Router", app.text())

    def test_help_closes_with_esc_ctrl_g_or_q(self):
        app, _, _ = self.open_db()
        for key in ("Escape", "C-g", "q"):
            with self.subTest(key=key):
                app.send("C-g")
                app.wait_for(" Keys ")
                # Other keys are left for scrolling
                app.send("Down", "x")
                app.wait_for(" Keys ")
                app.send(key)
                app.wait_gone(" Keys ")
        # The keys sent while the help was open didn't reach the list
        self.assertEqual(app.highlighted(), ["Router"])

    def test_dialog_buttons(self):
        app, _, _ = self.open_mono()
        app.send("Enter")
        screen = app.wait_for("View Account")
        self.assertRegex(screen, r"< Save > +< Cancel >")
        # Shift-Tab from the first field goes round to the last button
        app.send("BTab")
        app.wait_highlighted("< Cancel >")
        app.send("Left")
        app.wait_highlighted("< Save >")
        app.send("Right", "Enter")
        app.wait_gone("View Account")

    def test_save_button(self):
        app, db, pw = self.open_mono()
        app.send("C-a")
        app.wait_for("View Account")
        app.send("Down")
        app.type("Airline")
        # Shift-Tab from the title goes round to the buttons
        app.send("BTab", "BTab", "BTab")
        app.wait_highlighted("< Save >")
        app.send("Enter")
        app.wait_gone("View Account")
        app.wait_for("Airline")
        app.send("C-s")
        self.assertEqual(app.wait_exit(), 0)
        self.assertDbContains(db, pw, e2elib.read_spec() + [("", "Airline", "", "", "")])

    def test_enter_on_last_field_goes_to_save(self):
        # Filling a dialog in is a series of Enters
        app, _, _ = self.open_mono()
        app.send("Down", "Down", "Down", "Enter")
        app.wait_for("View Account")
        app.send("C-c")
        app.wait_for("Change Password")
        app.type("pw-1")
        app.send("Enter")
        app.type("pw-1")
        app.send("Enter")
        app.wait_highlighted("[ ] Show password")
        app.send("Enter")
        app.wait_highlighted("< Save >")
        app.send("Enter")
        app.wait_gone("Change Password")
        self.assertIn("View Account", app.text())

    def test_read_only_dialog_has_close_button(self):
        app, _, _ = self.open_mono("-r")
        app.send("Enter")
        screen = app.wait_for("View Account")
        self.assertIn("< Close >", screen)
        self.assertNotIn("< Save >", screen)
        app.send("BTab")
        app.wait_highlighted("< Close >")
        app.send("Enter")
        app.wait_gone("View Account")

    def test_search_keys(self):
        app, _, _ = self.open_db()
        app.send("C-w")
        app.wait_for("Search:")
        app.type("mail")
        app.wait_highlighted("Personal mail")
        app.send("M-w")
        app.wait_highlighted("Work mail")
        # The w of Alt-W isn't typed into the query
        self.assertIn("Search: mail ", app.screen()[-1] + " ")
        app.send("C-w")
        app.wait_highlighted("Personal mail")
        app.send("Enter")
        app.wait_gone("Search:")

    def test_alt_w_repeats_last_search(self):
        app, _, _ = self.open_db()
        app.send("C-w")
        app.wait_for("Search:")
        app.type("mail")
        app.wait_highlighted("Personal mail")
        app.send("Enter")
        app.wait_gone("Search:")
        app.send("M-w")
        app.wait_highlighted("Work mail")
        app.send("M-w")  # Wraps around
        app.wait_highlighted("Personal mail")

    def test_alt_w_without_search_opens_search(self):
        app, _, _ = self.open_db()
        app.send("M-w")
        app.wait_for("Search:")
        app.type("book")
        app.wait_highlighted("Bookstore")


if __name__ == "__main__":
    e2elib.main()
