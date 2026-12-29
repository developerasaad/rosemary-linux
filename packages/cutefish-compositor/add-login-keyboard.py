#!/usr/bin/env python3
# Copyright (c) 2026 Asaad Khan
# SPDX-License-Identifier: BSD-3-Clause

"""Add a touch keyboard to the Cutefish login and lock screens.

Run once in a cutefish-compositor checkout (commit 1140e12); the result is kept
as login-touch-keyboard.patch.
"""
import pathlib


def edit(path, old, new):
    p = pathlib.Path(path)
    s = p.read_text()
    assert s.count(old) == 1, (path, old)
    p.write_text(s.replace(old, new))


KEYBOARD = r'''// One key of the touch keyboard.
class KeyCap final : public Clickable
{
public:
    explicit KeyCap(const std::string &caption)
    {
        m_label = addChild<RaisedLabel>(caption.size() > 3 ? 14 : 20, 400, kWhite,
                                        kBlack.withAlpha(0.3));
        m_label->setText(caption);
        m_label->setElidedCentred();
        onPressedChanged = [this] { requestPaint(); };
    }

protected:
    void layout() override
    {
        const double height = m_label->sizeHint().height;
        m_label->setGeometry({0, centeredStart(geometry().height, height), geometry().width, height});
    }
    void paint(ui::Painter &painter) override
    {
        painter.drawRoundedRect(localRect(), {7, 0, ui::Corners::Circular},
                                white(isPressed() ? 0.45 : 0.18), 0, white(0));
    }

private:
    RaisedLabel *m_label;
};

// For devices with a touchscreen and no keys. Its keys go to the window like
// those of a real keyboard, so no other client is involved on a secure screen.
class TouchKeyboard final : public ui::View
{
public:
    static constexpr double kRow = 50;
    static constexpr double kGap = 6;
    static constexpr double kHeight = 4 * kRow + 5 * kGap;

    explicit TouchKeyboard(std::function<void(const ui::KeyEvent &)> send)
        : m_send(std::move(send))
    {
        addPage({"qwertyuiop", "asdfghjkl", "zxcvbnm"}, "\u21e7", "123");
        addPage({"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"}, "\u21e7", "123");
        addPage({"1234567890", "-/:;()$&@\"", ".,?!'"}, "#+=", "ABC");
        addPage({"[]{}#%^*+=", "_\\|~<>`", ".,?!'"}, "123", "ABC");
        show(Lower);
    }

protected:
    void layout() override
    {
        for (auto &page : m_pages) {
            page.view->setGeometry({0, 0, geometry().width, geometry().height});
            const double unit = (geometry().width - kGap) / 10;
            for (auto &key : page.keys) {
                key.cap->setGeometry({kGap / 2 + key.column * unit + kGap / 2,
                                      kGap + key.row * (kRow + kGap),
                                      key.width * unit - kGap, kRow});
            }
        }
    }

private:
    enum PageIndex { Lower, Upper, Numbers, Symbols };
    struct Key {
        KeyCap *cap;
        double column;
        int row;
        double width;
    };
    struct Page {
        ui::View *view;
        std::vector<Key> keys;
    };

    KeyCap *add(Page &page, const std::string &caption, double column, int row, double width)
    {
        auto *cap = page.view->addChild<KeyCap>(caption);
        page.keys.push_back({cap, column, row, width});
        return cap;
    }

    void addPage(const std::array<std::string, 3> &rows, const std::string &modifier,
                 const std::string &switcher)
    {
        const size_t index = m_pages.size();
        Page page {addChild<ui::View>(), {}};
        for (int row = 0; row < 3; ++row) {
            const std::string &characters = rows[row];
            double column = (10 - double(characters.size())) / 2;
            for (const char c : characters) {
                const std::string text(1, c);
                add(page, text, column++, row, 1)->onClicked = [this, text] {
                    send(uint32_t(uint8_t(text[0])), text);
                    if (m_current == Upper)
                        show(Lower);
                };
            }
        }
        add(page, modifier, 0, 2, 1.4)->onClicked = [this, index] {
            const std::array<PageIndex, 4> next {Upper, Lower, Symbols, Numbers};
            show(next[index]);
        };
        add(page, "\u232b", 8.6, 2, 1.4)->onClicked = [this] { send(XKB_KEY_BackSpace, {}); };
        add(page, switcher, 0, 3, 2)->onClicked = [this, index] {
            show(index < Numbers ? Numbers : Lower);
        };
        add(page, "space", 2, 3, 5.5)->onClicked = [this] { send(XKB_KEY_space, " "); };
        add(page, "return", 7.5, 3, 2.5)->onClicked = [this] { send(XKB_KEY_Return, {}); };
        m_pages.push_back(std::move(page));
    }

    void show(PageIndex page)
    {
        m_current = page;
        for (size_t i = 0; i < m_pages.size(); ++i) {
            m_pages[i].view->setVisible(i == size_t(page));
            m_pages[i].view->setEnabled(i == size_t(page));
        }
    }

    void send(uint32_t keysym, const std::string &text)
    {
        ui::KeyEvent event;
        event.key = keysym;
        event.text = text;
        m_send(event);
    }

    std::function<void(const ui::KeyEvent &)> m_send;
    std::vector<Page> m_pages;
    PageIndex m_current = Lower;
};

} // namespace

AuthScreen::AuthScreen(ui::Window *window'''

view = "src/auth/auth_view.cpp"
edit(view, "#include <algorithm>\n", "#include <algorithm>\n#include <array>\n")
edit(view, "\nAuthScreen::AuthScreen(ui::Window *window", "\nnamespace {\n\n" + KEYBOARD)
edit(view, "    m_picker->setName(\"user-grid\");\n", '''    m_picker->setName("user-grid");
''')
edit(view, "AuthScreen::~AuthScreen()", '''void AuthScreen::enableTouchKeyboard(std::function<void(const ui::KeyEvent &)> send)
{
    if (m_keyboard)
        return;
    auto *keyboard = addChild<TouchKeyboard>([this, send](const ui::KeyEvent &event) {
        revealPassword();
        m_controller->userActive();
        send(event);
    });
    keyboard->setName("touch-keyboard");
    m_keyboard = keyboard;
    requestLayout();
}

AuthScreen::~AuthScreen()''')
edit(view, "    const double podWidth = std::min(width - 48, 240.0);\n", '''    const double podWidth = std::min(width - 48, 240.0);
    // The keyboard takes the bottom of the screen; the column sits above it.
    const double bottom = m_keyboard ? TouchKeyboard::kHeight + 24 : 64;
    if (m_keyboard) {
        const double keyboardWidth = std::min(width, 520.0);
        m_keyboard->setGeometry({centeredStart(width, keyboardWidth), height - TouchKeyboard::kHeight - 8,
                                 keyboardWidth, TouchKeyboard::kHeight});
    }
''')
edit(view, "{centeredStart(width, podWidth), height - 64 - podHeight, podWidth, podHeight}",
     "{centeredStart(width, podWidth), height - bottom - podHeight, podWidth, podHeight}")
edit(view, "std::min(height - 64 - podHeight - UserTile::kHalo, height - 64 - grid.height)",
     "std::min(height - bottom - podHeight - UserTile::kHalo, height - bottom - grid.height)")

header = "src/auth/auth_view.h"
edit(header, "#include \"ui/view.h\"\n", "#include \"ui/event.h\"\n#include \"ui/view.h\"\n") if '#include "ui/view.h"\n' in pathlib.Path(header).read_text() else None
edit(header, "    void focusPassword();\n", '''    void focusPassword();
    // Adds an on-screen keyboard below the password field.
    void enableTouchKeyboard(std::function<void(const ui::KeyEvent &)> send);
''')
edit(header, "    ui::ColumnLayout *m_pod = nullptr;\n",
     "    ui::ColumnLayout *m_pod = nullptr;\n    ui::View *m_keyboard = nullptr;\n")

ui_h = "src/auth/auth_ui.h"
edit(ui_h, "    void setKeyRepeatSettings(", '''    // Whether the panel needs its own keyboard; asked when the panel is made.
    void setTouchProbe(std::function<bool()> probe) { m_hasTouch = std::move(probe); }
    void setKeyRepeatSettings(''')
edit(ui_h, "    std::function<base::PointF()> m_pointerLocator;\n",
     "    std::function<base::PointF()> m_pointerLocator;\n    std::function<bool()> m_hasTouch;\n")

edit("src/auth/auth_ui.cpp", "        m_window->setContentView(std::move(screen));\n",
     '''        m_window->setContentView(std::move(screen));
        if (m_hasTouch && m_hasTouch())
            m_screen->enableTouchKeyboard([window = m_window.get()](const ui::KeyEvent &event) {
                window->key(event, true);
                window->key(event, false);
            });
''')

edit("src/core/compositor_shell.cpp", "    m_authUi.setPointerLocator([this] {",
     "    m_authUi.setTouchProbe([this] { return m_seat.hasTouch(); });\n    m_authUi.setPointerLocator([this] {")
