#include <memory>
#include <string>
#include <utility>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "piper/app/main_window.h"
#include "piper/app/ui.h"
#include "piper/commands.h"

namespace piper::studio
{
    void MainWindow::open_edit_popup(Document& doc, PopupState::Item item, uint64_t id)
    {
        close_edit_popup(doc, true);
        doc.popup.editing = item;
        doc.popup.id      = id;
        doc.popup.opening = true;
    }

    void MainWindow::close_edit_popup(Document& doc, bool keep_name)
    {
        PopupState& p = doc.popup;
        PopupState::Item const item  = std::exchange(p.editing, PopupState::Item::none);
        bool const             drawn = not std::exchange(p.opening, false);
        if (item == PopupState::Item::none or not drawn)
        {
            return;
        }
        if (item == PopupState::Item::annotation)
        {
            // The canvas shows the text as it is typed: the command goes from the original to the final one.
            if (Annotation* a = doc.graph.find_annotation_mut(p.id); a != nullptr and a->text != p.original)
            {
                std::string const typed = std::exchange(a->text, p.original);
                doc.edit(std::make_unique<SetAnnotationTextCommand>(p.id, typed));
            }
        }
        else if (keep_name and p.text != p.original)
        {
            if (doc.graph.find_label(p.id) != nullptr)
            {
                doc.edit(std::make_unique<SetLabelNameCommand>(p.id, p.text));
            }
            else if (doc.graph.find_node(p.id) != nullptr)
            {
                doc.edit(std::make_unique<RenameNodeCommand>(p.id, p.text));
            }
        }
        doc.command_stack.close_group();
    }

    void MainWindow::settle_hidden_popups(Document const& shown)
    {
        for (auto const& d : documents_)
        {
            if (d.get() == &shown)
            {
                continue;
            }
            close_edit_popup(*d, true);
            PopupState& p = d->popup;
            if (Annotation* a = d->graph.find_annotation_mut(p.dragging_annotation))
            {
                a->pos = p.annotation_drag_start_pos;
            }
            p.dragging_annotation = invalid_annotation_id;
        }
    }

    void draw_annotation_fields(Document& doc, Annotation& a, bool escape)
    {
        PopupState& p = doc.popup;
        ImGui::TextUnformatted("Edit annotation  (Esc to close)");
        ImGui::Separator();
        ImGui::InputTextMultiline("##anno_text", &p.text, ImVec2{ 360.0f, ImGui::GetTextLineHeight() * 5.0f });
        // On Escape the field reverts to its initial text.
        if (not escape and p.text != a.text)
        {
            a.text    = p.text;
            doc.dirty = true;
        }

        ImGui::SetNextItemWidth(360.0f);
        if (rgba colour = a.color; ui::colour_edit("color", colour))
        {
            doc.edit(std::make_unique<SetAnnotationColorCommand>(p.id, colour));
        }

        float pos[2] = { a.pos.x, a.pos.y };
        ImGui::SetNextItemWidth(360.0f);
        if (ImGui::DragFloat2("pos", pos, 1.0f) and Point{ pos[0], pos[1] } != a.pos)
        {
            doc.edit(std::make_unique<SetAnnotationPosCommand>(p.id, Point{ pos[0], pos[1] }));
        }

        float size[2] = { a.size.x, a.size.y };
        ImGui::SetNextItemWidth(360.0f);
        if (ImGui::DragFloat2("size", size, 1.0f, 8.0f, 4096.0f) and Point{ size[0], size[1] } != a.size)
        {
            doc.edit(std::make_unique<SetAnnotationSizeCommand>(p.id, Point{ size[0], size[1] }));
        }
    }

    // `label` is null for a node. Returns true when Enter commits the name.
    bool draw_name_fields(Document& doc, Label const* label)
    {
        PopupState& p = doc.popup;
        char const* title = "Rename node";
        if (label != nullptr)
        {
            title = "Edit label  (Enter saves, Esc cancels)";
        }
        ImGui::TextUnformatted(title);
        ImGui::Separator();
        if (label != nullptr)
        {
            ImGui::TextUnformatted("Name");
            ImGui::SameLine(80.0f);
        }
        ImGui::SetNextItemWidth(280.0f);
        bool const entered = ImGui::InputText("##name", &p.text, ImGuiInputTextFlags_EnterReturnsTrue);
        if (label != nullptr)
        {
            ImGui::TextUnformatted("Color");
            ImGui::SameLine(80.0f);
            ImGui::SetNextItemWidth(280.0f);
            if (rgba colour = label->color; ui::colour_edit("##color", colour, ImGuiColorEditFlags_AlphaBar))
            {
                doc.edit(std::make_unique<SetLabelColorCommand>(p.id, colour));
            }
        }
        return entered;
    }

    void MainWindow::draw_edit_popup(Document& doc)
    {
        PopupState& p = doc.popup;
        Annotation*  annotation = nullptr;
        Label const* label      = nullptr;
        Node const*  node       = nullptr;
        if (p.editing == PopupState::Item::annotation)
        {
            annotation = doc.graph.find_annotation_mut(p.id);
        }
        else if (p.editing == PopupState::Item::name)
        {
            label = doc.graph.find_label(p.id);
            node  = doc.graph.find_node(p.id);
        }

        char const* const popup_id = "##edit_item";
        bool const opening = std::exchange(p.opening, false);
        if (opening)
        {
            if (annotation != nullptr) { p.text = annotation->text; }
            if (label != nullptr)      { p.text = label->name; }
            if (node != nullptr)       { p.text = node->name; }
            p.original = p.text;
            doc.command_stack.open_group();
            ImGui::OpenPopup(popup_id);
        }
        if (not ImGui::BeginPopup(popup_id))
        {
            // Dismissed by a click outside.
            close_edit_popup(doc, true);
            return;
        }
        if (opening)
        {
            ImGui::SetKeyboardFocusHere();
        }
        bool const escape = ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        bool done = escape;
        if (annotation != nullptr)
        {
            draw_annotation_fields(doc, *annotation, escape);
        }
        else if (label != nullptr or node != nullptr)
        {
            done = draw_name_fields(doc, label) or escape;
        }
        else
        {
            done = true;
        }
        if (done)
        {
            close_edit_popup(doc, not escape);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}
