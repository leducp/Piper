#ifndef PIPER_APP_SCOPE_MEASURE_H
#define PIPER_APP_SCOPE_MEASURE_H

#include <cstddef>
#include <optional>
#include <vector>

#include "piper/app/scope_samples.h"

namespace piper::studio::scope
{
    struct Measurements
    {
        std::size_t count{0};
        double      min{0.0};
        double      max{0.0};
        double      peak_to_peak{0.0};
        double      mean{0.0};
        double      rms{0.0};
        // Rising crossings of the mean with 10 % pk-pk hysteresis; none without two of them.
        std::optional<double> frequency;
    };

    Measurements measure(Samples const& data, std::size_t channel, double t0, double t1);

    struct Extent
    {
        std::size_t count{0};
        double      min{0.0};
        double      max{0.0};
    };

    // Min and max only, for ranging.
    Extent extent(Samples const& data, std::size_t channel, double t0, double t1);

    // Per pixel column min/max, so a one-sample spike always reaches the screen.
    struct Column
    {
        bool   any{false};
        double first{0.0};
        double last{0.0};
        double min{0.0};
        double max{0.0};
    };

    // Columns of one segment over `columns` pixels spanning `span` seconds.
    std::vector<Column> envelope(Samples const& data, std::size_t channel, Segment const& segment,
                                 double span, int columns);
}

#endif
