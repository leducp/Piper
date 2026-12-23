#ifndef PIPER_TESTS_FIXTURES_TEST_HELPERS_H
#define PIPER_TESTS_FIXTURES_TEST_HELPERS_H

#include <vector>

#include "piper/node_type.h"

namespace piper::fixtures
{
    // Diagnostics of a graph load or of an engine build.
    template<typename D>
    std::vector<D> of_kind(std::vector<D> const& diagnostics, typename D::Kind kind)
    {
        std::vector<D> found;
        for (D const& d : diagnostics)
        {
            if (d.kind == kind)
            {
                found.push_back(d);
            }
        }
        return found;
    }

    template<typename D>
    bool any_of_kind(std::vector<D> const& diagnostics, typename D::Kind kind)
    {
        return not of_kind(diagnostics, kind).empty();
    }

    NodeType make_adder();
    NodeType make_simple_type();
}

#endif
