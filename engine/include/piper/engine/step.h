#ifndef PIPER_ENGINE_STEP_H
#define PIPER_ENGINE_STEP_H

#include <any>
#include <cstddef>
#include <stdint.h>
#include <functional>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include "piper/builtin_types.h"
#include "piper/node.h"
#include "piper/vec.h"

#include "piper/engine/clock.h"
#include "piper/engine/hashed_string.h"

namespace piper::engine
{
    class Engine;
    class Step;

    // The canonical "<T>" suffix used to compose Step type strings
    // ("constant<float>", "low_pass<double>", ...). The tag inside the
    // brackets is piper::data_type_string<T>() -- the same string the
    // node registry puts in AttributeSpec::data_type -- so a Step name
    // cannot drift from its NodeType name. Declare a custom T with
    // PIPER_DECLARE_DATA_TYPE_TAG (piper/builtin_types.h); using an
    // undeclared T here is a compile error.
    template<typename T>
    std::string type_suffix()
    {
        return std::string("<") + piper::data_type_string<T>() + ">";
    }

    struct OutputSlot
    {
        void*    data{nullptr};
        std::any ref_any;     // reference_wrapper<T const>(*data)
    };

    // Throws std::runtime_error if the slot was published with a type
    // other than T. Used before reinterpreting slot.data as T*.
    template<typename T>
    void check_output_type(OutputSlot const& slot, std::string_view name)
    {
        if (std::any_cast<std::reference_wrapper<T const>>(&slot.ref_any) == nullptr)
        {
            throw std::runtime_error("Step::output: type mismatch for '" + std::string(name) + "'");
        }
    }

    // The matcher returns true iff the producer's `ref_any` was
    // published with the same T this declaration expects. It is a
    // function pointer (one per T), instantiated by declare_input<T>.
    // No RTTI required: the std::any_cast pointer-form below uses
    // std::any's manager pointer for identity, not typeid.
    struct InputSlot
    {
        bool (*matches)(std::any const&){nullptr};
        // Optional inputs may be left unwired; the step falls back (it
        // guards reads with has_input). build() only errors on unwired
        // required inputs.
        bool optional{false};
        uint32_t index{0};
    };

    // An input's index in its step's declaration order, returned by
    // Step::declare_input() and only valid in that step. Resolved through
    // the ticking engine's IoBlock.
    template<typename T>
    class InputRef
    {
        friend class Step;
        uint32_t index_{UINT32_MAX};
    };

    // ref_any holds reference_wrapper<T> for host writes or
    // reference_wrapper<T const> for host reads. Engine lookups check its type.
    // data_type is data_type_string<T>(); build() checks it against the
    // attribute's data_type.
    struct ExternalSlot
    {
        char const* data_type{nullptr};
        std::any    ref_any;
    };

    // Hash for maps searched by std::string_view without building a std::string.
    struct TransparentStringHash
    {
        using is_transparent = void;
        std::size_t operator()(std::string_view s) const { return std::hash<std::string_view>{}(s); }
    };

    template<typename V>
    using StringViewMap = std::unordered_map<std::string, V, TransparentStringHash, std::equal_to<>>;

    // Per-step runtime block. Step::io points at this; Engine owns it.
    // unordered_map references stay valid across rehash, so producer
    // outputs reached via the wired ref_any are address-stable.
    struct IoBlock
    {
        std::shared_ptr<Step>                         step;
        StringViewMap<OutputSlot>                     output_slots;
        std::unordered_map<std::string, InputSlot>    input_slots;
        StringViewMap<std::any>                       inputs;     // any: reference_wrapper<T const>
        // Producer storage by InputSlot::index; null while unwired.
        std::vector<void const*>                      input_data;
        // Effective member values for the current mode: the default,
        // replaced by the current mode's overload when there is one.
        StringViewMap<std::string>                    members;
        StringViewMap<std::string>                    member_defaults;
        std::unordered_map<std::string,
            std::unordered_map<std::string, std::string>> member_overloads;  // mode -> member -> value
        // supported_modes views into mode_names; both are set once at build.
        std::vector<std::string>                      mode_names;
        std::vector<HashedString>                     supported_modes;
        // Keyed by attribute name, independently of the external name.
        std::unordered_map<std::string, ExternalSlot> external_inputs;
        std::unordered_map<std::string, ExternalSlot> external_outputs;
        std::vector<uint16_t>                         active_stage_indices;
        // Active profile handle on the owning Engine. Address is
        // stable across set_profile() calls; null until build() wires it.
        HashedString const*                           current_profile{nullptr};
        // This node's mode in the active profile (per-node entry of
        // Profile::per_node) bundled with its FNV-1a hash. Engine
        // rewrites both fields on set_profile; current_mode's
        // string_view points into mode_buf.
        std::string                                   mode_buf;
        HashedString                                  current_mode{};
        bool                                          disabled{false};
        // Owning Engine's tick time; null until build() wires it.
        nanoseconds const*                            now{nullptr};
        // Stage ids (HashedString::id) on which each pin is active; set before declare_io().
        StringViewMap<std::vector<uint64_t>>          pin_stages;
    };

    class Step
    {
    public:
        virtual ~Step();

        virtual void compute(HashedString stage) = 0;

        // Engine::build() binds the step just before calling declare_io();
        // until then (in a constructor) every accessor below throws
        // std::logic_error, except reads through an InputRef: unchecked.
        virtual void declare_io() {}

        // Called after the node's mode changes (never for "disable"), with
        // member() already returning that mode's values. Parse members here.
        // Build calls it once per supported mode to validate the values.
        // A Step shared by several engines keeps the values of the last
        // engine that switched its mode.
        virtual void on_mode_change(HashedString /*new_mode*/) {}

        // Read a wired input. Throws if the input was not wired by a
        // link or if T does not match the producer's published type.
        template<typename T>
        T const& input(std::string_view name) const
        {
            auto it = io().inputs.find(name);
            if (it == io().inputs.end())
            {
                throw std::out_of_range("Step::input: unwired input '" + std::string(name) + "'");
            }
            return std::any_cast<std::reference_wrapper<T const>>(it->second).get();
        }

        // Read a wired input through the handle declare_input() returned,
        // without a lookup by name. Throws if the input is not wired or the
        // handle was not returned by declare_input().
        template<typename T>
        T const& input(InputRef<T> ref) const
        {
            auto const& data = io_->input_data;
            if (ref.index_ >= data.size() or data[ref.index_] == nullptr)
            {
                throw_unwired_input(ref.index_);
            }
            return *static_cast<T const*>(data[ref.index_]);
        }

        template<typename T>
        bool has_input(InputRef<T> ref) const
        {
            auto const& data = io_->input_data;
            return ref.index_ < data.size() and data[ref.index_] != nullptr;
        }

        // True iff a producer is wired to the input pin `name`. Used by
        // steps that expose a member with an optional input override
        // (e.g. dt on sin_wave / low_pass / pid).
        bool has_input(std::string_view name) const
        {
            return io().inputs.contains(name);
        }

        // Timestep from the optional `dt_in` input, or the member when unwired.
        template<typename T>
        double resolve_dt(InputRef<T> dt_in, double dt_member) const
        {
            if (has_input(dt_in))
            {
                return static_cast<double>(input(dt_in));
            }
            return dt_member;
        }

        // Read or write a published output. Throws if the name is not a
        // declared output or if T does not match the published type.
        template<typename T>
        T& output(std::string_view name)
        {
            auto& slot = output_slot(name);
            check_output_type<T>(slot, name);
            return *static_cast<T*>(slot.data);
        }

        template<typename T>
        T const& output(std::string_view name) const
        {
            auto const& slot = output_slot(name);
            check_output_type<T>(slot, name);
            return *static_cast<T const*>(slot.data);
        }

        std::string const& member(std::string_view name) const;

        // Active pipeline profile. Empty when no profile is selected.
        // Equality compares hashes; the returned name is borrowed.
        HashedString current_profile() const;

        // This step's mode in the active profile. Free-form and
        // step-defined ("loose", "passthrough", ...); "disable" is
        // the one reserved value the engine itself acts on (skips
        // compute() entirely, so a step never observes it). `.name`
        // is empty when the active profile has no entry for this
        // node or the selected profile is unknown.
        HashedString current_mode() const;

        // The node's modes, without "disable". Valid after build().
        std::vector<HashedString> const& supported_modes() const;

        // Time on the engine's clock (Engine::set_clock), read once when the
        // current tick (or build()) started: every step sees the same value.
        nanoseconds now() const;

        // True iff pin `name` is active in `stage`: one of its own stages,
        // or the node's stage when the pin has none. Lets a step tell which
        // of its inputs a tick is about, e.g. reset on the stage that
        // carries a new sample. Throws if `name` is not a pin of the node.
        bool pin_active(std::string_view name, HashedString stage) const;

        // Inside declare_io(): declare the C++ type expected by an
        // input pin. Engine checks it against the upstream producer's
        // published type at link wire time via std::any_cast on the
        // producer's ref_any. Handles are indices in declaration order:
        // declare_io() must declare inputs in the same order on every call,
        // or a step shared by several engines reads the wrong pins. Throws
        // if the input is already declared.
        template<typename T>
        InputRef<T> declare_input(std::string_view name, bool optional = false)
        {
            auto matches = [](std::any const& a)
            {
                return std::any_cast<std::reference_wrapper<T const>>(&a) != nullptr;
            };
            InputRef<T> ref;
            ref.index_ = add_input_slot(name, matches, optional);
            return ref;
        }

        // Inside declare_io(): declare a typed output backed by
        // caller-owned storage at &slot. The slot must remain valid for
        // this Step's lifetime; the Engine keeps the Step alive via its IoBlock.
        template<typename T>
        void declare_output(std::string_view name, T& slot)
        {
            OutputSlot s;
            s.data    = static_cast<void*>(&slot);
            s.ref_any = std::any{ std::cref(slot) };
            io().output_slots[std::string(name)] = std::move(s);
        }

        // Inside declare_io(): declare a typed output whose storage is
        // owned by this Step, e.g. for Python steps without a fixed C++
        // output member. T must be default-constructible.
        template<typename T>
        void declare_output(std::string_view name)
        {
            auto& slot = managed_outputs_[std::string(name)];
            slot.template emplace<T>();
            declare_output<T>(name, std::any_cast<T&>(slot));
        }

        // Call from declare_io() to expose storage for host writes.
        // name is the attribute name. slot must remain valid for this Step's lifetime.
        template<typename T>
        void declare_external_input(std::string_view name, T& slot)
        {
            io().external_inputs[std::string(name)] =
                ExternalSlot{ piper::data_type_string<T>(), std::any{ std::ref(slot) } };
        }

        // Call from declare_io() to expose storage for host reads.
        // name is the attribute name. slot must remain valid for this Step's lifetime.
        template<typename T>
        void declare_external_output(std::string_view name, T& slot)
        {
            io().external_outputs[std::string(name)] =
                ExternalSlot{ piper::data_type_string<T>(), std::any{ std::cref(slot) } };
        }

        // Sugar for output<T>(name) = value. Works for both
        // caller-owned and Step-owned outputs. Throws if the name
        // is not a declared output or T does not match.
        template<typename T>
        void set_output(std::string_view name, T const& value)
        {
            output<T>(name) = value;
        }

        // Bind before declare_io() and each compute() so a shared Step
        // uses the ticking engine's wiring. Engines sharing a Step must
        // build and tick sequentially.
        void init(IoBlock& block)
        {
            io_ = &block;
        }

    private:
        IoBlock*                                  io_{nullptr};
        std::unordered_map<std::string, std::any> managed_outputs_;

        IoBlock& io() const
        {
            if (io_ == nullptr)
            {
                throw std::logic_error("Step: not built yet, pins, members, modes and now() are "
                                       "valid from declare_io() on, not in the constructor");
            }
            return *io_;
        }

        uint32_t add_input_slot(std::string_view name, bool (*matches)(std::any const&), bool optional);
        [[noreturn]] void throw_unwired_input(uint32_t index) const;

        OutputSlot&       output_slot(std::string_view name);
        OutputSlot const& output_slot(std::string_view name) const;
    };
}

#endif
