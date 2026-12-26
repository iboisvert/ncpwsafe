/* Copyright 2022 Ian Boisvert */

#include <algorithm>
#include <climits>
#include <cwchar>

#include "AutoSignOff.h"
#include "Dialog.h"
#include "MessageBox.h"
#include "Utils.h"
#include "Label.h"

static_assert(KEY_ALT(' ') > MAX_COMMAND, "form_driver() would take Alt keys for requests");

/** Columns between the buttons */
static constexpr int BUTTON_GAP = 2;

static const DialogField &GetDialogField(const FIELD *field)
{
    return *static_cast<const DialogField *>(field_userptr(field));
}

/** The text of a check box field: the box, then its text */
static std::string CheckBoxText(const DialogField &df, bool checked)
{
    return (checked ? "[x] " : "[ ] ") + df.m_value;
}

/** Columns of a field */
static int FieldWidth(const DialogField &df)
{
    return df.m_kind == FieldKind::CHECK_BOX ? DisplayWidth(CheckBoxText(df, false)) : df.m_width;
}

Dialog::~Dialog()
{
    for (auto &[ft, value] : values_)
    {
        ZeroString(value);
    }
    if (form_ == nullptr)
    {
        FreeFields();
    }
}

Dialog &Dialog::SetOkLabel(const std::string &label)
{
    assert(form_ == nullptr);
    ok_label_ = label;
    // The buttons are made for their names
    FreeFields();
    ConstructFields();
    return *this;
}

Dialog &Dialog::SetActiveField(DialogFieldId ft)
{
    active_field_ = GetField(ft);
    return *this;
}

const DialogField *Dialog::GetActiveField() const
{
    if (form_ == nullptr)
    {
        return nullptr;
    }
    FIELD *field = current_field(form_);
    if (field)
    {
        return static_cast<DialogField *>(field_userptr(field));
    }
    return nullptr;
}

// FIXME IMB 2022-11-15 Either calculate dialog size from width of fields
//   or calculate field width from dialog size

void Dialog::ConstructFields()
{
    fields_.clear();
    text_areas_.clear();
    hidden_.clear();
    max_field_width_ = 0;

    buttons_.clear();
    if (!read_only_)
    {
        buttons_.push_back({DIALOG_BUTTON_OK, "", "< " + ok_label_ + " >", 0, 0, 0});
    }
    buttons_.push_back({DIALOG_BUTTON_CANCEL, "", read_only_ ? "< Close >" : "< Cancel >", 0, 0, 0});
    int buttons_width = -BUTTON_GAP;
    for (DialogField &button : buttons_)
    {
        button.m_width = DisplayWidth(button.m_value);
        button.m_fieldOptsOff = O_EDIT;
        button.m_kind = FieldKind::BUTTON;
        buttons_width += button.m_width + BUTTON_GAP;
    }
    max_field_width_ = buttons_width;

    auto add_field = [this](const DialogField &df) {
        const int width = FieldWidth(df);
        if (width > max_field_width_) max_field_width_ = width;

        const int height = std::max(1, df.m_height);
        // The rows are given by PlaceFields()
        FIELD *field = new_field(height, width, /*toprow*/ 0, /*leftcol*/ 0, /*offscreen*/ 0, /*nbuffers*/ 0);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-value"
        assert(("Unexpected field null", field));
#pragma GCC diagnostic pop
        // NOLINTNEXTLINE(cppcoreguidelines-pro-type-const-cast)
        set_field_userptr(field, const_cast<DialogField *>(&df));
        field_opts_on(field, df.m_fieldOptsOn);
        field_opts_off(field, df.m_fieldOptsOff);
        set_field_back(field, FieldBack(field, /*focus*/ false));
        if (df.m_mask != Mask::NONE)
        {
            set_field_fore(field, app_.GetTheme().Attr(Role::SECRET));
        }
        if (df.m_kind == FieldKind::CHECK_BOX)
        {
            set_field_buffer(field, /*buf*/ 0, CheckBoxText(df, /*checked*/ false).c_str());
        }
        else if (height > 1)
        {
            // The text is drawn over the field and edited by its TextArea, the field stays empty
            field_opts_on(field, O_STATIC);
            field_opts_off(field, O_EDIT);
            text_areas_.emplace(field, TextArea(df.m_value));
        }
        else
        {
            set_field_buffer(field, /*buf*/ 0, df.m_value.c_str());
            // A field holds what a terminal would show of its value: line breaks, tabs,
            // control characters and trailing spaces don't survive. The status is set again
            // when the field changes, until then FieldValue() gives the value itself.
            set_field_status(field, FALSE);
        }
        fields_.push_back(field);
    };
    for (const DialogField &df : dialog_fields_)
    {
        add_field(df);
    }
    for (const DialogField &df : buttons_)
    {
        add_field(df);
    }
    PlaceFields();
}

void Dialog::FreeFields()
{
    for (FIELD *field : fields_)
    {
        free_field(field);
    }
    fields_.clear();
    text_areas_.clear();
    hidden_.clear();
}

void Dialog::PlaceFields()
{
    // Fields are contained by a subwindow that is moved to align with labels
    sections_.clear();
    int row = 0;
    for (FIELD *field : fields_)
    {
        const DialogField &df = GetDialogField(field);
        if (df.m_kind == FieldKind::BUTTON || hidden_.count(field) != 0)
            continue;
        if (!df.m_section.empty())
        {
            // A blank row between sections, then the heading
            if (row > 0) ++row;
            sections_.emplace_back(row++, df.m_section);
        }
        move_field(field, row, /*col*/ 0);
        row += std::max(1, df.m_height);
    }

    // A blank row, then the buttons at the right
    ++row;
    int width = -BUTTON_GAP;
    for (const DialogField &button : buttons_)
    {
        width += button.m_width + BUTTON_GAP;
    }
    int col = max_field_width_ - width;
    for (FIELD *field : fields_)
    {
        const DialogField &df = GetDialogField(field);
        if (df.m_kind != FieldKind::BUTTON)
            continue;
        move_field(field, row, col);
        col += df.m_width + BUTTON_GAP;
    }
    content_rows_ = row + 1;
}

attr_t Dialog::FieldBack(const FIELD *field, bool focus) const
{
    const Theme &theme = app_.GetTheme();
    if (focus)
    {
        return theme.Attr(Role::FIELD_FOCUS);
    }
    return theme.Attr(GetDialogField(field).m_kind == FieldKind::TEXT ? Role::FIELD : Role::NORMAL);
}

DialogResult Dialog::Show(WINDOW *parent, const std::string &title)
{
    parent_win_ = parent;

    InitTUI(title);

    touchwin(parent);
    update_panels();
    doupdate();

    DialogResult result = DialogResult::CANCEL;
    {
        ScopedResizeHandler resize_handler(app_, [this]() { OnResize(); });
        try
        {
            result = ProcessInput();
        }
        catch (...)
        {
            // AutoSignOff, or an error: the fields may hold a password, so scramble them
            // before unwinding (#53)
            RandomizeBuffers();
            EndTUI();
            throw;
        }
    }

    RandomizeBuffers();

    EndTUI();

    touchwin(parent);
    update_panels();
    doupdate();

    return result;
}

void Dialog::CalcGeometry(int &nlines, int &ncols, int &begin_y, int &begin_x, int &label_width) const
{
    label_width = 0;
    for (const DialogField &field : dialog_fields_)
    {
        // FIXME Correctly count number of characters in current locale, not number of bytes
        label_width = std::max(label_width, static_cast<int>(field.m_label.size()));
    }

    int max_y = 0, max_x = 0, beg_x = 0, beg_y = 0;
    getmaxyx(parent_win_, max_y, max_x);
    getbegyx(parent_win_, beg_y, beg_x);
    // A blank row above the fields
    int content_nlines = content_rows_ + 1;
    int content_ncols = max_field_width_ + label_width + 1;
    begin_y = std::max(0, (max_y - content_nlines + beg_y) / 2);
    begin_x = std::max(0, (max_x - content_ncols + beg_x) / 2);

    // Add space for border
    nlines = content_nlines + 2;
    ncols = content_ncols + 4;
}

void Dialog::InitTUI(const std::string &title)
{
    title_ = title;
    // Fields may have been hidden since they were made
    PlaceFields();

    int nlines = 0, ncols = 0, begin_y = 0, begin_x = 0, label_width = 0;
    CalcGeometry(nlines, ncols, begin_y, begin_x, label_width);

    win_ = newwin(nlines, ncols, begin_y, begin_x);
    panel_ = new_panel(win_);

    CreateForm(label_width);

    if (active_field_ != nullptr)
    {
        set_current_field(form_, active_field_);
    }

    form_driver(form_, REQ_END_LINE);
    DrawTextAreas();

    // Reset cursor for input fields
    save_cursor_ = curs_set(1);
    ShowCursor();
}

void Dialog::CreateForm(int label_width)
{
    // Enable keypad so curses interprets function keys
    keypad(win_, TRUE);
    box(win_, 0, 0);

    const Theme &theme = app_.GetTheme();
    const std::string title = " " + title_ + " ";
    Label::Write(win_, /*y*/ 0, /*begin_x*/ 2, getmaxx(win_), title.c_str(), theme.Attr(Role::TITLE), JUSTIFY_CENTER);

    int label_begin_x = 2, form_begin_y = 2, form_begin_x = label_width + label_begin_x + 1;
    form_fields_.clear();
    for (FIELD *field : fields_)
    {
        if (hidden_.count(field) == 0)
            form_fields_.push_back(field);
    }
    form_fields_.push_back(nullptr);
    form_ = new_form(form_fields_.data());
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-value"
    assert(("Unexpected form null", form_));
#pragma GCC diagnostic pop
    form_opts_off(form_, O_BS_OVERLOAD);
    set_form_userptr(form_, this);
    set_field_init(form_, &Dialog::FieldInit);
    set_field_term(form_, &Dialog::FieldTerm);
    set_form_win(form_, win_);
    int form_nlines = 0, form_ncols = 0;
    scale_form(form_, &form_nlines, &form_ncols);
    form_win_ = derwin(win_, form_nlines, form_ncols, form_begin_y, form_begin_x);
    set_form_sub(form_, form_win_);
    post_form(form_);

    for (FIELD *field : fields_)
    {
        const DialogField &df = GetDialogField(field);
        if (df.m_label.empty() || hidden_.count(field) != 0)
            continue;
        int rows = 0, cols = 0, frow = 0, fcol = 0, nrow = 0, nbuf = 0;
        field_info(field, &rows, &cols, &frow, &fcol, &nrow, &nbuf);
        Label::Write(win_, form_begin_y + frow, label_begin_x, /*width*/ 0, df.m_label.c_str(), theme.Attr(Role::LABEL));
    }

    // "Section ─────────"
    const int rule_end = getmaxx(win_) - 2;
    for (const auto &[row, section] : sections_)
    {
        const int y = form_begin_y + row;
        Label::Write(win_, y, label_begin_x, /*width*/ 0, section.c_str(), theme.Attr(Role::HEADING));
        const int rule_x = label_begin_x + DisplayWidth(section) + 1;
        if (rule_x < rule_end)
        {
            mvwhline(win_, y, rule_x, ACS_HLINE | theme.Attr(Role::MUTED), rule_end - rule_x);
        }
    }

    DrawMasks();
    DrawTextAreas();
}

void Dialog::FieldInit(FORM *form)
{
    const Dialog *dialog = static_cast<const Dialog *>(form_userptr(form));
    FIELD *field = current_field(form);
    set_field_back(field, dialog->FieldBack(field, /*focus*/ true));
    if (GetDialogField(field).m_mask != Mask::NONE)
    {
        // A shown secret takes the colours of the focus, as other text does
        set_field_fore(field, A_NORMAL);
    }
}

void Dialog::FieldTerm(FORM *form)
{
    const Dialog *dialog = static_cast<const Dialog *>(form_userptr(form));
    FIELD *field = current_field(form);
    set_field_back(field, dialog->FieldBack(field, /*focus*/ false));
    if (GetDialogField(field).m_mask != Mask::NONE)
    {
        set_field_fore(field, dialog->app_.GetTheme().Attr(Role::SECRET));
        if (!HasFieldOpts(field, O_PUBLIC))
        {
            // A hidden field is edited in a window of its own, which ncurses frees as it is
            // when the cursor leaves the field. The text is already in the field's buffer
            werase(form->w);
        }
    }
}

void Dialog::DrawMasks()
{
    if (form_ == nullptr || form_win_ == nullptr)
        return;
    const Theme &theme = app_.GetTheme();
    const char *bullet = theme.Sym(Symbol::BULLET);
    const FIELD *current = current_field(form_);
    bool synced = false;
    for (FIELD *field : fields_)
    {
        const DialogField &df = GetDialogField(field);
        if (df.m_mask == Mask::NONE || HasFieldOpts(field, O_PUBLIC) || hidden_.count(field) != 0)
            continue;
        if (field == current && !synced)
        {
            // The text being typed is in the form until it is copied to the field buffer
            form_driver(form_, REQ_VALIDATION);
            synced = true;
        }
        std::string text = FieldText(field);
        int bullets = 0;
        if (!text.empty())
        {
            // Always 8 for a stored secret, so the mask doesn't give away the length
            bullets = df.m_mask == Mask::STORED ? 8 : DisplayWidth(text);
        }
        ZeroString(text);
        if (bullets == 0 && df.m_mask == Mask::STORED)
            continue;  // Empty: nothing to hide

        int rows = 0, cols = 0, frow = 0, fcol = 0, nrow = 0, nbuf = 0;
        field_info(field, &rows, &cols, &frow, &fcol, &nrow, &nbuf);
        const attr_t attrs =
            field == current ? FieldBack(field, /*focus*/ true) : theme.Attr(Role::SECRET) | FieldBack(field, false);
        ScopedAttr secret(form_win_, attrs);
        wmove(form_win_, frow, fcol);
        for (int x = 0; x < cols; ++x)
        {
            waddstr(form_win_, x < bullets ? bullet : " ");
        }
    }
    wsyncup(form_win_);
    // Put the cursor back where the form has it
    pos_form_cursor(form_);
}

void Dialog::ShowCursor()
{
    const DialogField *field = GetActiveField();
    curs_set(field == nullptr || field->m_kind == FieldKind::TEXT ? 1 : 0);
}

void Dialog::OnResize()
{
    RebuildForm(/*resize*/ true);
}

void Dialog::QueueFieldOpts(FIELD *field, Field_Options on, Field_Options off)
{
    if (form_ == nullptr)
    {
        field_opts_on(field, on);
        field_opts_off(field, off);
        return;
    }
    pending_opts_.push_back({field, on, off});
    rebuild_pending_ = true;
}

void Dialog::RebuildForm(bool resize)
{
    int nlines = 0, ncols = 0, begin_y = 0, begin_x = 0, label_width = 0;
    WINDOW *win = nullptr;
    if (resize)
    {
        CalcGeometry(nlines, ncols, begin_y, begin_x, label_width);
        win = newwin(nlines, ncols, begin_y, begin_x);
        if (win == nullptr)
        {
            // The dialog doesn't fit on the screen, leave it as ncurses truncated it.
            // It will be laid out again when the terminal is made large enough.
            return;
        }
    }
    rebuild_pending_ = false;

    // Synchronize the field buffers with the form window before
    // the form is destroyed, the fields retain their values
    form_driver(form_, REQ_VALIDATION);
    FIELD *field = current_field(form_);

    unpost_form(form_);
    free_form(form_);
    form_ = nullptr;
    delwin(form_win_);
    form_win_ = nullptr;

    for (const FieldOpts &opts : pending_opts_)
    {
        field_opts_on(opts.field, opts.on);
        field_opts_off(opts.field, opts.off);
    }
    pending_opts_.clear();
    PlaceFields();
    if (field != nullptr && hidden_.count(field) != 0)
    {
        // The cursor goes to the field before the one hidden
        auto it = std::find(fields_.begin(), fields_.end(), field);
        field = nullptr;
        while (it != fields_.begin())
        {
            --it;
            if (hidden_.count(*it) == 0 && HasFieldOpts(*it, O_ACTIVE))
            {
                field = *it;
                break;
            }
        }
    }

    if (!resize)
    {
        // The dialog may have grown or shrunk
        CalcGeometry(nlines, ncols, begin_y, begin_x, label_width);
        win = newwin(nlines, ncols, begin_y, begin_x);
    }
    if (win != nullptr)
    {
        // Replacing the window keeps the panel's position in the panel stack
        replace_panel(panel_, win);
        delwin(win_);
        win_ = win;
    }
    else
    {
        werase(win_);
    }

    CreateForm(label_width);

    if (field != nullptr)
    {
        set_current_field(form_, field);
    }
    form_driver(form_, REQ_END_LINE);
    // Moving to the field blanked the masked fields that it left and went to
    DrawMasks();
    DrawTextAreas();
    ShowCursor();

    // After a resize, PWSafeApp::HandleResize() updates the screen
    if (!resize)
    {
        // What the dialog covered before is drawn again
        for (PANEL *below = panel_below(panel_); below != nullptr; below = panel_below(below))
        {
            touchwin(panel_window(below));
        }
        touchwin(stdscr);
        update_panels();
        doupdate();
    }
}

void Dialog::EndTUI()
{
    unpost_form(form_);
    free_form(form_);
    form_ = nullptr;
    FreeFields();

    del_panel(panel_);
    panel_ = nullptr;
    delwin(form_win_);
    form_win_ = nullptr;
    delwin(win_);
    win_ = nullptr;

    curs_set(save_cursor_);
}

std::string Dialog::FieldValue(const FIELD *field) const
{
    const DialogField &df = GetDialogField(field);
    if (df.m_kind == FieldKind::CHECK_BOX)
    {
        return IsChecked(df.m_fieldType) ? "1" : "";
    }
    auto area = text_areas_.find(field);
    if (area != text_areas_.end())
    {
        return area->second.Text();
    }
    if (!field_status(field))
    {
        return static_cast<const DialogField *>(field_userptr(field))->m_value;
    }
    return FieldText(field);
}

/** Copy data from form fields to values array */
void Dialog::SaveData()
{
    for (const FIELD *field : fields_)
    {
        const DialogField &df = GetDialogField(field);
        if (df.m_kind != FieldKind::BUTTON)
        {
            // The value of an earlier attempt to save may be a password
            std::string &value = values_[df.m_fieldType];
            ZeroString(value);
            value = FieldValue(field);
        }
    }
}

bool Dialog::Save()
{
    if (read_only_)
    {
        return false;
    }
    // Required to synchronize window to buffer
    form_driver(form_, REQ_VALIDATION);
    SaveData();
    return ValidateForm();
}

bool Dialog::Cancel()
{
    if (read_only_)
    {
        return true;
    }
    // Required to synchronize window to buffer
    form_driver(form_, REQ_VALIDATION);
    SaveData();
    return DiscardChanges();
}

DialogResult Dialog::ProcessInput()
{
    DialogResult result = DialogResult::CANCEL;
    int ch = 0;
    wchar_t wch = 0;
    while ((ch = ReadKey(win_, wch)) != ERR)
    {
        if (ch == KEY_RESIZE)
        {
            app_.HandleResize();
            continue;
        }
        // A message is shown until the next key
        app_.ClearMessage();

        if (input_delegate_(*this, ch, result))
        {
            SaveData();
            goto done;
        }
        if (rebuild_pending_)
        {
            RebuildForm(/*resize*/ false);
        }

        const DialogField *active = GetActiveField();
        const FieldKind kind = active != nullptr ? active->m_kind : FieldKind::TEXT;
        const DialogFieldId active_id = active != nullptr ? active->m_fieldType : 0;
        if (TextArea *area = CurrentTextArea(); area != nullptr && TextAreaInput(*area, ch, wch))
        {
            DrawTextAreas();
            continue;
        }
        if (kind == FieldKind::BUTTON && (ch == '\n' || ch == KEY_ENTER || ch == ' '))
        {
            // Press the button
            ch = active_id == DIALOG_BUTTON_OK ? KEY_CTRL('S') : KEY_ESC;
        }

        switch (ch)
        {
        case KEY_CTRL('G'): {
            // Not over win_, which is replaced when the terminal is resized
            app_.GetCommandBar().ShowHelp(parent_win_);
            break;
        }
        case KEY_CTRL('S'): {
            if (Save())
            {
                result = DialogResult::OK;
                goto done;
            }
            break;
        }
        case KEY_ESC:
        case KEY_CTRL('X'): {
            if (Cancel())
            {
                goto done;
            }
            break;
        }
        case ' ': {
            if (kind == FieldKind::CHECK_BOX)
            {
                SetChecked(active_id, !IsChecked(active_id));
            }
            else if (kind == FieldKind::TEXT && !read_only_)
            {
                form_driver(form_, ch);
            }
            break;
        }
        case '\n':
        case KEY_ENTER:
        case '\t':
        case KEY_DOWN: {
            /* Go to next field, after the last one to the buttons */
            form_driver(form_, REQ_NEXT_FIELD);
            /* Go to the end of the present buffer */
            /* Leaves nicely at the last character */
            form_driver(form_, REQ_END_LINE);
            if (TextArea *area = CurrentTextArea())
            {
                area->First();
            }
            break;
        }
        case KEY_BTAB:
        case KEY_UP: {
            /* Go to previous field */
            form_driver(form_, REQ_PREV_FIELD);
            form_driver(form_, REQ_END_LINE);
            if (TextArea *area = CurrentTextArea())
            {
                area->Last();
            }
            break;
        }
        case KEY_LEFT: {
            form_driver(form_, kind == FieldKind::BUTTON ? REQ_PREV_FIELD : REQ_LEFT_CHAR);
            break;
        }
        case KEY_RIGHT: {
            form_driver(form_, kind == FieldKind::BUTTON ? REQ_NEXT_FIELD : REQ_RIGHT_CHAR);
            break;
        }
        case KEY_HOME: {
            form_driver(form_, REQ_BEG_LINE);
            break;
        }
        case KEY_END: {
            form_driver(form_, REQ_END_LINE);
            break;
        }
        case KEY_BACKSPACE: {
            if (!read_only_)
            {
                form_driver(form_, REQ_DEL_PREV);
            }
            break;
        }
        case KEY_DC: {
            if (!read_only_)
            {
                form_driver(form_, REQ_DEL_CHAR);
            }
            break;
        }
        case KEY_WIDE_CHAR: {
            if (!read_only_)
            {
                form_driver_w(form_, CURSES_OK, wch);
            }
            break;
        }
        default: {
            // Alt keys are past the form's requests, which it doesn't take for characters
            if (!read_only_ && ch < KEY_MAX)
            {
                form_driver(form_, ch);
            }
            break;
        }
        }
        if (rebuild_pending_)
        {
            RebuildForm(/*resize*/ false);
        }
        DrawMasks();
        DrawTextAreas();
        ShowCursor();
    }

done:
    return result;
}

bool Dialog::ValidateForm()
{
    return validate_callback_ ? validate_callback_(*this) : true;
}

bool Dialog::DiscardChanges()
{
    return discard_changes_callback_ ? discard_changes_callback_(*this) : true;
}

void Dialog::RandomizeBuffers()
{
    std::vector<FIELD *> fields = fields_;
    fields.push_back(nullptr);
    ZeroFieldsBuffer(fields.data());
    for (auto &[field, area] : text_areas_)
    {
        area.Clear();
    }
}

TextArea *Dialog::CurrentTextArea()
{
    if (form_ == nullptr)
    {
        return nullptr;
    }
    auto area = text_areas_.find(current_field(form_));
    return area != text_areas_.end() ? &area->second : nullptr;
}

bool Dialog::TextAreaInput(TextArea &area, int ch, wchar_t wch)
{
    int rows = 0, cols = 0, frow = 0, fcol = 0, nrow = 0, nbuf = 0;
    field_info(current_field(form_), &rows, &cols, &frow, &fcol, &nrow, &nbuf);
    switch (ch)
    {
    case KEY_LEFT:
        area.Left();
        return true;
    case KEY_RIGHT:
        area.Right();
        return true;
    case KEY_HOME:
        area.Home();
        return true;
    case KEY_END:
        area.End();
        return true;
    case KEY_UP:
        return area.Up(cols);
    case KEY_DOWN:
        return area.Down(cols);
    case '\n':
    case KEY_ENTER:
        // Enter goes to the next field in a read-only dialog
        if (read_only_)
            return false;
        area.NewLine();
        return true;
    case KEY_BACKSPACE:
        if (!read_only_)
            area.Backspace();
        return true;
    case KEY_DC:
        if (!read_only_)
            area.Delete();
        return true;
    case KEY_WIDE_CHAR:
        if (!read_only_)
        {
            char buf[MB_LEN_MAX];
            std::mbstate_t state{};
            const size_t n = std::wcrtomb(buf, wch, &state);
            if (n != static_cast<size_t>(-1))
                area.Insert(std::string_view(buf, n));
        }
        return true;
    default:
        if (ch >= ' ' && ch < 0x7f)
        {
            if (!read_only_)
                area.Insert(std::string(1, static_cast<char>(ch)));
            return true;
        }
        return false;
    }
}

void Dialog::DrawTextAreas()
{
    if (form_ == nullptr || form_win_ == nullptr || text_areas_.empty())
        return;
    const Theme &theme = app_.GetTheme();
    const FIELD *current = current_field(form_);
    int cursor_y = -1, cursor_x = -1;
    for (auto &[field, area] : text_areas_)
    {
        int rows = 0, cols = 0, frow = 0, fcol = 0, nrow = 0, nbuf = 0;
        field_info(field, &rows, &cols, &frow, &fcol, &nrow, &nbuf);
        const bool focus = field == current;
        const int top = area.ScrollTop(cols, rows);
        const std::vector<TextArea::Row> layout = area.Layout(cols);
        ScopedAttr attrs(form_win_, theme, focus ? Role::FIELD_FOCUS : Role::FIELD);
        for (int y = 0; y < rows; ++y)
        {
            // NOLINTNEXTLINE(bugprone-misplaced-widening-cast)
            const size_t i = static_cast<size_t>(top + y);
            const std::string text = i < layout.size() ? area.RowText(layout[i]) : std::string{};
            mvwaddstr(form_win_, frow + y, fcol, text.c_str());
            for (int x = DisplayWidth(text); x < cols; ++x)
                waddch(form_win_, ' ');
        }
        if (focus)
        {
            int row = 0, col = 0;
            area.CursorPosition(cols, row, col);
            cursor_y = frow + row - top;
            // At the end of a full row the cursor stays on its last column
            cursor_x = fcol + std::min(col, cols - 1);
        }
    }
    if (cursor_y >= 0)
        wmove(form_win_, cursor_y, cursor_x);
    wsyncup(form_win_);
    if (cursor_y >= 0)
        wcursyncup(form_win_);
}

FIELD *Dialog::GetField(DialogFieldId ft) const
{
    FIELD *retval = nullptr;
    auto it = std::find_if(fields_.begin(), fields_.end(), [ft](FIELD *field){
        return GetDialogField(field).m_fieldType == ft;
    });
    if (it != fields_.end())
    {
        retval = *it;
    }
    return retval;
}

/** Sets the value of a curses `FIELD` for the given field id */
void Dialog::SetField(DialogFieldId ft, const std::string &value)
{
    FIELD *field = GetField(ft);
    assert(field != nullptr);
    if (field == nullptr)
    {
        return;
    }
    auto area = text_areas_.find(field);
    if (area != text_areas_.end())
    {
        area->second.SetText(value);
        DrawTextAreas();
    }
    else
    {
        set_field_buffer(field, /*buf*/0, value.c_str());
    }
}

const std::string &Dialog::GetValue(DialogFieldId ft) const
{
    return values_.at(ft);
}

std::string Dialog::GetCurrentValue(DialogFieldId ft)
{
    // Commit pending edits in the active field to its buffer
    form_driver(form_, REQ_VALIDATION);
    FIELD *field = GetField(ft);
    assert(field != nullptr);
    return field != nullptr ? FieldValue(field) : std::string{};
}

bool Dialog::IsChecked(DialogFieldId ft) const
{
    FIELD *field = GetField(ft);
    assert(field != nullptr);
    const char *buf = field != nullptr ? field_buffer(field, 0) : nullptr;
    return buf != nullptr && buf[0] != '\0' && buf[1] == 'x';
}

void Dialog::SetChecked(DialogFieldId ft, bool checked)
{
    if (IsChecked(ft) == checked)
    {
        return;
    }
    FIELD *field = GetField(ft);
    if (field == nullptr)
    {
        return;
    }
    set_field_buffer(field, /*buf*/ 0, CheckBoxText(GetDialogField(field), checked).c_str());
    if (check_handler_)
    {
        check_handler_(*this, ft, checked);
    }
}

void Dialog::ShowText(DialogFieldId ft, bool show)
{
    FIELD *field = GetField(ft);
    assert(field != nullptr);
    if (field == nullptr)
    {
        return;
    }
    if (show)
        QueueFieldOpts(field, O_PUBLIC, 0);
    else
        QueueFieldOpts(field, 0, O_PUBLIC);
}

void Dialog::HideField(DialogFieldId ft, bool hide)
{
    FIELD *field = GetField(ft);
    assert(field != nullptr);
    if (field == nullptr || (hidden_.count(field) != 0) == hide)
    {
        return;
    }
    if (hide)
        hidden_.insert(field);
    else
        hidden_.erase(field);
    if (form_ != nullptr)
    {
        rebuild_pending_ = true;
    }
}

bool Dialog::IsHidden(DialogFieldId ft) const
{
    FIELD *field = GetField(ft);
    return field != nullptr && hidden_.count(field) != 0;
}
