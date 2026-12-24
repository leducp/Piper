#include <algorithm>
#include <cmath>

#include "piper/app/scope_capture.h"
#include "piper/app/scope_scale.h"

namespace piper::studio::scope
{
    double ladder_value(long index)
    {
        constexpr double mantissa[] = { 1.0, 2.0, 5.0 };
        long decade = index / 3;
        long step   = index % 3;
        if (step < 0)
        {
            step   += 3;
            decade -= 1;
        }
        return mantissa[step] * std::pow(10.0, double(decade));
    }

    long ladder_index(double value)
    {
        double const decade = std::floor(std::log10(value));
        double const m      = value / std::pow(10.0, decade);
        long const base     = long(decade) * 3;
        constexpr double tolerance = 1.0e-9;
        if (m <= 1.0 + tolerance)
        {
            return base;
        }
        if (m <= 2.0 + tolerance)
        {
            return base + 1;
        }
        if (m <= 5.0 + tolerance)
        {
            return base + 2;
        }
        return base + 3;
    }

    double ceil_125(double value)
    {
        if (not (value > 0.0) or std::isinf(value))
        {
            return 1.0;
        }
        return ladder_value(ladder_index(value));
    }

    double step_125(double value, int steps)
    {
        if (not (value > 0.0) or std::isinf(value))
        {
            return 1.0;
        }
        return ladder_value(ladder_index(value) + steps);
    }

    Scale fit(double lo, double hi)
    {
        double range = hi - lo;
        if (not (range > 0.0))
        {
            range = std::max(std::abs(lo), std::abs(hi));
        }
        if (not (range > 0.0))
        {
            range = 1.0;
        }
        Scale s;
        s.per_division = ceil_125(range / 6.0);
        s.offset       = 0.0 - std::round((lo + hi) / 2.0 / s.per_division * 2.0) / 2.0;
        return s;
    }

    double fit_timebase(std::optional<double> frequency, double current)
    {
        if (not frequency or not (*frequency > 0.0))
        {
            return current;
        }
        double const wanted = 2.0 / (*frequency * horizontal_divisions);
        return std::clamp(ceil_125(wanted), Capture::min_timebase, Capture::max_timebase);
    }

    bool AutoRange::update(double lo, double hi, double now)
    {
        if (not (lo <= hi))
        {
            return false;
        }
        Scale const wanted = fit(lo, hi);
        if (not valid_)
        {
            valid_ = true;
            scale_ = wanted;
            shrink_since_.reset();
            return true;
        }
        double const half   = vertical_divisions / 2.0;
        double const top    = (half - scale_.offset) * scale_.per_division;
        double const bottom = (-half - scale_.offset) * scale_.per_division;
        if (lo < bottom or hi > top)
        {
            scale_ = wanted;
            shrink_since_.reset();
            return true;
        }
        if (wanted.per_division >= scale_.per_division)
        {
            shrink_since_.reset();
            return false;
        }
        if (not shrink_since_)
        {
            shrink_since_ = now;
            return false;
        }
        if (now - *shrink_since_ < settle)
        {
            return false;
        }
        scale_ = wanted;
        shrink_since_.reset();
        return true;
    }
}
