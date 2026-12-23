#include <algorithm>
#include <array>
#include <cerrno>
#include <charconv>
#include <fstream>
#include <vector>

#include "piper/app/scope_csv.h"

namespace piper::studio::scope
{
    struct CsvRows
    {
        Samples const* data;
        std::size_t    first;
        std::size_t    last;
    };

    CsvRows csv_rows(Capture const& capture)
    {
        if (capture.running())
        {
            return { &capture.history(), 0, capture.history().size() };
        }
        Window const shown    = capture.window();
        auto const [from, to] = shown.range();
        return { shown.data, shown.data->lower_bound(from), shown.data->upper_bound(to) };
    }

    std::string csv_blocker(Capture const& capture)
    {
        CsvRows const rows = csv_rows(capture);
        if (rows.first >= rows.last)
        {
            return "No samples to export";
        }
        return {};
    }

    std::string csv_text(std::string const& text)
    {
        if (text.find_first_of(",\"\r\n") == std::string::npos)
        {
            return text;
        }
        std::string quoted = "\"";
        for (char const c : text)
        {
            if (c == '"')
            {
                quoted += '"';
            }
            quoted += c;
        }
        return quoted + '"';
    }

    // Shortest text that reads back as the same double, in any locale.
    void write_number(std::ostream& out, double value)
    {
        std::array<char, 32> text;
        auto const [end, error] = std::to_chars(text.data(), text.data() + text.size(), value);
        out.write(text.data(), end - text.data());
    }

    void write_csv(std::ostream& out, Scope const& scope)
    {
        auto const [data, first, last] = csv_rows(scope.capture);
        out << "time (s)";
        std::vector<std::vector<double> const*> columns;
        for (Channel const& channel : scope.channels)
        {
            int const index = data->channel(channel.signal.id);
            if (channel.on and index >= 0)
            {
                columns.push_back(&data->values[std::size_t(index)]);
                out << ',' << csv_text(channel.signal.label);
            }
        }
        uint64_t ran = 0;
        for (std::size_t row = first; row < last; ++row)
        {
            ran |= data->fired[row];
        }
        std::vector<std::size_t> stages;
        for (std::size_t i = 0; i < std::min(data->stages.size(), max_trigger_stages); ++i)
        {
            if (((ran >> i) & 1u) != 0)
            {
                stages.push_back(i);
                out << ',' << csv_text("stage " + data->stages[i]);
            }
        }
        out << '\n';

        for (std::size_t row = first; row < last; ++row)
        {
            write_number(out, data->time[row]);
            for (std::vector<double> const* column : columns)
            {
                out << ',';
                write_number(out, (*column)[row]);
            }
            for (std::size_t const i : stages)
            {
                out << ',' << ((data->fired[row] >> i) & 1u);
            }
            out << '\n';
        }
    }

    std::error_code save_csv(std::string const& path, Scope const& scope)
    {
        errno = 0;
        std::ofstream out{ path, std::ios::binary };
        if (out.is_open())
        {
            write_csv(out, scope);
            out.close();
        }
        if (out)
        {
            return {};
        }
        if (errno != 0)
        {
            return { errno, std::generic_category() };
        }
        return std::make_error_code(std::errc::io_error);
    }
}
