#include <cstddef>
#include <memory>
#include <stdint.h>
#include <string>

#include <imgui.h>
#include <imgui_stdlib.h>

#include "piper/app/main_window.h"
#include "piper/commands.h"

namespace piper::studio
{
    void MainWindow::settle_hidden_popups(Document const& shown)
    {
        // Sweep popups left open on docs that are no longer active.
        // Switching tabs (or closing one) would otherwise leave a doc
        // with editing/dragging state that, on next visit, opens
        // popups against stale ids -- or worse, lets a frame in the
        // outgoing tab corrupt the incoming doc through ImGui's
        // global popup state. This pass coalesces any pending text
        // edit, reverts any abandoned drag, and clears the flags.
        // Iterate by index against a captured size so a future
        // doc-add inside the loop body doesn't invalidate references.
        std::size_t const sweep_count = documents_.size();
        for (std::size_t doc_i = 0; doc_i < sweep_count; ++doc_i)
        {
            std::unique_ptr<Document>& d = documents_[doc_i];
            if (d.get() == &shown) { continue; }
            PopupState& p = d->popup;
            if (p.editing_annotation != invalid_annotation_id)
            {
                Annotation* a = d->graph.find_annotation_mut(p.editing_annotation);
                if (a != nullptr and a->text != p.anno_original_text)
                {
                    std::string const final_text = a->text;
                    a->text = p.anno_original_text;
                    d->edit(std::make_unique<SetAnnotationTextCommand>(p.editing_annotation, final_text));
                }
                if (p.annotation_group_open)
                {
                    d->command_stack.close_group();
                    p.annotation_group_open = false;
                }
                p.editing_annotation = invalid_annotation_id;
                p.annotation_buf_id  = invalid_annotation_id;
            }
            if (p.editing_node != invalid_node_id)
            {
                // Symmetric with the active-doc click-outside path:
                // commit any typed name before clearing the popup so
                // tab-switching doesn't silently drop user input.
                piper::Node const* n = d->graph.find_node(p.editing_node);
                if (n != nullptr and p.node_name_buf != n->name)
                {
                    d->edit(std::make_unique<RenameNodeCommand>(p.editing_node, p.node_name_buf));
                }
                p.editing_node     = invalid_node_id;
                p.node_name_buf_id = invalid_node_id;
            }
            if (p.editing_label != invalid_label_id)
            {
                Label const* l = d->graph.find_label(p.editing_label);
                if (l != nullptr and p.label_name_buf != l->name)
                {
                    d->edit(std::make_unique<SetLabelNameCommand>(p.editing_label, p.label_name_buf));
                }
                if (p.label_group_open)
                {
                    d->command_stack.close_group();
                    p.label_group_open = false;
                }
                p.editing_label     = invalid_label_id;
                p.label_name_buf_id = invalid_label_id;
            }
            if (p.dragging_annotation != invalid_annotation_id)
            {
                // Drag abandoned mid-flight (no live mouse on this
                // doc); revert to start position and clear.
                Annotation* a = d->graph.find_annotation_mut(p.dragging_annotation);
                if (a != nullptr) { a->pos = p.annotation_drag_start_pos; }
                p.dragging_annotation = invalid_annotation_id;
            }
        }
    }

    void MainWindow::draw_annotation_popup(Document& doc)
    {
        // Live-edit popup: every keystroke writes Annotation::text
        // directly so the canvas updates per stroke. On close we
        // restore the captured original and push ONE command
        // (original -> final) so the editing session collapses to a
        // single undo step.
        char const* const anno_popup_id = "##edit_annotation";
        if (doc.popup.editing_annotation != invalid_annotation_id
            and doc.popup.annotation_buf_id != doc.popup.editing_annotation)
        {
            ImGui::OpenPopup(anno_popup_id);
        }
        auto coalesce_annotation_text = [&]()
        {
            Annotation* a = doc.graph.find_annotation_mut(doc.popup.editing_annotation);
            if (a == nullptr) { return; }
            if (a->text == doc.popup.anno_original_text) { return; }
            std::string const final_text = a->text;
            a->text = doc.popup.anno_original_text;
            doc.edit(std::make_unique<SetAnnotationTextCommand>(doc.popup.editing_annotation, final_text));
        };
        auto close_annotation_popup = [&]()
        {
            // Close the per-popup undo group. CommandStack folds the
            // accumulated text/color/pos/size mutations into a single
            // CompositeCommand so the popup undoes in one step. Each
            // command kind also merges within itself (try_merge), so
            // a slider drag of N frames stays one entry.
            if (doc.popup.annotation_group_open)
            {
                doc.command_stack.close_group();
                doc.popup.annotation_group_open = false;
            }
            doc.popup.editing_annotation = invalid_annotation_id;
            doc.popup.annotation_buf_id  = invalid_annotation_id;
            ImGui::CloseCurrentPopup();
        };
        if (ImGui::BeginPopup(anno_popup_id))
        {
            Annotation* a = doc.graph.find_annotation_mut(doc.popup.editing_annotation);
            if (a == nullptr)
            {
                close_annotation_popup();
            }
            else
            {
                ImGui::TextUnformatted("Edit annotation  (Esc to close)");
                ImGui::Separator();

                if (doc.popup.annotation_buf_id != doc.popup.editing_annotation)
                {
                    doc.popup.annotation_buf_id   = doc.popup.editing_annotation;
                    doc.popup.anno_original_text  = a->text;
                    doc.popup.annotation_text_buf = a->text;
                    ImGui::SetKeyboardFocusHere();
                    if (not doc.popup.annotation_group_open)
                    {
                        doc.command_stack.open_group();
                        doc.popup.annotation_group_open = true;
                    }
                }

                // ImGui's InputText reverts its buffer to the initial
                // value when the user presses Escape. Sample the key
                // BEFORE drawing the input so we know whether to skip
                // the buffer->text mirror this frame; otherwise we'd
                // overwrite the user's typed-up state with the revert.
                bool const esc_now =
                    ImGui::IsKeyPressed(ImGuiKey_Escape, false);

                ImVec2 const text_size{ 360.0f, ImGui::GetTextLineHeight() * 5.0f };
                ImGui::InputTextMultiline("##anno_text",
                                           &doc.popup.annotation_text_buf,
                                           text_size);
                // Mirror the buffer into the live Annotation each
                // frame so the canvas reflects typing immediately.
                if (not esc_now and doc.popup.annotation_text_buf != a->text)
                {
                    a->text    = doc.popup.annotation_text_buf;
                    doc.dirty = true;
                }

                float col[4] = {
                    float(a->color.r()) / 255.0f,
                    float(a->color.g()) / 255.0f,
                    float(a->color.b()) / 255.0f,
                    float(a->color.a()) / 255.0f,
                };
                ImGui::SetNextItemWidth(360.0f);
                if (ImGui::ColorEdit4("color", col))
                {
                    auto to_byte = [](float x) -> uint8_t
                    {
                        if (x <= 0.0f) { return 0; }
                        if (x >= 1.0f) { return 255; }
                        return uint8_t(x * 255.0f + 0.5f);
                    };
                    rgba const new_c = rgba::from_components(
                        to_byte(col[0]), to_byte(col[1]),
                        to_byte(col[2]), to_byte(col[3]));
                    if (new_c != a->color)
                    {
                        doc.edit(std::make_unique<SetAnnotationColorCommand>(doc.popup.editing_annotation, new_c));
                    }
                }

                float pos[2] = { a->pos.x, a->pos.y };
                ImGui::SetNextItemWidth(360.0f);
                if (ImGui::DragFloat2("pos", pos, 1.0f))
                {
                    Point const np{ pos[0], pos[1] };
                    if (np != a->pos)
                    {
                        doc.edit(std::make_unique<SetAnnotationPosCommand>(doc.popup.editing_annotation, np));
                    }
                }

                float size[2] = { a->size.x, a->size.y };
                ImGui::SetNextItemWidth(360.0f);
                if (ImGui::DragFloat2("size", size, 1.0f, 8.0f, 4096.0f))
                {
                    Point const ns{ size[0], size[1] };
                    if (ns != a->size)
                    {
                        doc.edit(std::make_unique<SetAnnotationSizeCommand>(doc.popup.editing_annotation, ns));
                    }
                }

                if (esc_now)
                {
                    coalesce_annotation_text();
                    close_annotation_popup();
                }
            }
            ImGui::EndPopup();
        }
        else if (doc.popup.editing_annotation != invalid_annotation_id)
        {
            // Popup got dismissed externally (click-outside). ImGui
            // already closed the popup, so close_annotation_popup's
            // CloseCurrentPopup is a no-op; the helper still runs the
            // group close + flag clear consistently with all other
            // close paths.
            coalesce_annotation_text();
            close_annotation_popup();
        }
    }

    void MainWindow::draw_node_popup(Document& doc)
    {
        char const* const node_popup_id = "##rename_node";
        if (doc.popup.editing_node != invalid_node_id
            and doc.popup.node_name_buf_id != doc.popup.editing_node)
        {
            ImGui::OpenPopup(node_popup_id);
        }
        auto commit_node_rename = [&]()
        {
            piper::Node const* n = doc.graph.find_node(doc.popup.editing_node);
            if (n == nullptr) { return; }
            if (doc.popup.node_name_buf == n->name) { return; }
            doc.edit(std::make_unique<RenameNodeCommand>(doc.popup.editing_node, doc.popup.node_name_buf));
        };
        auto close_node_popup = [&]()
        {
            doc.popup.editing_node     = invalid_node_id;
            doc.popup.node_name_buf_id = invalid_node_id;
            ImGui::CloseCurrentPopup();
        };
        if (ImGui::BeginPopup(node_popup_id))
        {
            piper::Node const* n = doc.graph.find_node(doc.popup.editing_node);
            if (n == nullptr)
            {
                close_node_popup();
            }
            else
            {
                if (doc.popup.node_name_buf_id != doc.popup.editing_node)
                {
                    doc.popup.node_name_buf_id = doc.popup.editing_node;
                    doc.popup.node_name_buf    = n->name;
                    ImGui::SetKeyboardFocusHere();
                }
                ImGui::TextUnformatted("Rename node");
                ImGui::Separator();
                ImGui::SetNextItemWidth(280.0f);
                bool const submit = ImGui::InputText(
                    "##node_name", &doc.popup.node_name_buf,
                    ImGuiInputTextFlags_EnterReturnsTrue);
                if (submit)
                {
                    commit_node_rename();
                    close_node_popup();
                }
                else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                {
                    close_node_popup();
                }
            }
            ImGui::EndPopup();
        }
        else if (doc.popup.editing_node != invalid_node_id)
        {
            // Click-outside dismiss: persist the typed name.
            commit_node_rename();
            close_node_popup();
        }
    }

    void MainWindow::draw_label_popup(Document& doc)
    {
        char const* const label_popup_id = "##rename_label";
        if (doc.popup.editing_label != invalid_label_id
            and doc.popup.label_name_buf_id != doc.popup.editing_label)
        {
            ImGui::OpenPopup(label_popup_id);
        }
        auto commit_label_rename = [&]()
        {
            Label const* l = doc.graph.find_label(doc.popup.editing_label);
            if (l == nullptr) { return; }
            if (doc.popup.label_name_buf == l->name) { return; }
            doc.edit(std::make_unique<SetLabelNameCommand>(doc.popup.editing_label, doc.popup.label_name_buf));
        };
        auto close_label_popup = [&]()
        {
            if (doc.popup.label_group_open)
            {
                doc.command_stack.close_group();
                doc.popup.label_group_open = false;
            }
            doc.popup.editing_label     = invalid_label_id;
            doc.popup.label_name_buf_id = invalid_label_id;
            ImGui::CloseCurrentPopup();
        };
        if (ImGui::BeginPopup(label_popup_id))
        {
            Label const* l = doc.graph.find_label(doc.popup.editing_label);
            if (l == nullptr)
            {
                close_label_popup();
            }
            else
            {
                if (doc.popup.label_name_buf_id != doc.popup.editing_label)
                {
                    doc.popup.label_name_buf_id = doc.popup.editing_label;
                    doc.popup.label_name_buf    = l->name;
                    ImGui::SetKeyboardFocusHere();
                    if (not doc.popup.label_group_open)
                    {
                        doc.command_stack.open_group();
                        doc.popup.label_group_open = true;
                    }
                }
                ImGui::TextUnformatted("Edit label  (Enter saves, Esc cancels)");
                ImGui::Separator();
                ImGui::TextUnformatted("Name");
                ImGui::SameLine(80.0f);
                ImGui::SetNextItemWidth(280.0f);
                bool const submit = ImGui::InputText(
                    "##label_name", &doc.popup.label_name_buf,
                    ImGuiInputTextFlags_EnterReturnsTrue);

                float col[4] = {
                    float(l->color.r()) / 255.0f,
                    float(l->color.g()) / 255.0f,
                    float(l->color.b()) / 255.0f,
                    float(l->color.a()) / 255.0f,
                };
                ImGui::TextUnformatted("Color");
                ImGui::SameLine(80.0f);
                ImGui::SetNextItemWidth(280.0f);
                if (ImGui::ColorEdit4("##label_color", col,
                                       ImGuiColorEditFlags_AlphaBar))
                {
                    auto to_byte = [](float x) -> uint8_t
                    {
                        if (x <= 0.0f) { return 0; }
                        if (x >= 1.0f) { return 255; }
                        return uint8_t(x * 255.0f + 0.5f);
                    };
                    rgba const new_c = rgba::from_components(
                        to_byte(col[0]), to_byte(col[1]),
                        to_byte(col[2]), to_byte(col[3]));
                    if (new_c != l->color)
                    {
                        doc.edit(std::make_unique<SetLabelColorCommand>(doc.popup.editing_label, new_c));
                    }
                }

                // Submit only fires on the name field's Enter; Esc
                // closes regardless of which widget has focus.
                if (submit)
                {
                    commit_label_rename();
                    close_label_popup();
                }
                else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
                {
                    close_label_popup();
                }
            }
            ImGui::EndPopup();
        }
        else if (doc.popup.editing_label != invalid_label_id)
        {
            // Click-outside dismiss: persist the typed name.
            commit_label_rename();
            close_label_popup();
        }
    }
}
