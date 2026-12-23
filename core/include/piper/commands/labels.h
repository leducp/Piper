#ifndef PIPER_COMMANDS_LABELS_H
#define PIPER_COMMANDS_LABELS_H

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "piper/annotation.h"
#include "piper/command.h"
#include "piper/commands/set_field.h"
#include "piper/label.h"
#include "piper/link.h"

namespace piper
{
    // ---- Annotation CRUD ----

    class AddAnnotationCommand : public Command
    {
    public:
        explicit AddAnnotationCommand(Annotation const& a) : snapshot_(a) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;
        bool affects_execution() const override { return false; }

        AnnotationId annotation_id() const { return snapshot_.id; }

    private:
        Annotation snapshot_;
        bool       first_apply_{true};
    };

    class DeleteAnnotationCommand : public Command
    {
    public:
        explicit DeleteAnnotationCommand(AnnotationId id) : id_(id) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;
        bool affects_execution() const override { return false; }

    private:
        AnnotationId             id_;
        std::optional<Annotation> snapshot_;
        std::size_t              original_index_{0};
    };

    using SetAnnotationTextCommand = SetFieldCommand<
        std::string, &Graph::find_annotation, &Annotation::text, &Graph::set_annotation_text,
        Affects::Display, Merge::No, AnnotationId>;
    using SetAnnotationPosCommand = SetFieldCommand<
        Point, &Graph::find_annotation, &Annotation::pos, &Graph::set_annotation_pos,
        Affects::Display, Merge::Yes, AnnotationId>;
    using SetAnnotationSizeCommand = SetFieldCommand<
        Point, &Graph::find_annotation, &Annotation::size, &Graph::set_annotation_size,
        Affects::Display, Merge::Yes, AnnotationId>;
    using SetAnnotationColorCommand = SetFieldCommand<
        rgba, &Graph::find_annotation, &Annotation::color, &Graph::set_annotation_color,
        Affects::Display, Merge::Yes, AnnotationId>;

    // ---- Label CRUD ----

    class AddLabelCommand : public Command
    {
    public:
        AddLabelCommand(LabelKind kind, std::string const& name, Point pos)
            : kind_(kind), name_(name), pos_(pos) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

        LabelId label_id() const { return snapshot_.id; }

    private:
        LabelKind   kind_;
        std::string name_;
        Point       pos_;
        Label       snapshot_;
        bool        first_apply_{true};
    };

    class DeleteLabelCommand : public Command
    {
    public:
        explicit DeleteLabelCommand(LabelId id) : id_(id) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        LabelId               id_;
        std::optional<Label>  snapshot_;
        std::size_t           original_index_{0};
        std::vector<Link>     incident_links_;
    };

    class SetLabelNameCommand : public Command
    {
    public:
        SetLabelNameCommand(LabelId id, std::string const& name)
            : id_(id), new_name_(name) {}

        void apply(Graph& g)  override;
        void revert(Graph& g) override;

    private:
        LabelId                    id_;
        std::string                new_name_;
        std::optional<std::string> old_name_;
        // Capture the renamed label's pre-rename color so revert can
        // undo any cluster-color inheritance applied by apply().
        std::optional<rgba>        old_color_;
    };

    using MoveLabelCommand = SetFieldCommand<
        Point, &Graph::find_label, &Label::pos, &Graph::set_label_pos,
        Affects::Display, Merge::No, LabelId>;

    // Applies new_color to the entire same-name cluster containing
    // `id` so a Source and its Sinks always share the cluster color.
    // Empty-named labels are treated as a singleton (no fan-out).
    class SetLabelColorCommand : public Command
    {
    public:
        SetLabelColorCommand(LabelId id, rgba color) : id_(id), new_color_(color) {}

        void apply(Graph& g)         override;
        void revert(Graph& g)        override;
        bool affects_execution() const override { return false; }
        bool try_merge(Command const& next) override;
        void const* merge_tag() const override;

    private:
        LabelId                                       id_;
        rgba                                          new_color_;
        std::optional<std::vector<std::pair<LabelId, rgba>>> old_colors_;
    };
}

#endif
