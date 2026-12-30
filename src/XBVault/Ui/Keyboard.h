// Gamepad on-screen keyboard tuned for typing URLs (Install from URL).
//
// Drawn with ImDrawList like the rest of the shell, so it needs no OS text
// input (CoreTextEditContext / InputPane are untested on Xbox; roadmap M2).
//   D-pad  move     A  type key      B  backspace (closes when empty)
//   X  shift        Y  insert "https://"   LT/RT  move cursor   Menu  done   View  cancel
#pragma once

#include "Input/Gamepad.h"
#include "Ui/Anim.h"
#include "Ui/BladeArt.h"
#include "Ui/Draw.h"
#include "Ui/Fonts.h"

#include <string>

namespace xbv::ui {

class Keyboard {
public:
    enum class Result { None, Submitted, Cancelled };

    void Open(const std::string& title, const std::string& initial = {});  // resets the highlight
    void Close() { m_open = false; }
    bool IsOpen() const { return m_open; }
    const std::string& Text() const { return m_text; }

    // Handles input (when `acceptInput`) and draws inside `area` (an in-blade page,
    // no modal). Returns Submitted/Cancelled once.
    Result Frame(ImDrawList* dl, const Fonts& f, const input::Actions& in, bool acceptInput, const blade::Palette& pal,
                 double time, const draw::Rect& area);

private:
    void Press(int row, int col);

    bool m_open = false;
    bool m_shift = false;
    std::string m_title;
    std::string m_text;
    size_t m_cursor = 0;
    int m_row = 0, m_col = 0;
    anim::Glide m_glide;  // key highlight glides between keys
};

}  // namespace xbv::ui
