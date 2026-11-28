/* Copyright 2022 Ian Boisvert */
#ifndef HAVE_DIALOG_H
#define HAVE_DIALOG_H

#include <functional>
#include <map>
#include <string>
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
    /**
     * A secret that isn't edited in the form: while the field isn't `O_PUBLIC`,
     * a fixed number of bullets is shown in it, rather than nothing
     */
    bool m_masked = false;
    /**
     * Rows. A field of more than one row is a `TextArea`: it keeps line breaks,
     * and the text that isn't edited stays as it is
     */
    int m_height = 1;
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
    void InitTUI(const std::string &title);
    /** Calculate the size and position of the dialog window, centered on the parent window */
    void CalcGeometry(int &nlines, int &ncols, int &begin_y, int &begin_x, int &label_width) const;
    /** Draw the dialog decorations and create and post the form in `win_` */
    void CreateForm(int label_width);
    /** Lay out the dialog after the terminal has been resized */
    void OnResize();
    void EndTUI();
    /** Input driver */
    DialogResult ProcessInput();
    /** Copy data from form fields to values array */
    void SaveData();
    /** Validate form field values */
    bool ValidateForm();
    /** If field value changed, ask for confirmation to quit */
    bool DiscardChanges();
    /** Scramble curses field buffers */
    void RandomizeBuffers();
    /** Draw the bullets of masked fields that are hidden, see `DialogField::m_masked` */
    void DrawMasks();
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

    WINDOW *parent_win_ = nullptr;
    WINDOW *win_ = nullptr;
    PANEL *panel_ = nullptr;
    WINDOW *form_win_ = nullptr;
    FORM *form_ = nullptr;
    std::vector<FIELD *> fields_;
    FIELD *active_field_ = nullptr;
    int save_cursor_ = 0;
};

#endif  //#ifndef HAVE_DIALOG_H