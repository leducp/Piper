#include <algorithm>

#include "piper/graph.h"

namespace piper
{
    AnnotationId Graph::add_annotation(Annotation const& a)
    {
        Annotation copy = a;
        copy.id = next_annotation_id_++;
        annotations_.push_back(copy);
        return copy.id;
    }

    std::error_code Graph::insert_annotation(Annotation const& a)
    {
        return insert_annotation_at(a, annotations_.size());
    }

    std::error_code Graph::insert_annotation_at(Annotation const& a, std::size_t index)
    {
        if (a.id == invalid_annotation_id)
        {
            return GraphError::InvalidId;
        }
        if (find_annotation(a.id) != nullptr)
        {
            return GraphError::DuplicateId;
        }
        annotations_.insert(annotations_.begin() + std::ptrdiff_t(std::min(index, annotations_.size())), a);
        if (a.id >= next_annotation_id_)
        {
            next_annotation_id_ = a.id + 1;
        }
        return {};
    }

    std::error_code Graph::remove_annotation(AnnotationId id)
    {
        if (std::erase_if(annotations_, [id](Annotation const& a) { return a.id == id; }) == 0)
        {
            return GraphError::UnknownAnnotation;
        }
        return {};
    }

    std::error_code Graph::set_annotation_pos(AnnotationId id, Point pos)
    {
        Annotation* a = find_annotation_mut(id);
        if (a == nullptr)
        {
            return GraphError::UnknownAnnotation;
        }
        a->pos = pos;
        return {};
    }

    std::error_code Graph::set_annotation_size(AnnotationId id, Point size)
    {
        Annotation* a = find_annotation_mut(id);
        if (a == nullptr)
        {
            return GraphError::UnknownAnnotation;
        }
        a->size = size;
        return {};
    }

    std::error_code Graph::set_annotation_text(AnnotationId id, std::string const& text)
    {
        Annotation* a = find_annotation_mut(id);
        if (a == nullptr)
        {
            return GraphError::UnknownAnnotation;
        }
        a->text = text;
        return {};
    }

    std::error_code Graph::set_annotation_color(AnnotationId id, rgba color)
    {
        Annotation* a = find_annotation_mut(id);
        if (a == nullptr)
        {
            return GraphError::UnknownAnnotation;
        }
        a->color = color;
        return {};
    }

    LabelId Graph::add_label(LabelKind kind, std::string const& name, Point pos)
    {
        Label l;
        l.id   = next_node_id_++;
        l.kind = kind;
        l.name = name;
        l.pos  = pos;
        labels_.push_back(l);
        return l.id;
    }

    std::error_code Graph::insert_label(Label const& l)
    {
        return insert_label_at(l, labels_.size());
    }

    std::error_code Graph::insert_label_at(Label const& l, std::size_t index)
    {
        if (l.id == invalid_label_id)
        {
            return GraphError::InvalidId;
        }
        if (find_label(l.id) != nullptr or find_node(l.id) != nullptr)
        {
            return GraphError::DuplicateId;
        }
        labels_.insert(labels_.begin() + std::ptrdiff_t(std::min(index, labels_.size())), l);
        if (l.id >= next_node_id_)
        {
            next_node_id_ = l.id + 1;
        }
        return {};
    }

    std::error_code Graph::remove_label(LabelId id)
    {
        if (std::erase_if(labels_, [id](Label const& l) { return l.id == id; }) == 0)
        {
            return GraphError::UnknownLabel;
        }
        // Cascade incident links so the graph stays consistent.
        std::erase_if(links_, [id](Link const& l) { return l.from.node == id or l.to.node == id; });
        return {};
    }

    std::error_code Graph::set_label_name(LabelId id, std::string const& name)
    {
        Label* l = find_label_mut(id);
        if (l == nullptr)
        {
            return GraphError::UnknownLabel;
        }
        l->name = name;
        return {};
    }

    std::error_code Graph::set_label_pos(LabelId id, Point pos)
    {
        Label* l = find_label_mut(id);
        if (l == nullptr)
        {
            return GraphError::UnknownLabel;
        }
        l->pos = pos;
        return {};
    }

    std::error_code Graph::set_label_color(LabelId id, rgba color)
    {
        Label* l = find_label_mut(id);
        if (l == nullptr)
        {
            return GraphError::UnknownLabel;
        }
        l->color = color;
        return {};
    }

    std::size_t Graph::repair_label_clusters()
    {
        std::size_t changed = 0;
        for (std::size_t i = 0; i < labels_.size(); ++i)
        {
            Label const& canonical = labels_[i];
            if (canonical.name.empty()) { continue; }
            for (std::size_t j = i + 1; j < labels_.size(); ++j)
            {
                Label& other = labels_[j];
                if (other.name != canonical.name) { continue; }
                if (other.color == canonical.color) { continue; }
                other.color = canonical.color;
                ++changed;
            }
        }
        return changed;
    }
}
