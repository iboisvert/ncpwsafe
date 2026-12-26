/* Copyright 2026 Ian Boisvert */
#include "PasswordFields.h"
#include "Utils.h"

NewPasswordCheck CheckNewPassword(const std::string &password, const std::string &confirm, bool shown)
{
    if (!shown && password != confirm)
    {
        return NewPasswordCheck::MISMATCH;
    }
    if (password.empty())
    {
        return NewPasswordCheck::EMPTY;
    }
    return NewPasswordCheck::OK;
}

void ShowPasswords(Dialog &dialog, bool show, const std::vector<DialogFieldId> &passwords,
    std::optional<DialogFieldId> confirm)
{
    for (DialogFieldId id : passwords)
    {
        dialog.ShowText(id, show);
    }
    if (confirm)
    {
        dialog.SetField(*confirm, "");
        dialog.HideField(*confirm, show);
    }
}

bool ToggleShowPassword(Dialog &dialog, int ch)
{
    if (ch != KEY_CTRL('V'))
    {
        return false;
    }
    dialog.SetChecked(SHOW_PASSWORD, !dialog.IsChecked(SHOW_PASSWORD));
    return true;
}
