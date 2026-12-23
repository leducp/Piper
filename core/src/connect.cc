#include "piper/connect.h"

#include "piper/attribute.h"
#include "piper/node.h"

namespace piper
{
    Connect validate_connection(Graph const& g,
                                PinRef const& from,
                                PinRef const& to,
                                TypeCheck const& tc)
    {
        Attribute const* from_attr = find_attribute(g, from.node, from.attr);
        Attribute const* to_attr   = find_attribute(g, to.node, to.attr);
        if (from_attr == nullptr or to_attr == nullptr)
        {
            return Connect::UnknownPin;
        }

        if (from.node == to.node)
        {
            return Connect::SameNode;
        }

        if (from_attr->role != AttributeSpec::Role::Output)
        {
            return Connect::KindMismatch;
        }
        if (to_attr->role != AttributeSpec::Role::Input)
        {
            return Connect::KindMismatch;
        }

        if (not tc.compatible(from_attr->data_type, to_attr->data_type))
        {
            return Connect::TypeMismatch;
        }

        for (auto const& l : g.links())
        {
            if (l.to == to)
            {
                return Connect::AlreadyConnected;
            }
        }

        return Connect::Allow;
    }
}
