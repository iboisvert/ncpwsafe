/* Copyright 2022 Ian Boisvert */
#include "ChangePasswordDlg.h"
#include "GeneratePasswordDlg.h"
#include "Dialog.h"
#include "MessageBox.h"
#include "PasswordFields.h"
#include "Utils.h"

static constexpr DialogFieldId PASSWORD_CONFIRM = DIALOG_FIELD_ID_FIRST;

ChangePasswordDlg::ChangePasswordDlg(PWSafeApp &app)
    : app_(app)
{
    app_.GetCommandBar().Register(this, {
        {"^S", "Save and close", "Save the new password and close"},
        {"Esc", "Cancel", "Cancel changing password"},
        {"^P", "Generate", "Randomly generate a new password"},
        {"^V", "Show password", "Show or hide the password"},
        HelpOnly({"^X", "Cancel", "Cancel changing password, as Esc does"}),
    });
}

void ChangePasswordDlg::SetCommandBarWin()
{
    app_.GetCommandBar().Show(this);
}

/** Validate form field values */
bool ChangePasswordDlg::ValidateForm(const Dialog &dialog)
{
    const NewPasswordCheck check = CheckNewPassword(dialog.GetValue(FT_PASSWORD),
        dialog.GetValue(PASSWORD_CONFIRM), !dialog.GetValue(SHOW_PASSWORD).empty());
    bool valid = check == NewPasswordCheck::OK;
    if (check == NewPasswordCheck::MISMATCH)
    {
        const char *msg = "Passwords do not match";
        MessageBox(app_).Show(dialog.GetParentWindow(), msg);

        SetCommandBarWin();
    }
    else if (check == NewPasswordCheck::EMPTY)
    {
        app_.GetCommandBar().Show(CommandBarWin::YES_NO);
        const char *msg = "Password is empty. Are you sure?";
        valid = MessageBox(app_).Show(dialog.GetParentWindow(), msg, &YesNoKeyHandler) == DialogResult::YES;

        SetCommandBarWin();
    }

    return valid;
}

bool ChangePasswordDlg::InputHandler(Dialog &dialog, int ch, DialogResult & /*result*/)
{
    if (ch == KEY_CTRL('P'))
    {
        GeneratePasswordDlg dlg(app_);
        WINDOW *win = dialog.GetParentWindow();
        if (dlg.Show(win) == DialogResult::OK)
        {
            // Show the generated password, which needs no confirmation
            dialog.SetChecked(SHOW_PASSWORD, true);
            dialog.SetField(FT_PASSWORD, dlg.GetPassword());
        }

        SetCommandBarWin();
    }
    else
    {
        ToggleShowPassword(dialog, ch);
    }

    return false;
}

DialogResult ChangePasswordDlg::Show(WINDOW *parent)
{
    using std::placeholders::_1, std::placeholders::_2, std::placeholders::_3;

    SetCommandBarWin();

    std::vector<DialogField> fields{
        {FT_PASSWORD, "New password:", "", /*m_width*/ 40, /*m_fieldOptsOn*/ 0, O_STATIC | O_PUBLIC, /*m_section*/ "", Mask::TYPED},
        {PASSWORD_CONFIRM, "Confirm password:", "", /*m_width*/ 40, /*m_fieldOptsOn*/ 0, O_STATIC | O_PUBLIC, /*m_section*/ "", Mask::TYPED},
        DialogField::CheckBox(SHOW_PASSWORD, "Show password")};

    auto f_validate = std::bind(&ChangePasswordDlg::ValidateForm, this, _1);
    auto f_inputHandler = std::bind(&ChangePasswordDlg::InputHandler, this, _1, _2, _3);
    Dialog dialog(app_, fields, /*readOnly*/ false, f_validate, nullptr, f_inputHandler);
    dialog.SetCheckHandler([](Dialog &d, DialogFieldId /*id*/, bool checked) {
        ShowPasswords(d, checked, {FT_PASSWORD}, PASSWORD_CONFIRM);
    });
    DialogResult result = dialog.Show(parent, "Change Password");
    if (result == DialogResult::OK)
    {
        password_ = dialog.GetValue(FT_PASSWORD);
    }

    return result;
}

ChangePasswordDlg::~ChangePasswordDlg()
{
    ZeroString(password_);
}
