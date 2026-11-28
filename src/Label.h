/* Copyright 2022 Ian Boisvert */
#pragma once

#include <cstring>

#include "PWSafeApp.h"

class Label
{
public:
    Label(WINDOW *win, int y, int x, int width = 0, attr_t attrs = A_NORMAL, int justification = JUSTIFY_LEFT)
        : win_(win), m_y(y), m_x(x), m_width(width), m_attrs(attrs), m_justification(justification)
    {
    }

    Label()
    {
    }

    static int Write(
        WINDOW *win, int y, int x, int width, const char *msg, attr_t attrs = A_NORMAL, int justification = JUSTIFY_LEFT)
    {
        if (attrs)
            wattr_on(win, attrs, nullptr);
        if (justification != JUSTIFY_LEFT) x = CalcX(x, width, static_cast<int>(strlen(msg)), justification);
        int retval = mvwaddstr(win, y, x, msg);
        if (attrs)
            wattr_off(win, attrs, nullptr);
        return retval;
    }

    static int WriteJustified(
        WINDOW *win, int y, int x, int width, const char *msg, int justification)
    {
        return Write(win, y, x, width, msg, /*attrs*/0, justification);
    }

    static int Write(WINDOW *win, int y, int x, const char *msg)
    {
        return mvwaddstr(win, y, x, msg);
    }

    int Clear(int ch = ' ')
    {
        assert(win_);
        return mvwhline(win_, m_y, m_x, ch, m_width);
    }

    int Write(const char *msg)
    {
        assert(win_);
        return Label::Write(win_, m_y, m_x, m_width, msg, m_attrs, m_justification);
    }

    int Rewrite(const char *msg)
    {
        Clear();
        return Write(msg);
    }

private:
    /**
     * @param x Start column
     * @param width Width of field
     * @param length Length of message
     * @param justification One of one NO_JUSTIFICATION,
       JUSTIFY_RIGHT, JUSTIFY_LEFT, or JUSTIFY_CENTER
    */
    static int CalcX(int x, int width, int length, int justification)
    {
        switch (justification)
        {
        // case JUSTIFY_LEFT:
        case JUSTIFY_RIGHT: {
            x = std::max(x, width - length);
            break;
        }
        case JUSTIFY_CENTER: {
            x = std::max(x, (width + x - length) / 2);
            break;
        }
        default:
            break;
        }
        return x;
    }
    WINDOW *win_ = nullptr;
    int m_y = 0, m_x = 0;
    int m_width = 0;
    attr_t m_attrs = A_NORMAL;
    int m_justification = JUSTIFY_LEFT;
};