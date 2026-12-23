#ifndef PIPER_APP_MAIN_WINDOW_H
#define PIPER_APP_MAIN_WINDOW_H

#include <array>
#include <chrono>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <vector>

#include "piper/app/actions.h"
#include "piper/app/document.h"
#include "piper/app/palette.h"
#include "piper/app/panels/inspector_panel.h"
#include "piper/app/panels/profiles_panel.h"
#include "piper/app/panels/stages_panel.h"
#include "piper/app/session_log.h"
#include "piper/canvas/cull.h"
#include "piper/canvas/style.h"
#include "piper/diagnostic.h"
#include "piper/registry.h"
#include "piper/serialize_v2.h"

#include "piper/engine/builtin_steps.h"
#include "piper/engine/registry.h"
#include "piper/theme.h"

namespace piper::studio
{
    struct Settings;

    enum class AlignMode { Left, Right, Top, Bottom, CenterH, CenterV };

    // Panels around the shared canvas: Edit (profiles, inspector), Run
    // (stages and timing, live panel, collapsible inspector), Check (problems).
    enum class Workspace { Edit, Run, Check };

    enum class CheckTab { Problems, Log };

    // Directory a native file dialog opens at: that of `reference`, else the
    // working directory.
    std::string dialog_start_dir(std::string const& reference);

    class MainWindow
    {
    public:
        explicit MainWindow(float dpi_scale = 1.0f);

        // Adds to the session log; the status bar shows the latest
        // warning or error. Only the UI thread calls this.
        void log(Diagnostic::Severity severity, std::string message);

        // Fails on a hard load error (missing file / malformed
        // JSON / unsupported version). Soft drift goes to the session log
        // and does not fail the load; what describes the graph stays a
        // problem of the document until an edit resolves it.
        // Each pipeline of the file gets a tab, unless it has one already.
        std::error_code load_file(std::string const& path);

        // Renders the current frame. Call between ImGui::NewFrame
        // and ImGui::Render. Returns false when the user has asked
        // to quit (File -> Quit, Ctrl+Q) AND any unsaved-changes
        // confirmation has been resolved.
        bool draw();

        // Begin a quit attempt from anywhere safe to call (including
        // outside an ImGui frame -- e.g. from main.cc when the GLFW
        // window-close button fires). If any document is dirty the
        // next draw() opens a confirmation popup; otherwise the next
        // draw() returns false.
        void request_quit();

        // True when the render loop should keep polling rather than
        // blocking on glfwWaitEventsTimeout (e.g. stage auto-play
        // needs frames to advance the timer).
        bool wants_continuous_render() const
        {
            if (stage_cycle_active_) { return true; }
            for (auto const& d : documents_)
            {
                if (d->engine_running and not d->live_timeline.paused()) { return true; }
            }
            return false;
        }

        // Read-only theme access for the host (e.g. to load fonts at
        // startup before the first frame).
        piper::Theme const& theme() const { return theme_; }

        // Drain any pending font change. Returns true on the frame the
        // host should rebuild the ImGui font atlas; out-params hold the
        // requested path (empty = ImGui default) and pixel size.
        bool consume_font_reload(std::string& path, float& size);

        void set_workspace(Workspace workspace);
        void set_colour_by(ColourBy colour_by);

    private:
        friend struct MainWindowTest;

        // ---- Document lifecycle ----
        Document*       active();

        // Adds a fresh untitled document and makes it active.
        Document& add_untitled_document();

        // Wires editor callbacks (context menu, body renderer, ...) for
        // a freshly-created document. The lambdas capture `this` and
        // `&doc` so they can reach both shared (registry, theme) and
        // per-doc (graph, command_stack, ...) state.
        void wire_document_callbacks(Document& doc);

        // Drains the active document's editor events and applies them
        // through the document's command stack.
        void process_editor_events(Document& doc);

        // Body of the canvas popup; `hovered` is invalid on empty canvas.
        void draw_context_menu(Document& doc, canvas::NodeId hovered, ImVec2 const& canvas_pos);

        // Tab title shown in the tab bar: file basename or "untitled-N",
        // with a trailing "*" when dirty.
        std::string tab_title(Document const& doc, int idx) const;

        // Close attempt that may pop a "save changes?" prompt for
        // dirty docs. The actual erase happens in process_pending_close.
        void request_close(int idx);
        void process_pending_close();
        // Quits, or asks first when a document is dirty.
        void resolve_quit_request();
        void draw_tabs();
        void draw_confirm_close();
        void draw_confirm_quit();

        void try_load_theme();
        void poll_theme_reload();
        void apply_current_theme();
        // The font picked in the studio wins over the theme's.
        void use_saved_font(Settings const& settings);

        void copy_to_clipboard(Document& doc, std::span<canvas::NodeId const> ids);
        bool paste_from_clipboard(Document& doc, ImVec2 const& at_canvas);

        // Spawns a node of the given type at the canvas-space pos in
        // the given document, through AddNodeCommand.
        void add_node_at(Document& doc,
                         piper::NodeType const& type,
                         ImVec2 const& canvas_pos);

        // Opens an autosave as unsaved work; its file stays until that work is
        // saved or discarded.
        std::error_code recover_autosave(std::string const& path);
        // Logs why the file cannot be read.
        result<PipelineFile> read_pipelines(std::string const& path);
        // A tab for each pipeline of `file` that has none; `source` names the
        // file in the log.
        std::error_code open_tabs(std::shared_ptr<PipelineFile> const& file, std::string const& source);
        void open_pipeline(v2::Pipeline pipeline, std::shared_ptr<PipelineFile> const& file,
                           std::size_t index, std::string const& source);

        // save_document(), logged, then the settings of every tab of the file.
        std::error_code save_to(Document& doc, std::string const& path);
        // Saves to the document's path, asking for one when it has none.
        // std::errc::operation_canceled when the user picks none.
        std::error_code save(Document& doc);
        std::error_code save_as(Document& doc);
        // Saves every dirty document; stops at the first one not saved, and shows it.
        std::error_code save_all();
        // Ask for a file, then load it.
        void open_file(Document const& doc);
        void load_node_types(Document const& doc);

        // Recomputes doc.problems when lint_dirty.
        void refresh_problems(Document& doc);
        // Falls back to the default profile when the active one is unset or gone.
        void ensure_active_profile(Document& doc);

        // Required (non-optional) input pins with no incoming link, as
        // {node, attr}. Nodes the engine never runs are left out.
        std::vector<std::pair<NodeId, std::string>>
        unwired_required_inputs(Document const& doc) const;

        // Selected nodes (labels excluded) with their positions: what
        // align and distribute move.
        std::vector<std::pair<NodeId, Point>> selected_node_positions(Document const& doc) const;
        // Why align (2 nodes) or distribute (3 nodes) cannot run; empty when it can.
        std::string arrange_blocker(Document const& doc, std::size_t needed) const;
        void align_selection(Document& doc, AlignMode mode);
        void distribute_selection(Document& doc, bool horizontal);

        void poll_autosave();
        void draw_autosave_recovery();

        void draw_font_picker();
        void draw_shortcuts();
        void draw_about();

        // Commits or reverts the edits left open in every document but `shown`.
        void settle_hidden_popups(Document const& shown);
        void draw_annotation_popup(Document& doc);
        void draw_node_popup(Document& doc);
        void draw_label_popup(Document& doc);

        // Studio actions (studio_actions.cc): the keyboard, the menus and the
        // command palette run the same ones.
        std::vector<Action> menu_actions(Document& doc);
        void run_shortcuts();
        // Menu actions, then one per profile, stage, output pin, node and node type.
        std::vector<Action> palette_actions(Document& doc);
        void toggle_snap();
        // Lists only `group` when it is not empty; closes the palette when it already shows it.
        void open_palette(std::string const& group);
        // Draws the open palette and runs the action picked in it.
        void run_palette(Document& doc);

        // Walk every open doc and clear UnknownNodeType diagnostics
        // whose type now resolves in the current registry, and mark
        // their adapter for rebuild + lint recompute. Called after a
        // node-pack load so previously-broken docs become usable
        // without a reload.
        void refresh_after_pack_load();

        // MRU list maintenance: prepend `path`, dedupe, truncate to 10,
        // persist to settings.
        void touch_recent_file(std::string const& path);
        void draw_recent_menu(bool recent_was_open);

        // Displayed-stage navigation on the active document; the cycle
        // advances it every 2 s.
        std::string stages_blocker(Document const& doc) const;
        void select_stage(Document& doc, std::string const& name);
        void step_stage(Document& doc, int step);
        void toggle_stage_cycle();
        void tick_stage_cycle(Document& doc);

        // Live engine control. Toggle starts and stops; tick rebuilds
        // the engine if the graph has been mutated since the last
        // build, then runs the base ticks due on the wall clock. Every
        // running document ticks each frame, shown or not.
        // Why Run cannot start; empty when it can.
        std::string run_blocker(Document const& doc) const;
        void toggle_engine_run(Document& doc);
        void tick_engine_live(Document& doc);
        // Builds doc.engine on the live timeline's clock; false after
        // logging an error when the build or the active profile fails.
        bool build_live_engine(Document& doc, char const* failure);
        void stop_live_engine(Document& doc);
        // Applies doc.active_profile to a built engine. On failure the
        // engine is stopped after logging an error.
        bool apply_live_profile(Document& doc);
        // Probes: scope channels reading output pins, never part of the graph.
        void add_probe(Document& doc, Probe const& probe);
        void remove_probe(Document& doc, Probe const& probe);
        // Samples a probe from the running engine.
        void read_probe(Document& doc, Probes::Entry const& entry);
        // Follows renames; pauses probes whose pin is gone, in the scope too.
        void refresh_probes(Document& doc);
        // Recomputes what is observed on the canvas after the probes changed.
        void observe_probes(Document& doc);
        // Per pipeline file, in the studio settings (file_settings.cc).
        // Writes the settings; a failure goes to the session log.
        void store_settings(Settings const& settings);
        void save_probes(Document const& doc);
        void save_timing(Document const& doc);
        void restore_file_settings(Document& doc);
        void draw_live_inputs(Document& doc);
        void draw_live_dock(Document& doc, ImVec2 size);
        void draw_scope(Document& doc);
        // Asks for a file, then saves the capture; logs the outcome.
        void export_scope(Document const& doc);
        void draw_stage_timing(Document& doc);

        // Workspace layout.
        void draw_menu_bar(Document const& doc);
        void select_profile(Document& doc, std::string const& name);
        void draw_profile_combo(Document& doc, float width);
        void draw_stage_menu(Document& doc);
        void draw_toolbar(Document& doc);
        void draw_workspace(Document& doc, ImVec2 origin, ImVec2 size);
        void draw_canvas(Document& doc);
        void draw_inspector(Document& doc);
        void draw_profiles(Document& doc);
        void draw_run_side(Document& doc);
        void draw_check_side(Document& doc);
        void draw_problems(Document& doc);
        void draw_log();
        void draw_status_bar(Document& doc);
        void select_and_centre(Document& doc, NodeId id);
        void select_and_centre(Document& doc, Link const& link);
        std::string inspector_blocker() const;
        void toggle_inspector();

        piper::Theme              theme_;
        piper::NodeRegistry       registry_;
        piper::engine::StepRegistry step_registry_;
        canvas::Style         canvas_style_;
        canvas::LayoutMetrics canvas_layout_;
        float                 dpi_scale_{1.0f};
        bool                     wants_font_reload_{false};
        bool                     font_picker_open_{false};
        bool                     about_open_{false};
        int                      about_selected_{0};
        bool                     autosave_recovery_open_{false};
        std::vector<std::string> autosave_pending_;
        bool                     shortcuts_open_{false};
        PaletteState             palette_;
        // menu_actions() of the active document, rebuilt each frame.
        std::vector<Action>      actions_;
        std::vector<std::string> system_fonts_;
        bool                     system_fonts_scanned_{false};
        std::string              font_filter_buf_;
        std::string              font_path_buf_;
        float                    font_pending_size_{16.0f};
        InspectorPanel      inspector_;
        StagesPanel         stages_panel_;
        ProfilesPanel          profiles_panel_;

        Documents                              documents_;
        int                                    next_session_id_{1};
        std::chrono::steady_clock::time_point  autosave_last_check_{};
        std::vector<std::string>               recent_files_;
        // Per recent file, why it cannot be opened; checked when Open Recent opens.
        std::vector<std::string>               recent_reasons_;
        bool                                   recent_menu_open_{false};
        // Index into documents_; -1 when the vector is empty (transient).
        int                                    active_doc_idx_{-1};
        // session_id of the document the tab bar shows; it follows active_doc_idx_.
        int                                    shown_tab_{0};
        // Set by request_close; consumed at end of frame.
        int                                    pending_close_idx_{-1};
        // While confirming, the doc index awaiting the user's choice.
        int                                    confirm_close_idx_{-1};
        // Opens the prompt in the root window, whatever scope asked for it.
        bool                                   confirm_close_pending_{false};

        // Cross-document cut/copy clipboard. Pasting in a different tab
        // duplicates structure (ids regenerated through paste flow).
        struct ClipboardEntry
        {
            Node                                             node;
            std::vector<std::pair<std::string, std::string>> modes;   // (profile, mode)
        };
        struct Clipboard
        {
            std::vector<ClipboardEntry> nodes;
            std::vector<Label>          labels;
            std::vector<Link>           internal_links;
            Point                       origin;
        };
        Clipboard                           clipboard_;

        std::string                         theme_path_;
        std::filesystem::file_time_type     theme_mtime_{
            std::filesystem::file_time_type::min()};
        std::chrono::steady_clock::time_point theme_last_check_{};

        // Sizes in pixels, scaled by dpi_scale_ at construction.
        struct WorkspaceLayout
        {
            float side_width{300.0f};
            float inspector_width{340.0f};
            bool  inspector_open{true};
            float dock_height{320.0f};
            // Live inputs beside the scope, or above it when the dock is narrow.
            float inputs_width{300.0f};
            float inputs_height{110.0f};
            bool  inputs_open{true};
        };
        Workspace                      workspace_{Workspace::Edit};
        std::array<WorkspaceLayout, 3> layouts_{};
        // Check: per-severity filter, and the problem last clicked.
        std::array<bool, 3>            problems_shown_{ true, true, true };
        std::string                    problem_selected_;
        CheckTab                       check_tab_{CheckTab::Problems};
        SessionLog                     log_;
        // Screen rect of the scope in the last frame, empty outside Run: an
        // output pin dragged onto it gets probed.
        ImVec2                         scope_drop_min_{};
        ImVec2                         scope_drop_max_{};

        // The mouse was over the canvas pane in the last frame, and no field was being edited.
        bool                canvas_hovered_{false};
        bool                minimap_visible_{true};
        ColourBy            colour_by_{ColourBy::rate};

        bool                                  stage_cycle_active_{false};
        std::chrono::steady_clock::time_point stage_cycle_next_advance_{};

        bool                running_{true};
        // request_quit() sets quit_requested_ from anywhere; the next
        // draw() either opens ##confirm_quit (if any doc is dirty) or
        // sets running_ = false straight away.
        bool                quit_requested_{false};
    };
}

#endif
