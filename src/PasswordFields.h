/* Copyright 2026 Ian Boisvert */
#ifndef HAVE_PASSWORDFIELDS_H
#define HAVE_PASSWORDFIELDS_H

#include <optional>
#include <string>
#include <vector>
#include "Dialog.h"

/**
 * The "Show password" check box of the dialogs that take a password, toggled with Space or
 * ^V. Past the ids the dialogs give their own fields.
 */
constexpr DialogFieldId SHOW_PASSWORD = DIALOG_FIELD_ID_FIRST + 100;

/** The result of `CheckNewPassword()` */
enum class NewPasswordCheck
{
    OK,
    /** The confirmation isn't the password */
    MISMATCH,
    /** The password is empty, which the user must confirm */
    EMPTY,
};

/**
 * Check a new password typed in a dialog.
 * @param shown The password is shown, so there is no confirmation: `confirm` is ignored
 */
NewPasswordCheck CheckNewPassword(const std::string &password, const std::string &confirm, bool shown);

/**
 * Show the text of the password fields of `dialog`, or hide it, for the "Show password" check
 * box. While the passwords are shown, the confirmation field `confirm` is taken out of the
 * dialog: typing the password twice adds nothing when it can be seen. It is cleared when it
 * is taken out and when it comes back, so a hidden password must be typed twice again.
 */
void ShowPasswords(Dialog &dialog, bool show, const std::vector<DialogFieldId> &passwords,
    std::optional<DialogFieldId> confirm);

/** ^V toggles the "Show password" check box. @returns `true` if `ch` is ^V */
bool ToggleShowPassword(Dialog &dialog, int ch);

#endif // #ifndef HAVE_PASSWORDFIELDS_H
