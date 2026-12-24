/* Copyright 2022 Ian Boisvert */
#ifndef HAVE_DIALOG_H
#define HAVE_DIALOG_H

#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>
#include "libpwsafe.h"
#include "libncurses.h"
#include "TextArea.h"

class PWSafeApp;

enum class DialogResult
{
    OK = 0,
    CANCEL,
    CONTINUE,
    YES,
    NO,
};

/**
 * Identifies a field of a dialog. Fields that hold an account field use its
 * `PwsFieldType`; other fields use ids from `DIALOG_FIELD_ID_FIRST` up, which
 * are past the range of `PwsFieldType` and so can't be stored in one
 */
typedef int DialogFieldId;
/** The first id that isn't a `PwsFieldType`, for fields such as password confirmations */
constexpr DialogFieldId DIALOG_FIELD_ID_FIRST = FT_END + 1;
/** The buttons every dialog ends with: Save (or another name, see `Dialog::SetOkLabel()`) */
constexpr DialogFieldId DIALOG_BUTTON_OK = -1;
/** Cancel, or Close in a read-only dialog */
constexpr DialogFieldId DIALOG_BUTTON_CANCEL = -2;

/** How the text of a secret field is hidden while it isn't `O_PUBLIC` */
enum class Mask
{
    /** Not a secret */
    NONE,
    /** A secret that isn't typed in the dialog: a fixed number of bullets, which don't give away its length */
    STORED,
    /** A secret that is typed: a bullet for each character, so typing can be seen */
    TYPED,
};

enum class FieldKind
{
    TEXT,
    /**
     * `[x]` or `[ ]` followed by its text (`m_value`), in the column of the fields, toggled
     * with Space, see `Dialog::SetChecked()`
     */
    CHECK_BOX,
    /** A button at the bottom of the dialog, added by `Dialog` itself */
    BUTTON,
};

struct DialogField
{
    DialogFieldId m_fieldType;
    std::string m_label;
    std::string m_value;
    int m_width;
    int m_fieldOptsOn;
    int m_fieldOptsOff;
    /** If not empty, a section heading shown above this field */
    std::string m_section = {};
    Mask m_mask = Mask::NONE;
    /**
     * Rows. A field of more than one row is a `TextArea`: it keeps line breaks,
     * and the text that isn't edited stays as it is
     */
    int m_height = 1;
    FieldKind m_kind = FieldKind::TEXT;

    /** A check box, unchecked, with `text` after the box. Its width is that of the box and text */
    static DialogField CheckBox(DialogFieldId id, std::string text)
    {
        return {id, /*m_label*/ "", std::move(text), /*m_width*/ 0, /*m_fieldOptsOn*/ 0, /*m_fieldOptsOff*/ O_EDIT,
            /*m_section*/ "", Mask::NONE, /*m_height*/ 1, FieldKind::CHECK_BOX};
    }
};

class Dialog;

/** @returns `false` */
inline bool DefaultInputDelegate(Dialog & /*dialog*/, int /*ch*/, DialogResult & /*result*/)
{
    return false;
}
/** @returns `true` */
inline bool DefaultFormValidate(const Dialog & /*dialog*/)
{
    return true;
}
/** @returns `true` */
inline bool DefaultDiscardChanges(const Dialog & /*dialog*/)
{
    return true;
}

class Dialog
{
public:
    /** \param[in,out] ch The input character, can be modified by the input handler to affect subsequent processing. */
    typedef std::function<bool(Dialog &, int &ch, DialogResult &)> InputHandler;
    typedef std::function<bool(const Dialog &)> Callback;
    /** Called when a check box is checked or unchecked */
    typedef std::function<void(Dialog &, DialogFieldId, bool checked)> CheckHandler;

    /**
     * @param validateCallback A function callback to validate form data when the user saves.
     * if `validateCallback` returns `false`, editing continues.
     * @param discardChangesCallback A function callback to confirm the user wants to discard changes
     * when the user cancels. If `discardChangesCallback` returns false, editing continues.
     * @param inputDelegate Delegate input first to this handler.
     * If `inputDelegate` returns `true` the dialog exits and `Show()` returns;
     * otherwise, input processing continues with the current character.
     * @returns The default return value is `DialogResult::CANCEL`. The return value
     * can be modified by `inputDelegate`.
     */
    Dialog(PWSafeApp &app, const std::vector<DialogField> &fields, bool readOnly = false,
        Callback validateCallback = &DefaultFormValidate, Callback discardChangesCallback = &DefaultDiscardChanges,
        InputHandler inputDelegate = &DefaultInputDelegate)
        : app_(app), dialog_fields_(fields), read_only_(readOnly), input_delegate_(inputDelegate),
          validate_callback_(validateCallback), discard_changes_callback_(discardChangesCallback)
    {
        ConstructFields();
    }
    /** Zeroes the values of the fields, which may hold passwords */
    ~Dialog();

    Dialog(const Dialog &) = delete;
    Dialog &operator=(const Dialog &) = delete;

    /** The name of the OK button, "Save" by default. Call before `Show()` */
    Dialog &SetOkLabel(const std::string &label);

    /** Call `handler` when a check box is checked or unchecked, by the user or `SetChecked()` */
    Dialog &SetCheckHandler(CheckHandler handler)
    {
        check_handler_ = std::move(handler);
        return *this;
    }

    /** Set the field to be active when the Dialog is initialized. */
    Dialog &SetActiveField(DialogFieldId fieldType);
    /** Gets the active field. */
    const DialogField *GetActiveField() const;

    DialogResult Show(WINDOW *parent, const std::string &title);

    PWSafeApp &GetApp() const
    {
        return app_;
    }

    WINDOW *GetWindow() const
    {
        return win_;
    }

    WINDOW *GetParentWindow() const
    {
        return parent_win_;
    }

    bool IsReadOnly() const
    {
        return read_only_;
    }

    /** Gets the curses `FIELD` for the given field id */
    FIELD *GetField(DialogFieldId ft) const;
    /** Sets the value of a curses `FIELD` for the given field id */
    void SetField(DialogFieldId ft, const std::string &value);
    /** Gets the value of the field with the given field id */
    const std::string &GetValue(DialogFieldId ft) const;
    /** Whether the check box `ft` is checked */
    bool IsChecked(DialogFieldId ft) const;
    /** Check or uncheck the check box `ft`, calling the check handler if it changes */
    void SetChecked(DialogFieldId ft, bool checked);
    /** Show the text of the secret field `ft` (see `DialogField::m_mask`), or hide it again */
    void ShowText(DialogFieldId ft, bool show);
    /**
     * Take the field `ft` and its label out of the dialog, which closes up, or put them back.
     * A hidden field keeps its value
     */
    void HideField(DialogFieldId ft, bool hide);
    /** Whether the field `ft` is hidden, see `HideField()` */
    bool IsHidden(DialogFieldId ft) const;

    /**
     * Gets the current, possibly unsaved, contents of the field with the given
     * field id. Unlike `GetValue()`, this can be called while the dialog is
     * processing input, e.g. from an input delegate.
     * \note Callers should `ZeroMemory()` the result if it holds a secret
     */
    std::string GetCurrentValue(DialogFieldId ft);

private:
    friend int DefaultInputHandler(Dialog &);

    void ConstructFields();
    /** Free the fields, see `ConstructFields()` */
    void FreeFields();
    /** Give each field that isn't hidden its row, the buttons last; the fields aren't in a form */
    void PlaceFields();
    void InitTUI(const std::string &title);
    /** Calculate the size and position of the dialog window, centered on the parent window */
    void CalcGeometry(int &nlines, int &ncols, int &begin_y, int &begin_x, int &label_width) const;
    /** Draw the dialog decorations and create and post the form in `win_` */
    void CreateForm(int label_width);
    /** Lay out the dialog after the terminal has been resized */
    void OnResize();
    /**
     * Make the form again, with the field options changed since (see `QueueFieldOpts()`) and
     * the fields that are hidden left out, in a new window for its size. ncurses doesn't
     * change the options of the field with the cursor while the form is shown.
     * @param resize `true` after the terminal has been resized: if the new window can't be
     * created, the dialog is left as it is
     */
    void RebuildForm(bool resize);
    /** Change the options of a field, at once if the form isn't shown, else in `RebuildForm()` */
    void QueueFieldOpts(FIELD *field, Field_Options on, Field_Options off);
    /** The attributes of a field: focused or not, and its kind */
    attr_t FieldBack(const FIELD *field, bool focus) const;
    void EndTUI();
    /** Input driver */
    DialogResult ProcessInput();
    /** Copy data from form fields to values array */
    void SaveData();
    /** Save, if the dialog isn't read-only and the fields are valid. @returns `true` to close */
    bool Save();
    /** Cancel, after asking if there are changes to discard. @returns `true` to close */
    bool Cancel();
    /** Validate form field values */
    bool ValidateForm();
    /** If field value changed, ask for confirmation to quit */
    bool DiscardChanges();
    /** Clear the curses field buffers, see `ZeroFieldsBuffer()` */
    void RandomizeBuffers();
    /** Draw the bullets of masked fields that are hidden, see `DialogField::m_mask` */
    void DrawMasks();
    /** Show the cursor in a text field, hide it on a check box or a button */
    void ShowCursor();
    /** Draw the text of multi-line fields over them, and the cursor if one has it */
    void DrawTextAreas();
    /** The text area of the field with the cursor, `nullptr` if it isn't multi-line */
    TextArea *CurrentTextArea();
    /**
     * Edit or move in the text area of the current field.
     * @returns `false` if the key is for the dialog, e.g. Down on the last row
     */
    bool TextAreaInput(TextArea &area, int ch, wchar_t wch);
    /**
     * The value of a field: the text of its text area; the value it was given if it
     * hasn't changed since; otherwise its contents (see `ConstructFields()`)
     */
    std::string FieldValue(const FIELD *field) const;
    /** Form hooks: highlight the field that has the cursor */
    static void FieldInit(FORM *form);
    static void FieldTerm(FORM *form);

    PWSafeApp &app_;

    const std::vector<DialogField> &dialog_fields_;
    bool read_only_ = false;
    InputHandler input_delegate_;
    Callback validate_callback_;
    Callback discard_changes_callback_;
    std::map<DialogFieldId, std::string> values_;
    int max_field_width_ = 0;
    /** Rows taken by the fields and section headings */
    int content_rows_ = 0;
    /** The row of each section heading, and its title */
    std::vector<std::pair<int, std::string>> sections_;
    /** The text of each multi-line field, see `DialogField::m_height` */
    std::map<const FIELD *, TextArea> text_areas_;
    std::string title_;
    std::string ok_label_ = "Save";
    /** The buttons, after the fields: OK and Cancel, or Close in a read-only dialog */
    std::vector<DialogField> buttons_;
    CheckHandler check_handler_;
    /** Fields taken out of the dialog, see `HideField()` */
    std::set<const FIELD *> hidden_;
    struct FieldOpts
    {
        FIELD *field;
        Field_Options on;
        Field_Options off;
    };
    /** Field options to change in `RebuildForm()` */
    std::vector<FieldOpts> pending_opts_;
    /** The form must be made again, see `RebuildForm()` */
    bool rebuild_pending_ = false;

    WINDOW *parent_win_ = nullptr;
    WINDOW *win_ = nullptr;
    PANEL *panel_ = nullptr;
    WINDOW *form_win_ = nullptr;
    FORM *form_ = nullptr;
    /** Every field, those of `dialog_fields_` then the buttons */
    std::vector<FIELD *> fields_;
    /** The fields in the form, those that aren't hidden, ending with `nullptr`. The form keeps a pointer to it */
    std::vector<FIELD *> form_fields_;
    FIELD *active_field_ = nullptr;
    int save_cursor_ = 0;
};

#endif  //#ifndef HAVE_DIALOG_H