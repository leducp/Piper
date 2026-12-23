#ifndef PIPER_APP_DOCUMENT_H
#define PIPER_APP_DOCUMENT_H

#include <chrono>
#include <cstddef>
#include <functional>
#include <stdint.h>
#include <memory>
#include <string>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <imgui.h>

#include "piper/annotation.h"
#include "piper/app/canvas_adapter.h"
#include "piper/app/held_edit.h"
#include "piper/app/live_timeline.h"
#include "piper/app/probes.h"
#include "piper/app/problem_fix.h"
#include "piper/app/scope.h"
#include "piper/canvas/editor.h"
#include "piper/command_stack.h"
#include "piper/diagnostic.h"
#include "piper/engine/engine.h"
#include "piper/graph.h"
#include "piper/label.h"
#include "piper/node.h"
#include "piper/registry.h"
#include "piper/theme.h"

namespace piper::studio
{
    // The attribute's data_type selects the field, preserving the full
    // range of signed and unsigned integers and the precision of doubles.
    struct LiveInputValue
    {
        double   as_double{0.0};
        int64_t  as_signed{0};
        uint64_t as_unsigned{0};
    };

    // Popup / drag state owned per-document. Switching tabs cannot
    // corrupt another document by writing through MainWindow-singleton
    // ids: each doc carries its own popup pointers, and MainWindow's
    // popup pass runs only against the active doc (with a separate
    // sweep that coalesces / clears any popup left open on a doc that
    // is no longer active).
    struct PopupState
    {
        AnnotationId             editing_annotation{invalid_annotation_id};
        AnnotationId             annotation_buf_id{invalid_annotation_id};
        std::string              annotation_text_buf;
        // True between popup open and close: every command pushed
        // while open is folded into one undo step (CompositeCommand)
        // via CommandStack open_group / close_group.
        bool                     annotation_group_open{false};
        // Captured at popup open. Live-editing writes the buffer
        // directly into Annotation::text so the canvas updates per
        // keystroke; on close we restore this and push one command
        // (original -> final) so undo collapses the session.
        std::string              anno_original_text;
        // Inline-rename popup state. Used for both nodes and labels;
        // exactly one is active at a time. The buf is seeded once per
        // open via the matching `_buf_id` sentinel.
        NodeId                   editing_node{invalid_node_id};
        NodeId                   node_name_buf_id{invalid_node_id};
        std::string              node_name_buf;
        LabelId                  editing_label{invalid_label_id};
        LabelId                  label_name_buf_id{invalid_label_id};
        std::string              label_name_buf;
        bool                     label_group_open{false};
        // Annotation drag (host-owned via editor extra-drag events).
        // Active between ExtraDragStarted and ExtraDragEnded; the
        // command is pushed only on Ended so a single drag = one undo.
        AnnotationId             dragging_annotation{invalid_annotation_id};
        Point                    annotation_drag_start_pos{0.0f, 0.0f};
        ImVec2                   annotation_drag_start_canvas{0.0f, 0.0f};
    };

    // A file on disk, shared by the tabs that show its pipelines.
    struct PipelineFile
    {
        // Empty until it is saved.
        std::string              path;
        // Every pipeline as last saved, in file order, each as a bundle of one:
        // those without a tab stay in the file.
        std::vector<std::string> pipelines = std::vector<std::string>(1);
    };

    // One open pipeline. Held inside MainWindow via std::unique_ptr so
    // the address is stable -- the canvas::Editor and PiperCanvasGraph
    // bind references to this Document's `graph` and the shared theme
    // and registry, and any reallocation would invalidate them.
    struct Document
    {
        Document(piper::Theme const&        theme,
                 piper::NodeRegistry const& registry);

        Document(Document const&)            = delete;
        Document& operator=(Document const&) = delete;
        Document(Document&&)                 = delete;
        Document& operator=(Document&&)      = delete;

        // Pushes the command, then marks the graph edited.
        void edit(std::unique_ptr<Command> command);
        // Call after any graph change: marks it dirty and rebuilds the canvas.
        void edited();

        piper::Graph                graph;
        piper::CommandStack         command_stack;
        HeldEdit                    held_edit{command_stack};
        PiperCanvasGraph            adapter;
        canvas::Editor              editor;

        std::shared_ptr<PipelineFile> file{std::make_shared<PipelineFile>()};
        // Place in `file->pipelines`.
        std::size_t                 file_index{0};
        // Name within the bundle file (the JSON `pipelines[i].name`).
        std::string                 pipeline_name;
        std::vector<NodeId>         selection;
        std::string                 current_stage;
        std::string                 active_profile;
        // Nodes listed by hand on the profile cards.
        std::unordered_set<NodeId>  profile_rows;

        // Load diagnostics describing the graph, kept until the next load;
        // the others go to the session log.
        std::vector<Diagnostic>     load_diagnostics;
        // What stopped the last engine build; it holds while the graph's
        // execution revision is the one built.
        std::vector<Diagnostic>     build_problems;
        std::size_t                 build_problems_revision{0};
        // Lints, and the load and build problems that still hold: what the canvas,
        // Check, the Run gate and the status bar show.
        ProblemList                 problems;
        // Canvas callouts by problem key: errors dismissed with the
        // message they had (shown again once it changes), warnings pinned.
        std::unordered_map<std::string, std::string> dismissed_problems;
        std::unordered_set<std::string>              pinned_problems;
        // Node whose problems the canvas popup lists.
        NodeId                                       problem_popup{invalid_node_id};

        // Set whenever a command is pushed; cleared on save.
        bool                        dirty = false;
        // Set when something invalidates `problems`. Recomputed
        // lazily by the host once per dirty cycle, not every frame.
        bool                        lint_dirty = true;

        // Stable for the document's lifetime; assigned by MainWindow at
        // construction.
        int                         session_id{0};
        // Path of this doc's autosave file (the recovered one after a
        // recovery), or empty if it hasn't been autosaved yet. Cleared when
        // a clean save deletes the file.
        std::string                 autosave_path;
        std::chrono::steady_clock::time_point last_autosave_at{};
        // Of the last attempt: a failure that repeats is logged once.
        std::error_code             autosave_error;

        PopupState                  popup;

        // Live-engine state. Constructed when the user clicks Run on
        // the toolbar; ticked every frame while engine_running. The
        // engine is auto-rebuilt, its state reset, when
        // command_stack.execution_revision() disagrees with
        // engine_built_revision; layout edits leave it running.
        std::unique_ptr<piper::engine::Engine>     engine;
        bool                                       engine_running{false};
        std::size_t                                engine_built_revision{0};
        // Every named external output, sampled each base tick. The canvas
        // shows each one's last sample.
        scope::Scope                               scope;
        // Output pins probed on the canvas: scope channels after the named outputs.
        Probes                                     probes;
        // Command stack revision the probes were last checked against.
        std::size_t                                probes_revision{0};
        // Input values keyed by external name. Kept across stops and
        // rebuilds, and written to the engine before each frame's ticks.
        std::unordered_map<std::string, LiveInputValue> live_input;
        // Base tick, stage timings (kept in the studio settings) and the
        // engine's clock.
        LiveTimeline                               live_timeline;
    };

    using Documents = std::vector<std::unique_ptr<Document>>;

    // A document of the file at `path`, however the path is written.
    Document* find_document(Documents const& documents, std::string const& path);

    // Writes the file of `doc` to `path`: the pipelines with a tab as they are
    // now, the others as last saved. Every tab of the file moves to `path` and
    // becomes clean. std::errc::device_or_resource_busy when `path` is another
    // open file.
    std::error_code save_document(Documents const& documents, Document const& doc, std::string const& path);
}

#endif
