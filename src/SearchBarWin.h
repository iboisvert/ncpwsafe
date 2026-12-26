/* Copyright 2020 Ian Boisvert */
#pragma once

#include <functional>
#include <tuple>
#include "libncurses.h"
#include "PWSafeApp.h"
#include "Dialog.h"

class AccountsWin;

/**
 * The first account after `from` in `records` whose title, name, user name or notes contain
 * `query`, ignoring case, wrapping around to the first account. With `from` `nullptr` (no
 * account is selected), the search starts at the first account.
 * @returns The account, which is `from` if no other account matches, or `nullptr` if none does
 */
const AccountRecord *FindNextMatch(const AccountRecords &records, const AccountRecord *from, const std::string &query);

class SearchBarWin
{
public:
    /**
     * @param layout_win The search bar is displayed in a window with the
     * same size and position as `layout_win`
     */
    SearchBarWin(PWSafeApp &app, WINDOW *layout_win, AccountsWin &accounts_win)
        : app_(app), accounts_win_(accounts_win), layout_win_(layout_win), fields_{nullptr, nullptr}
    {
    }

    /** Frees the windows and form if `Show()` didn't, e.g. when `AutoSignOff` passed through it */
    ~SearchBarWin()
    {
        if (win_ != nullptr)
        {
            EndTUI();
        }
    }

    SearchBarWin(const SearchBarWin &) = delete;
    SearchBarWin &operator=(const SearchBarWin &) = delete;

    /**
     * Show the search bar until Enter (`DialogResult::OK`, the selection is kept) or Esc
     * (`DialogResult::CANCEL`, the selection goes back to where it was)
     */
    DialogResult Show();

    /** The text searched for */
    const std::string &Query() const
    {
        return query_;
    }

private:
    void UpdateQueryString();
    /**
     * Find the next match from the current match position.
     * Does not update the current match.
     */
    AccountRecords::iterator FindNextImpl(AccountRecords::iterator &start_iter);
    bool FindNext();
    void ResetSavedMatch();
    void ResetLastMatch();
    void SetSelection(AccountRecords::const_iterator it);

    void InitTUI();
    /** Create the search bar window and form */
    void CreateWindows();
    /** Destroy the search bar form and its subwindow */
    void DestroyForm();
    /** Lay out the search bar after the terminal has been resized */
    void OnResize();
    void EndTUI();
    DialogResult ProcessInput();

    PWSafeApp &app_;
    AccountsWin &accounts_win_;
    std::string query_;
    AccountList::Position save_position_;      ///< Row selected when search bar opened
    AccountRecords::iterator save_match_;      ///< Account selected when search bar opened, end() for a group heading
    AccountRecords::iterator last_match_;      ///< Item selected after last "Find Next"
    AccountRecords::iterator transient_match_; ///< Item selected while typing query

    WINDOW *layout_win_;
    WINDOW *win_ = nullptr;
    PANEL *panel_ = nullptr;
    FORM *form_ = nullptr;
    WINDOW *form_win_ = nullptr;
    FIELD *fields_[2] = {nullptr, nullptr};
    int save_cursor_ = 0;
};
