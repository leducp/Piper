#include <algorithm>
#include <cmath>

#include "piper/app/scope_samples.h"

namespace piper::studio::scope
{
    std::string external_id(std::string_view name)
    {
        return "external:" + std::string{ name };
    }

    result<std::size_t> index_of(std::vector<std::string> const& names, std::string_view name)
    {
        auto const it = std::ranges::find(names, name);
        if (it == names.end())
        {
            return not_found();
        }
        return std::size_t(it - names.begin());
    }

    result<std::size_t> Samples::channel(std::string_view id) const
    {
        return index_of(ids, id);
    }

    result<std::size_t> Samples::stage(std::string_view name) const
    {
        return index_of(stages, name);
    }

    std::size_t Samples::lower_bound(double t) const
    {
        return std::size_t(std::lower_bound(time.begin(), time.end(), t) - time.begin());
    }

    std::size_t Samples::upper_bound(double t) const
    {
        return std::size_t(std::upper_bound(time.begin(), time.end(), t) - time.begin());
    }

    Samples Samples::slice(double t0, double t1) const
    {
        Samples out;
        out.ids    = ids;
        out.stages = stages;
        std::size_t const i0 = lower_bound(t0);
        std::size_t const i1 = std::max(i0, upper_bound(t1));
        out.time.assign(time.begin() + std::ptrdiff_t(i0), time.begin() + std::ptrdiff_t(i1));
        out.fired.assign(fired.begin() + std::ptrdiff_t(i0), fired.begin() + std::ptrdiff_t(i1));
        out.values.resize(values.size());
        for (std::size_t c = 0; c < values.size(); ++c)
        {
            out.values[c].assign(values[c].begin() + std::ptrdiff_t(i0), values[c].begin() + std::ptrdiff_t(i1));
        }
        return out;
    }

    result<double> Samples::value_at(std::size_t channel, double t) const
    {
        if (channel >= values.size() or empty())
        {
            return not_found();
        }
        if (t < time.front() or t > time.back())
        {
            return not_found();
        }
        double const v = values[channel][upper_bound(t) - 1];
        if (std::isnan(v))
        {
            return not_found();
        }
        return v;
    }

    result<double> Window::time_at(double fraction) const
    {
        for (auto const& s : segments)
        {
            double const t = s.origin + fraction * span;
            if (t < s.from or t > s.to)
            {
                continue;
            }
            if (data == nullptr or data->empty() or t < data->time.front() or t > data->time.back())
            {
                return not_found();
            }
            return t;
        }
        return not_found();
    }

    result<double> Window::interval(double from, double to) const
    {
        return time_at(from).and_then([&](double a)
        {
            return time_at(to).transform([&](double b) { return b - a; });
        });
    }

    std::pair<double, double> Window::range() const
    {
        if (segments.empty())
        {
            return { 0.0, 0.0 };
        }
        double lo = segments.front().from;
        double hi = segments.front().to;
        for (auto const& s : segments)
        {
            lo = std::min(lo, s.from);
            hi = std::max(hi, s.to);
        }
        return { lo, hi };
    }
}
