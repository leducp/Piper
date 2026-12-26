#include <algorithm>

#include "piper/connect.h"

#include "piper/attribute.h"
#include "piper/node.h"

namespace piper
{
    // An "in" label takes a link like an input, an "out" one gives it like an output.
    bool has_role(Graph const& g, PinRef const& pin, AttributeSpec::Role role)
    {
        if (Label const* label = g.find_label(pin.node))
        {
            return (label->kind == LabelKind::In) == (role == AttributeSpec::Role::Input);
        }
        return find_attribute(g, pin.node, pin.attr)->role == role;
    }

    Connect validate_connection(Graph const& g,
                                PinRef const& from,
                                PinRef const& to,
                                TypeCheck const& tc)
    {
        if (g.check_pin(from) or g.check_pin(to))
        {
            return Connect::UnknownPin;
        }

        if (from.node == to.node)
        {
            return Connect::SameNode;
        }

        if (not has_role(g, from, AttributeSpec::Role::Output) or not has_role(g, to, AttributeSpec::Role::Input))
        {
            return Connect::KindMismatch;
        }

        // A label has no type.
        Attribute const* from_attr = find_attribute(g, from.node, from.attr);
        Attribute const* to_attr   = find_attribute(g, to.node, to.attr);
        if (from_attr != nullptr and to_attr != nullptr and not tc.compatible(from_attr->data_type, to_attr->data_type))
        {
            return Connect::TypeMismatch;
        }

        if (std::ranges::contains(g.links(), to, &Link::to))
        {
            return Connect::AlreadyConnected;
        }

        return Connect::Allow;
    }
}
