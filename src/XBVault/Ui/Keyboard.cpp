#include "pch.h"
#include "Ui/Keyboard.h"
#include "Ui/Draw.h"
#include "Ui/Strings.h"
#include "Ui/Theme.h"

#include <cmath>

namespace xbv::ui {

namespace {

using input::Action;
namespace th = theme;

// Rows of keys; multi-char entries are inserted as-is, "~X" entries are commands.
const std::vector<std::vector<std::string>>& Rows() {
    static const std::vector<std::vector<std::string>> rows = {
        {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-", "_"},
        {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "/", ":"},
        {"a", "s", "d", "f", "g", "h", "j", "k", "l", ".", "?", "="},
        {"z", "x", "c", "v", "b", "n", "m", "&", "%", "+", "~", "#"},
        {"~SHIFT", "https://", "github.com/", ".zip", ".msix", "~SPACE", "~DEL", "~DONE"},
    };
    return rows;
}

std::string Label(const std::string& key, bool shift) {
    if (key == "~SHIFT") return shift ? "SHIFT on" : "Shift";
    if (key == "~SPACE") return "Space";
    if (key == "~DEL") return "Del";
    if (key == "~DONE") return "Done";
    if (shift && key.size() == 1 && isalpha(static_cast<unsigned char>(key[0])))
        return std::string(1, static_cast<char>(toupper(static_cast<unsigned char>(key[0]))));
    return key;
}

}  // namespace

void Keyboard::Open(const std::string& title, const std::string& initial) {
    m_open = true;
    m_shift = false;
    m_title = title;
    m_text = initial;
    m_cursor = m_text.size();
    m_row = 1;
    m_col = 0;
    m_glide.valid = false;
}

void Keyboard::Press(int row, int col) {
    const std::string& key = Rows()[static_cast<size_t>(row)][static_cast<size_t>(col)];
    if (key == "~SHIFT") {
        m_shift = !m_shift;
        return;
    }
    if (key == "~DEL") {
        if (m_cursor > 0) m_text.erase(--m_cursor, 1);
        return;
    }
    std::string ins = key == "~SPACE" ? " " : Label(key, m_shift);
    m_text.insert(m_cursor, ins);
    m_cursor += ins.size();
    if (m_shift && key.size() == 1) m_shift = false;  // one-shot shift
}

Keyboard::Result Keyboard::Frame(ImDrawList* dl, const Fonts& f, const input::Actions& in, bool acceptInput,
                                 const blade::Palette& pal, double time, const draw::Rect& area) {
    if (!m_open) return Result::None;
    const auto& rows = Rows();

    if (acceptInput) {
        const int rowCount = static_cast<int>(rows.size());
        auto clampCol = [&] { m_col = (std::min)(m_col, static_cast<int>(rows[static_cast<size_t>(m_row)].size()) - 1); };
        if (in.Has(Action::Up)) { m_row = (m_row + rowCount - 1) % rowCount; clampCol(); }
        if (in.Has(Action::Down)) { m_row = (m_row + 1) % rowCount; clampCol(); }
        const int cols = static_cast<int>(rows[static_cast<size_t>(m_row)].size());
        if (in.Has(Action::Left)) m_col = (m_col + cols - 1) % cols;
        if (in.Has(Action::Right)) m_col = (m_col + 1) % cols;
        if (in.Has(Action::PrevTab) && m_cursor > 0) --m_cursor;
        if (in.Has(Action::NextTab) && m_cursor < m_text.size()) ++m_cursor;
        if (in.Has(Action::Secondary)) m_shift = !m_shift;
        if (in.Has(Action::Search)) {
            m_text.insert(m_cursor, "https://");
            m_cursor += 8;
        }
        if (in.Has(Action::Accept)) {
            if (rows[static_cast<size_t>(m_row)][static_cast<size_t>(m_col)] == "~DONE") {
                m_open = false;
                return m_text.empty() ? Result::Cancelled : Result::Submitted;
            }
            Press(m_row, m_col);
        }
        if (in.Has(Action::Back)) {
            if (m_text.empty()) {
                m_open = false;
                return Result::Cancelled;
            }
            if (m_cursor > 0) m_text.erase(--m_cursor, 1);
        }
        if (in.Has(Action::Menu)) {
            m_open = false;
            return m_text.empty() ? Result::Cancelled : Result::Submitted;
        }
        if (in.Has(Action::View)) {
            m_open = false;
            return Result::Cancelled;
        }
    }

    // ---- draw inside the blade page
    const draw::Rect box{area.min, area.max};
    dl->AddText(f.displayBold, th::kFontHeading, box.min, pal.ink, m_title.c_str());

    // Text field with a blinking caret.
    const draw::Rect field{ImVec2(box.min.x, box.min.y + 50), ImVec2(box.max.x, box.min.y + 120)};
    dl->AddRectFilled(field.min, field.max, IM_COL32(255, 255, 255, 0xD0), 12.0f);
    dl->AddRect(field.min, field.max, IM_COL32(0, 0, 0, 0x40), 12.0f, 2.0f);
    const float fs = th::kFontBody + 2.0f;
    const std::string before = m_text.substr(0, m_cursor);
    float tx = field.min.x + 20.0f;
    const float caretX = tx + draw::Measure(f.mono, fs, before.c_str()).x;
    const float maxW = field.W() - 40.0f;
    if (caretX - tx > maxW) tx -= (caretX - tx) - maxW;  // keep the caret visible
    dl->PushClipRect(field.min, field.max, true);
    dl->AddText(f.mono, fs, ImVec2(tx, field.min.y + 20.0f), IM_COL32(20, 24, 28, 255), m_text.c_str());
    if (std::fmod(time, 1.0) < 0.6) {
        const float cx = tx + draw::Measure(f.mono, fs, before.c_str()).x;
        dl->AddLine(ImVec2(cx + 1, field.min.y + 16), ImVec2(cx + 1, field.max.y - 16), pal.dark, 2.5f);
    }
    dl->PopClipRect();

    // Keys.
    draw::Rect focusRect{};
    const float top = field.max.y + 24.0f, keyH = 70.0f, gap = 10.0f;
    for (size_t r = 0; r < rows.size(); ++r) {
        const auto& row = rows[r];
        float weights = 0;
        for (const auto& k : row) weights += k.size() > 1 ? 2.0f : 1.0f;
        const float unit = (field.W() - gap * static_cast<float>(row.size() - 1)) / weights;
        float x = field.min.x;
        const float y = top + static_cast<float>(r) * (keyH + gap);
        for (size_t c = 0; c < row.size(); ++c) {
            const float w = unit * (row[c].size() > 1 ? 2.0f : 1.0f);
            const draw::Rect k{ImVec2(x, y), ImVec2(x + w, y + keyH)};
            const bool focused = static_cast<int>(r) == m_row && static_cast<int>(c) == m_col;
            const bool special = row[c].size() > 1 && row[c][0] == '~';
            dl->AddRectFilled(k.min, k.max, special ? IM_COL32(0, 0, 0, 0x26) : IM_COL32(255, 255, 255, 0x30), 10.0f);
            if (focused) focusRect = k;
            dl->AddRect(k.min, k.max, IM_COL32(0, 0, 0, 0x30), 10.0f, 1.5f);
            const std::string label = Label(row[c], m_shift);
            ImFont* kf = row[c].size() > 1 ? f.bodyBold : f.displayBold;
            const float ks = row[c].size() > 1 ? th::kFontBody : th::kFontHeading;
            const ImVec2 ts = draw::Measure(kf, ks, label.c_str());
            dl->AddText(kf, ks, ImVec2(k.Center().x - ts.x * 0.5f, k.Center().y - ts.y * 0.5f), pal.ink, label.c_str());
            x += w + gap;
        }
    }

    // One highlight gliding to the focused key.
    m_glide.To(focusRect, 10.0f, ImGui::GetIO().DeltaTime, 26.0f);
    dl->AddRectFilled(m_glide.r.min, m_glide.r.max, IM_COL32(255, 255, 255, 0x40), 10.0f);
    dl->AddRect(m_glide.r.min, m_glide.r.max, IM_COL32(255, 255, 255, 0xEE), 10.0f, 3.0f);

    // Legend: the shortcut buttons, drawn here so the bottom bar doesn't repeat them.
    float lx = field.min.x;
    const float ly = top + static_cast<float>(rows.size()) * (keyH + gap) + 14.0f;
    auto legend = [&](const char* glyph, const char* label) {
        lx += blade::ActionButton(dl, f.bodyBold, f.body, th::kFontBody, ImVec2(lx, ly), glyph, label, pal.ink) + 30.0f;
    };
    legend("A", T(S::HintSelect));
    legend("B", T(S::KbBackspace));
    legend("X", T(S::KbShift));
    legend("Y", "https://");
    legend("LT", T(S::KbCursor));
    legend("Menu", T(S::KbDone));
    legend("View", T(S::KbCancel));
    return Result::None;
}

}  // namespace xbv::ui
