#ifndef PIPER_APP_DOCUMENT_H
#define PIPER_APP_DOCUMENT_H

#include <chrono>
#include <cstddef>
#include <functional>
#include <stdint.h>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include <imgui.h>

#include "piper/annotation.h"
#include "piper/app/canvas_adapter.h"
#include "piper/app/live_timeline.h"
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

    // Reads one external output of the live engine into its history.
    struct LiveProbe
    {
        std::function<float()> read;
        std::vector<float>*    history;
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

        piper::Graph                graph;
        piper::CommandStack         command_stack;
        PiperCanvasGraph            adapter;
        canvas::Editor              editor;

        // Empty when the document has never been saved (untitled).
        std::string                 loaded_path;
        // Name within the bundle file (the JSON `pipelines[i].name`).
        // When multiple tabs share a `loaded_path`, this disambiguates
        // them and is preserved on save.
        std::string                 pipeline_name;
        std::vector<NodeId>         selection;
        std::string                 current_stage;
        std::string                 active_profile;

        // Load diagnostics describing the graph, kept until the next load;
        // the others go to the session log.
        std::vector<Diagnostic>     load_diagnostics;
        // The load_diagnostics that still hold, recomputed with the lints.
        std::vector<Diagnostic>     diagnostics;
        // Recomputed each frame from the current graph state.
        std::vector<Diagnostic>     lint_diagnostics;

        // Set whenever a command is pushed; cleared on save.
        bool                        dirty = false;
        // Set when something invalidates `lint_diagnostics`. Recomputed
        // lazily by the host once per dirty cycle, not every frame.
        bool                        lint_dirty = true;

        // Per-session id used as the autosave filename stem. Stable for
        // the document's lifetime; assigned by MainWindow at construction.
        int                         session_id{0};
        // Path of this doc's autosave file, or empty if it hasn't been
        // autosaved yet. Cleared when a clean save deletes the file.
        std::string                 autosave_path;
        std::chrono::steady_clock::time_point last_autosave_at{};

        PopupState                  popup;

        // Live-engine state. Constructed when the user clicks Run on
        // the toolbar; ticked every frame while engine_running. The
        // engine is auto-rebuilt when command_stack.revision()
        // disagrees with engine_built_revision (graph mutated since
        // build); state resets on rebuild, which is fine for "tweak,
        // see" interactivity.
        std::unique_ptr<piper::engine::Engine>     engine;
        bool                                       engine_running{false};
        std::size_t                                engine_built_revision{0};
        // Bounded output histories, keyed by external name. The Live
        // plots draw them; the canvas shows each one's last sample.
        std::unordered_map<std::string, std::vector<float>> probe_history;
        // Bound to the engine's outputs and probe_history at each build.
        std::vector<LiveProbe>                     live_probes;
        // Input values keyed by external name. Kept across stops and
        // rebuilds, and written to the engine before each frame's ticks.
        std::unordered_map<std::string, LiveInputValue> live_input;
        // Base tick, stage timings (not saved in the file) and the
        // engine's clock.
        LiveTimeline                               live_timeline;
        // True: all probes overlaid on one plot (phase relationships
        // visible). False: one plot per probe (each gets its own
        // y-axis range, less crowding for probes at very different
        // scales). Toggled from the Live panel.
        bool                                       live_merge_probe_plots{true};
    };
}

#endif
