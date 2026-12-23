#include <algorithm>
#include <cmath>
#include <limits>

#include "piper/app/scope_measure.h"

namespace piper::studio::scope
{
    Extent extent(Samples const& data, std::size_t channel, double t0, double t1)
    {
        Extent e;
        if (channel >= data.values.size())
        {
            return e;
        }
        std::vector<double> const& v = data.values[channel];
        std::size_t const i0 = data.lower_bound(t0);
        std::size_t const i1 = std::max(i0, data.upper_bound(t1));
        for (std::size_t i = i0; i < i1; ++i)
        {
            double const x = v[i];
            if (std::isnan(x))
            {
                continue;
            }
            if (e.count == 0)
            {
                e.min = x;
                e.max = x;
            }
            e.min = std::min(e.min, x);
            e.max = std::max(e.max, x);
            ++e.count;
        }
        return e;
    }

    Measurements measure(Samples const& data, std::size_t channel, double t0, double t1)
    {
        Measurements m;
        if (channel >= data.values.size())
        {
            return m;
        }
        std::vector<double> const& v = data.values[channel];
        std::size_t const i0 = data.lower_bound(t0);
        std::size_t const i1 = std::max(i0, data.upper_bound(t1));
        Extent const e = extent(data, channel, t0, t1);
        if (e.count == 0)
        {
            return m;
        }
        double sum     = 0.0;
        double squares = 0.0;
        for (std::size_t i = i0; i < i1; ++i)
        {
            if (not std::isnan(v[i]))
            {
                sum     += v[i];
                squares += v[i] * v[i];
            }
        }
        m.count        = e.count;
        m.min          = e.min;
        m.max          = e.max;
        m.mean         = sum / double(m.count);
        m.rms          = std::sqrt(squares / double(m.count));
        m.peak_to_peak = m.max - m.min;
        if (not (m.peak_to_peak > 0.0))
        {
            return m;
        }

        double const hysteresis = 0.1 * m.peak_to_peak;
        bool   below  = false;
        double first  = 0.0;
        double last   = 0.0;
        int    rising = 0;
        for (std::size_t i = i0; i < i1; ++i)
        {
            double const x = v[i] - m.mean;
            if (std::isnan(x))
            {
                continue;
            }
            if (x < -hysteresis)
            {
                below = true;
            }
            if (below and x > hysteresis)
            {
                below = false;
                if (rising == 0)
                {
                    first = data.time[i];
                }
                last = data.time[i];
                ++rising;
            }
        }
        if (rising >= 2 and last > first)
        {
            m.frequency = double(rising - 1) / (last - first);
        }
        return m;
    }

    std::vector<Column> envelope(Samples const& data, std::size_t channel, Segment const& segment,
                                 double span, int columns)
    {
        std::vector<Column> out(std::size_t(std::max(columns, 0)));
        if (channel >= data.values.size() or columns <= 0 or not (span > 0.0))
        {
            return out;
        }
        std::vector<double> const& v = data.values[channel];
        std::size_t const end = data.upper_bound(segment.to);
        std::size_t i = data.lower_bound(segment.from);
        int const from = int((segment.from - segment.origin) / span * double(columns));
        for (int c = std::max(from, 0); c < columns and i < end; ++c)
        {
            std::size_t next = end;
            if (c + 1 < columns)
            {
                next = std::min(end, data.lower_bound(segment.origin + double(c + 1) / double(columns) * span));
            }
            std::size_t begin = i;
            double lo = std::numeric_limits<double>::infinity();
            double hi = -lo;
            // NaN compares false: it never wins.
            for (; i < next; ++i)
            {
                lo = std::min(lo, v[i]);
                hi = std::max(hi, v[i]);
            }
            if (lo > hi)
            {
                continue;
            }
            std::size_t last = next - 1;
            while (std::isnan(v[begin]))
            {
                ++begin;
            }
            while (std::isnan(v[last]))
            {
                --last;
            }
            out[std::size_t(c)] = Column{ true, v[begin], v[last], lo, hi };
        }
        return out;
    }
}
