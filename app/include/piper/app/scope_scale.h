#ifndef PIPER_APP_SCOPE_SCALE_H
#define PIPER_APP_SCOPE_SCALE_H

#include <optional>

namespace piper::studio::scope
{
    constexpr int horizontal_divisions = 10;
    constexpr int vertical_divisions   = 8;

    // 1-2-5 ladder.
    double ceil_125(double value);
    double step_125(double value, int steps);

    // Units per division and offset in divisions.
    struct Scale
    {
        double per_division{1.0};
        double offset{0.0};
    };

    // Fits [lo, hi] into six of the eight divisions, offset snapped to half a division.
    Scale fit(double lo, double hi);
    // Timebase showing about two periods; the current one without a frequency.
    double fit_timebase(std::optional<double> frequency, double current);

    // Grows the scale as soon as the signal leaves the screen; shrinks it only
    // after the signal stayed inside a smaller scale for `settle` seconds.
    class AutoRange
    {
    public:
        static constexpr double settle = 2.0;

        // Returns true when the scale changed.
        bool update(double lo, double hi, double now);
        void reset() { valid_ = false; shrink_since_.reset(); }
        Scale const& scale() const { return scale_; }

    private:
        bool                  valid_{false};
        Scale                 scale_;
        std::optional<double> shrink_since_;
    };
}

#endif
