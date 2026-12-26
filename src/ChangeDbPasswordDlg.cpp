/* Copyright 2022 Ian Boisvert */
#include "ChangeDbPasswordDlg.h"
#include "Dialog.h"
#include "MessageBox.h"
#include "PasswordFields.h"
#include "Utils.h"

static constexpr DialogFieldId NEW_PASSWORD = DIALOG_FIELD_ID_FIRST;
static constexpr DialogFieldId NEW_PASSWORD_CONFIRM = DIALOG_FIELD_ID_FIRST + 1;

ChangeDbPasswordDlg::ChangeDbPasswordDlg(PWSafeApp &app)
    : app_(app)
{
    app_.GetCommandBar().Register(this, {
        {"^S", "Save and close", "Save the new password and close"},
        {"Esc", "Cancel", "Cancel changing password"},
        {"^V", "Show password", "Show or hide the passwords"},
        HelpOnly({"^X", "Cancel", "Cancel changing password, as Esc does"}),
    });
}

/** Validate form field values */
bool ChangeDbPasswordDlg::ValidateForm(const Dialog &dialog)
{
    WINDOW *win = dialog.GetParentWindow();
    AccountDb &db = app_.GetDb();
    if (!db.CheckPassword(dialog.GetValue(FT_PASSWORD)))
    {
        const char *msg = "Account database password is incorrect";
        MessageBox(app_).Show(win, msg);
        app_.GetCommandBar().Show(this);
        return false;
    }
    const NewPasswordCheck check = CheckNewPassword(dialog.GetValue(NEW_PASSWORD),
        dialog.GetValue(NEW_PASSWORD_CONFIRM), !dialog.GetValue(SHOW_PASSWORD).empty());
    if (check == NewPasswordCheck::MISMATCH)
    {
        const char *msg = "New passwords do not match";
        MessageBox(app_).Show(win, msg);
        app_.GetCommandBar().Show(this);
        return false;
    }
    if (check == NewPasswordCheck::EMPTY)
    {
        app_.GetCommandBar().Show(CommandBarWin::YES_NO);
        const char *msg = "Password is empty. Are you sure?";
        const bool yes = MessageBox(app_).Show(win, msg, &YesNoKeyHandler) == DialogResult::YES;
        app_.GetCommandBar().Show(this);
        if (!yes)
            return false;
    }

    return true;
}

DialogResult ChangeDbPasswordDlg::Show(WINDOW *parent)
{
    using std::placeholders::_1;

    std::vector<DialogField> fields{
        {FT_PASSWORD, "Current password:", "", /*m_width*/ 40, /*m_fieldOptsOn*/ 0, O_STATIC | O_PUBLIC, /*m_section*/ "", Mask::TYPED},
        {NEW_PASSWORD, "New password:", "", /*m_width*/ 40, /*m_fieldOptsOn*/ 0, O_STATIC | O_PUBLIC, /*m_section*/ "", Mask::TYPED},
        {NEW_PASSWORD_CONFIRM, "Confirm password:", "", /*m_width*/ 40, /*m_fieldOptsOn*/ 0, O_STATIC | O_PUBLIC, /*m_section*/ "", Mask::TYPED},
        DialogField::CheckBox(SHOW_PASSWORD, "Show passwords")};

    auto f_validate = std::bind(&ChangeDbPasswordDlg::ValidateForm, this, _1);
    auto f_input = [](Dialog &d, int &ch, DialogResult & /*result*/) {
        ToggleShowPassword(d, ch);
        return false;
    };
    Dialog dialog(app_, fields, /*readOnly*/ false, f_validate, DefaultDiscardChanges, f_input);
    dialog.SetCheckHandler([](Dialog &d, DialogFieldId /*id*/, bool checked) {
        ShowPasswords(d, checked, {FT_PASSWORD, NEW_PASSWORD}, NEW_PASSWORD_CONFIRM);
    });
    app_.GetCommandBar().Show(this);
    DialogResult result = dialog.Show(parent, "Change Account Database Password");
    if (result == DialogResult::OK)
    {
        password_ = dialog.GetValue(FT_PASSWORD);
        new_password_ = dialog.GetValue(NEW_PASSWORD);
    }

    return result;
}

ChangeDbPasswordDlg::~ChangeDbPasswordDlg()
{
    ZeroString(password_);
    ZeroString(new_password_);
}
