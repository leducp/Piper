#ifndef PIPER_CONNECT_H
#define PIPER_CONNECT_H

#include "piper/graph.h"
#include "piper/link.h"
#include "piper/type_check.h"

namespace piper
{
    enum class Connect
    {
        Allow,
        UnknownPin,
        SameNode,
        KindMismatch,        // from gives no value, or to takes none
        TypeMismatch,
        AlreadyConnected,    // input pin already has an incoming link
    };

    // Both ends may be labels.
    Connect validate_connection(Graph const& g,
                                PinRef const& from,
                                PinRef const& to,
                                TypeCheck const& tc);
}

#endif
