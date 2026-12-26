/* Copyright 2020 Ian Boisvert */
#pragma once

#include "PWSafeApp.h"
#include "Dialog.h"
#include "Utils.h"
#include <string>
#include <vector>

typedef bool (*KeyHandler)(int ch, DialogResult &result);

/** 
 * Key handler for `MessageBox`. 
 * \param[out] result DialogResult::OK
 * \return `true` if `ch` is Enter or Esc.
 */
extern bool DefaultMessageBoxKeyHandler(int ch, DialogResult &result);

class MessageBox
{
public:
    explicit MessageBox(PWSafeApp &app): app_(app)
    {
    }

    /** 
     * Show the message box.
     * @returns The default return value is `RESULT_CANCEL`. The return value 
     * can be modified by `handler`.
     */
    DialogResult Show(WINDOW *parent, const std::string &msg, KeyHandler handler = &DefaultMessageBoxKeyHandler);

private:
    void InitTUI(WINDOW *parent, const std::string &msg);
    /** Create a window for the message box `lines`, centered on the parent window */
    WINDOW *NewWindow(const std::vector<std::string> &lines) const;
    /** Draw the message box border and message */
    void Draw();
    /** Lay out the message box after the terminal has been resized */
    void OnResize();
    void EndTUI();
    /** Input driver */
    DialogResult ProcessInput(KeyHandler handler);

    PWSafeApp &app_;
    
    WINDOW *parent_win_ = nullptr;
    std::string msg_;
    /** The message wrapped to fit the parent window */
    std::vector<std::string> lines_;
    WINDOW *win_ = nullptr;
    PANEL *panel_ = nullptr;
    int save_cursor_ = 0;
};


/**
 * Key handler for `MessageBox`.
 * \param[out] result DialogResult::YES if ch == 'y', DialogResult::NO if ch == 'n' or Esc,
 *                    otherwise unchanged
 * \return `true` if `ch` is 'y', 'n' or Esc, otherwise `false`.
 */
inline bool YesNoKeyHandler(int ch, DialogResult &result)
{
    if (ch == KEY_ESC)
    {
        result = DialogResult::NO;
        return true;
    }
    // tolower() takes only characters: function and Alt keys are past them
    if (ch >= 0 && ch < 0x80)
    {
        ch = tolower(ch);
    }
    if (ch == 'y')
    {
        result = DialogResult::YES;
        return true;
    }
    else if (ch == 'n')
    {
        result = DialogResult::NO;
        return true;
    }
    return false;
}
