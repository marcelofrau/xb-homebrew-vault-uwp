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
const std::vector<std::vector<std::string>>& Rows(Keyboard::Mode mode) {
    static const std::vector<std::vector<std::string>> urlRows = {
        {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-", "_"},
        {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p", "/", ":"},
        {"a", "s", "d", "f", "g", "h", "j", "k", "l", ".", "?", "="},
        {"z", "x", "c", "v", "b", "n", "m", "&", "%", "+", "~", "#"},
        {"~SHIFT", "https://", "github.com/", ".zip", ".msix", "~SPACE", "~DEL", "~DONE"},
    };
    static const std::vector<std::vector<std::string>> searchRows = {
        {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0", "-", "_"},
        {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p"},
        {"a", "s", "d", "f", "g", "h", "j", "k", "l", "."},
        {"z", "x", "c", "v", "b", "n", "m", ":", "+", "'"},
        {"~SHIFT", "~SPACE", "~CLEAR", "~DEL", "~DONE"},
    };
    return mode == Keyboard::Mode::Search ? searchRows : urlRows;
}

std::string Label(const std::string& key, bool shift) {
    if (key == "~SHIFT") return shift ? "SHIFT on" : "Shift";
    if (key == "~SPACE") return "Space";
    if (key == "~CLEAR") return "Clear";
    if (key == "~DEL") return "Del";
    if (key == "~DONE") return "Done";
    if (shift && key.size() == 1 && isalpha(static_cast<unsigned char>(key[0])))
        return std::string(1, static_cast<char>(toupper(static_cast<unsigned char>(key[0]))));
    return key;
}

}  // namespace

void Keyboard::Open(const std::string& title, const std::string& initial, Mode mode) {
    m_open = true;
    m_shift = false;
    m_mode = mode;
    m_title = title;
    m_text = initial;
    m_cursor = m_text.size();
    m_row = 1;
    m_col = 0;
    m_glide.valid = false;
}

void Keyboard::Press(int row, int col) {
    const std::string& key = Rows(m_mode)[static_cast<size_t>(row)][static_cast<size_t>(col)];
    if (key == "~SHIFT") {
        m_shift = !m_shift;
        return;
    }
    if (key == "~CLEAR") {
        m_text.clear();
        m_cursor = 0;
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
    const auto& rows = Rows(m_mode);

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
        if (in.Has(Action::Secondary)) {
            if (m_cursor > 0) m_text.erase(--m_cursor, 1);
        }
        if (in.Has(Action::Search)) {
            if (m_mode == Mode::Search) {
                m_text.clear();
                m_cursor = 0;
            } else {
                m_text.insert(m_cursor, "https://");
                m_cursor += 8;
            }
        }
        if (in.Has(Action::Accept)) {
            if (rows[static_cast<size_t>(m_row)][static_cast<size_t>(m_col)] == "~DONE") {
                m_open = false;
                if (m_mode == Mode::Search) return Result::Submitted;
                return m_text.empty() ? Result::Cancelled : Result::Submitted;
            }
            Press(m_row, m_col);
        }
        if (in.Has(Action::Back)) {
            m_open = false;
            return Result::Cancelled;
        }
        if (in.Has(Action::Menu)) {
            m_open = false;
            if (m_mode == Mode::Search) return Result::Submitted;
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
    dl->AddRectFilled(field.min, field.max, IM_COL32(8, 14, 20, 215), 12.0f);
    dl->AddRect(field.min, field.max, IM_COL32(255, 255, 255, 70), 12.0f, 1.5f);
    const float fs = th::kFontBody + 4.0f;
    ImFont* inputFont = (m_mode == Mode::Url && f.condensed) ? f.condensed : f.mono;
    const std::string before = m_text.substr(0, m_cursor);
    float tx = field.min.x + 20.0f;
    const float caretX = tx + draw::Measure(inputFont, fs, before.c_str()).x;
    const float maxW = field.W() - 40.0f;
    if (caretX - tx > maxW) tx -= (caretX - tx) - maxW;  // keep the caret visible
    dl->PushClipRect(field.min, field.max, true);
    if (m_text.empty() && m_mode == Mode::Search) {
        dl->AddText(f.body, fs - 4.0f, ImVec2(tx + 4.0f, field.min.y + 21.0f), IM_COL32(255, 255, 255, 95),
                    T(S::SearchPlaceholder));
    } else {
        dl->AddText(inputFont, fs, ImVec2(tx, field.min.y + 19.0f), pal.ink, m_text.c_str());
    }
    if (std::fmod(time, 1.0) < 0.6) {
        const float cx = tx + draw::Measure(inputFont, fs, before.c_str()).x;
        dl->AddLine(ImVec2(cx + 1, field.min.y + 16), ImVec2(cx + 1, field.max.y - 16), pal.light, 2.5f);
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
            dl->AddRectFilled(k.min, k.max, special ? IM_COL32(255, 255, 255, 0x26) : IM_COL32(8, 16, 24, 155), 10.0f);
            if (focused) focusRect = k;
            dl->AddRect(k.min, k.max, IM_COL32(255, 255, 255, 42), 10.0f, 1.2f);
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

    // Supported formats & sources info card beneath the URL keyboard.
    if (m_mode == Mode::Url) {
        const float keysBottom = top + static_cast<float>(rows.size()) * (keyH + gap) - gap;
        const float cardTop = keysBottom + 24.0f;
        const float cardH = (std::min)(144.0f, (std::max)(112.0f, box.max.y - cardTop));
        if (cardTop + 96.0f <= box.max.y) {
            const draw::Rect info{ImVec2(field.min.x, cardTop), ImVec2(field.max.x, cardTop + cardH)};
            dl->AddRectFilled(info.min, info.max, IM_COL32(8, 14, 24, 155), 14.0f);
            dl->AddRectFilled(info.min, ImVec2(info.min.x + 5.0f, info.max.y), pal.color, 14.0f, ImDrawFlags_RoundLeft);
            dl->AddRect(info.min, info.max, IM_COL32(255, 255, 255, 30), 14.0f, 1.0f);

            const float ix = info.min.x + 24.0f;
            float iy = info.min.y + 16.0f;
            draw::TrackedText(dl, f.displayBold, th::kFontSmall - 2, ImVec2(ix, iy), pal.light,
                              T(S::UrlSupportedTitle), 2.4f);
            iy += 28.0f;

            // Format & source pills
            static const char* kFormats[] = {".MSIX", ".APPX", ".MSIXBUNDLE", ".APPXBUNDLE", ".ZIP"};
            static const char* kSources[] = {"GitHub", "GoFile", "Google Drive", "OneDrive"};
            float px = ix;
            const ImU32 fmtBg = (pal.color & ~IM_COL32_A_MASK) | (72u << IM_COL32_A_SHIFT);
            const ImU32 srcBg = IM_COL32(255, 255, 255, 22);
            for (const char* tag : kFormats) {
                const float pw = draw::PillWidth(f.mono, th::kFontSmall - 3, tag);
                if (px + pw > info.max.x - 20.0f) break;
                draw::Pill(dl, f.mono, th::kFontSmall - 3, ImVec2(px, iy), fmtBg, pal.ink, tag);
                px += pw + 8.0f;
            }
            px += 6.0f;
            for (const char* tag : kSources) {
                const float pw = draw::PillWidth(f.bodyBold, th::kFontSmall - 3, tag);
                if (px + pw > info.max.x - 20.0f) break;
                draw::Pill(dl, f.bodyBold, th::kFontSmall - 3, ImVec2(px, iy), srcBg,
                           IM_COL32(0xD8, 0xE4, 0xF0, 235), tag);
                px += pw + 8.0f;
            }
            iy += 38.0f;
            draw::Paragraph(dl, f.body, th::kFontSmall + 1, ImVec2(ix, iy), IM_COL32(0xC8, 0xD4, 0xE0, 215),
                            T(S::UrlSupportedDesc), info.W() - 44.0f, 2);
        }
    }
    return Result::None;
}

}  // namespace xbv::ui
