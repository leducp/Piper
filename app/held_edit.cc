#include "piper/app/held_edit.h"

#include <imgui.h>

namespace piper::studio
{
    void HeldEdit::follow_last_item()
    {
        if (ImGui::IsItemActivated())
        {
            close();
            stack_.open_group();
            open_ = true;
        }
        if (ImGui::IsItemActive())
        {
            held_ = true;
        }
    }

    void HeldEdit::end_frame()
    {
        if (not held_)
        {
            close();
        }
        held_ = false;
    }

    void HeldEdit::close()
    {
        if (open_)
        {
            stack_.close_group();
            open_ = false;
        }
    }
}
