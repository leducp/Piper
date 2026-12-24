#ifndef PIPER_ENGINE_STEP_H
#define PIPER_ENGINE_STEP_H

#include <any>
#include <cstddef>
#include <stdint.h>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include "piper/builtin_types.h"
#include "piper/node.h"
#include "piper/vec.h"

#include "piper/engine/clock.h"
#include "piper/engine/errors.h"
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

    // The matcher returns true iff the producer's `ref_any` was
    // published with the same T this declaration expects. It is a
    // function pointer (one per T), instantiated by declare_input<T>.
    // No RTTI required: the std::any_cast pointer-form below uses
    // std::any's manager pointer for identity, not typeid.
    struct InputSlot
    {
        bool (*matches)(std::any const&){nullptr};
        // Optional inputs may be left unwired; the step then gets
        // EngineError::UnwiredInput and falls back. build() only errors on
        // unwired required inputs.
        bool optional{false};
        uint32_t index{0};
    };

    // An input's index in its step's declaration order, set by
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
        piper::NodeId                                 node{piper::invalid_node_id};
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
        // First member refused by Step::invalid_member() in the current mode change.
        std::string                                   invalid_member;
        // Stage ids (HashedString::id) on which each pin is active; set before declare_io().
        StringViewMap<std::vector<uint64_t>>          pin_stages;
    };

    class Step
    {
    public:
        virtual ~Step();

        // An error stops the tick at this step; the host gets it from
        // Engine::tick() or play().
        virtual std::error_code compute(HashedString stage) = 0;

        // Engine::build() binds the step just before calling declare_io();
        // until then (in a constructor), and once the engine it is bound to is
        // rebuilt or destroyed, every accessor below fails with
        // EngineError::NotBuilt, except reads through an InputRef: unchecked.
        // An error fails the build.
        virtual std::error_code declare_io() { return {}; }

        // Called after the node's mode changes (never for "disable"), with
        // member() already returning that mode's values. Parse members here.
        // Build calls it once per supported mode, then with an empty mode and
        // the default values, to validate them.
        // A Step shared by several engines keeps the values of the last
        // engine that switched its mode.
        virtual std::error_code on_mode_change(HashedString /*new_mode*/) { return {}; }

        // Read a wired input: UnwiredInput when no link feeds it, WrongType
        // when T is not the producer's published type.
        template<typename T>
        result<std::reference_wrapper<T const>> input(std::string_view name) const
        {
            if (io_ == nullptr)
            {
                return std::unexpected(EngineError::NotBuilt);
            }
            auto const it = io_->inputs.find(name);
            if (it == io_->inputs.end())
            {
                return std::unexpected(EngineError::UnwiredInput);
            }
            auto const* ref = std::any_cast<std::reference_wrapper<T const>>(&it->second);
            if (ref == nullptr)
            {
                return std::unexpected(EngineError::WrongType);
            }
            return *ref;
        }

        // Read a wired input through the handle declare_input() set, without a
        // lookup by name. build() refuses a graph that leaves a required input
        // of a scheduled step unwired, so compute() can dereference it unchecked.
        template<typename T>
        result<std::reference_wrapper<T const>> input(InputRef<T> ref) const
        {
            auto const& data = io_->input_data;
            if (ref.index_ >= data.size() or data[ref.index_] == nullptr)
            {
                return std::unexpected(EngineError::UnwiredInput);
            }
            return *static_cast<T const*>(data[ref.index_]);
        }

        // Timestep from the optional `dt_in` input, or the member when unwired.
        template<typename T>
        double resolve_dt(InputRef<T> dt_in, double dt_member) const
        {
            if (auto const dt = input(dt_in))
            {
                return static_cast<double>(dt->get());
            }
            return dt_member;
        }

        // Read or write a published output: UnknownPin when it is not a
        // declared output, WrongType when T is not the published type.
        template<typename T>
        result<std::reference_wrapper<T>> output(std::string_view name)
        {
            return output_data<T>(name).transform([](T* data) { return std::ref(*data); });
        }

        template<typename T>
        result<std::reference_wrapper<T const>> output(std::string_view name) const
        {
            return output_data<T>(name).transform([](T* data) { return std::cref(*data); });
        }

        result<std::reference_wrapper<std::string const>> member(std::string_view name) const;

        // InvalidMember, naming the member in the build diagnostic. Return it
        // from on_mode_change() for a value the step does not accept.
        std::error_code invalid_member(std::string_view name) const;

        // Active pipeline profile. Empty until build() applies the default one.
        // Equality compares hashes; the returned name is borrowed.
        result<HashedString> current_profile() const;

        // This step's mode in the active profile. Free-form and
        // step-defined ("loose", "passthrough", ...); "disable" is
        // the one reserved value the engine itself acts on (skips
        // compute() entirely, so a step never observes it). `.name`
        // is empty in declare_io() and while build() checks the
        // default member values.
        result<HashedString> current_mode() const;

        // The node's modes, without "disable".
        result<std::span<HashedString const>> supported_modes() const;

        // Time on the engine's clock (Engine::set_clock), read once when the
        // current tick (or build()) started: every step sees the same value.
        result<nanoseconds> now() const;

        // Whether pin `name` is active in `stage`: one of its own stages,
        // or the node's stage when the pin has none. Lets a step tell which
        // of its inputs a tick is about, e.g. reset on the stage that
        // carries a new sample.
        result<bool> pin_active(std::string_view name, HashedString stage) const;

        // Inside declare_io(): declare the C++ type expected by an
        // input pin. Engine checks it against the upstream producer's
        // published type at link wire time via std::any_cast on the
        // producer's ref_any. An input declared twice is DuplicateInput.
        template<typename T>
        std::error_code declare_input(std::string_view name, bool optional = false)
        {
            InputRef<T> unused;
            return declare_input(name, unused, optional);
        }

        // The same, and sets the handle to read it with. Handles are indices
        // in declaration order: declare_io() must declare inputs in the same
        // order on every call, or a step shared by several engines reads the
        // wrong pins.
        template<typename T>
        std::error_code declare_input(std::string_view name, InputRef<T>& ref, bool optional = false)
        {
            auto matches = [](std::any const& a)
            {
                return std::any_cast<std::reference_wrapper<T const>>(&a) != nullptr;
            };
            result<uint32_t> const index = add_input_slot(name, matches, optional);
            if (not index)
            {
                return index.error();
            }
            ref.index_ = *index;
            return {};
        }

        // Inside declare_io(): declare a typed output backed by
        // caller-owned storage at &slot. The slot must remain valid for
        // this Step's lifetime; the Engine keeps the Step alive via its IoBlock.
        template<typename T>
        std::error_code declare_output(std::string_view name, T& slot)
        {
            if (io_ == nullptr)
            {
                return EngineError::NotBuilt;
            }
            OutputSlot s;
            s.data    = static_cast<void*>(&slot);
            s.ref_any = std::any{ std::cref(slot) };
            io_->output_slots[std::string(name)] = std::move(s);
            return {};
        }

        // Inside declare_io(): declare a typed output whose storage is
        // owned by this Step, e.g. for Python steps without a fixed C++
        // output member. T must be default-constructible.
        template<typename T>
        std::error_code declare_output(std::string_view name)
        {
            auto& slot = managed_outputs_[std::string(name)];
            return declare_output<T>(name, slot.template emplace<T>());
        }

        // Call from declare_io() to expose storage for host writes.
        // name is the attribute name. slot must remain valid for this Step's lifetime.
        template<typename T>
        std::error_code declare_external_input(std::string_view name, T& slot)
        {
            if (io_ == nullptr)
            {
                return EngineError::NotBuilt;
            }
            io_->external_inputs[std::string(name)] =
                ExternalSlot{ piper::data_type_string<T>(), std::any{ std::ref(slot) } };
            return {};
        }

        // Call from declare_io() to expose storage for host reads.
        // name is the attribute name. slot must remain valid for this Step's lifetime.
        template<typename T>
        std::error_code declare_external_output(std::string_view name, T& slot)
        {
            if (io_ == nullptr)
            {
                return EngineError::NotBuilt;
            }
            io_->external_outputs[std::string(name)] =
                ExternalSlot{ piper::data_type_string<T>(), std::any{ std::cref(slot) } };
            return {};
        }

        // Writes `value` to output<T>(name). Works for both caller-owned and
        // Step-owned outputs.
        template<typename T>
        std::error_code set_output(std::string_view name, T const& value)
        {
            auto const slot = output<T>(name);
            if (not slot)
            {
                return slot.error();
            }
            slot->get() = value;
            return {};
        }

        // Bind before declare_io() and each compute() so a shared Step
        // uses the ticking engine's wiring. Engines sharing a Step must
        // build and tick sequentially.
        void init(IoBlock& block)
        {
            io_ = &block;
        }

        // Does nothing when the step is bound to another block since.
        void release(IoBlock const& block)
        {
            if (io_ == &block)
            {
                io_ = nullptr;
            }
        }

    private:
        IoBlock*                                  io_{nullptr};
        std::unordered_map<std::string, std::any> managed_outputs_;

        result<uint32_t> add_input_slot(std::string_view name, bool (*matches)(std::any const&), bool optional);

        template<typename T>
        result<T*> output_data(std::string_view name) const
        {
            if (io_ == nullptr)
            {
                return std::unexpected(EngineError::NotBuilt);
            }
            auto const it = io_->output_slots.find(name);
            if (it == io_->output_slots.end())
            {
                return std::unexpected(EngineError::UnknownPin);
            }
            if (std::any_cast<std::reference_wrapper<T const>>(&it->second.ref_any) == nullptr)
            {
                return std::unexpected(EngineError::WrongType);
            }
            return static_cast<T*>(it->second.data);
        }
    };
}

#endif
