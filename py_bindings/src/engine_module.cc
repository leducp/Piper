#include <cctype>
#include <atomic>
#include <memory>
#include <stdint.h>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <utility>

#include <nanobind/nanobind.h>
#include <nanobind/stl/function.h>
#include <nanobind/stl/string.h>
#include <nanobind/stl/string_view.h>
#include <nanobind/stl/vector.h>
#include <nanobind/trampoline.h>

#include "piper/engine/builtin_steps.h"
#include "piper/engine/clock.h"
#include "piper/engine/diagnostic.h"
#include "piper/engine/engine.h"
#include "piper/engine/registry.h"
#include "piper/engine/hashed_string.h"
#include "piper/engine/step.h"

namespace nb     = nanobind;
namespace eng    = piper::engine;
using namespace nb::literals;

// A Python method fails by raising; what it returns is ignored.
template<>
struct nanobind::detail::type_caster<std::error_code>
{
    NB_TYPE_CASTER(std::error_code, const_name("None"))

    bool from_python(handle, uint32_t, cleanup_list*) noexcept { return true; }
};

// Dispatch virtual calls to Python Step subclasses.
struct PyStep : eng::Step
{
    NB_TRAMPOLINE(eng::Step, 3);

    std::error_code compute(eng::HashedString current) override { NB_OVERRIDE_PURE(compute, current); }
    std::error_code declare_io() override { NB_OVERRIDE(declare_io); }
    std::error_code on_mode_change(eng::HashedString new_mode) override { NB_OVERRIDE(on_mode_change, new_mode); }
};

// IndexError for something missing, RuntimeError for the rest.
void raise_on(std::error_code error, std::string_view what)
{
    if (not error)
    {
        return;
    }
    std::string const message = std::string{ what } + ": " + error.message();
    if (error == std::errc::no_such_file_or_directory)
    {
        throw std::out_of_range(message);
    }
    throw std::runtime_error(message);
}

template<typename T>
T value_or_raise(piper::result<T> const& value, std::string_view what)
{
    raise_on(value.error_or(std::error_code{}), what);
    return *value;
}

// Runs without the GIL; an unknown stage is a ValueError, like an unknown profile.
template<typename Run>
void run_engine(eng::Engine const& engine, Run&& run)
{
    std::error_code error;
    {
        nb::gil_scoped_release rel;
        error = run();
    }
    if (error == eng::EngineError::UnknownStage)
    {
        throw nb::value_error(error.message().c_str());
    }
    if (error == eng::EngineError::NotBuilt)
    {
        throw std::runtime_error(error.message());
    }
    if (error)
    {
        throw std::runtime_error("node " + std::to_string(engine.failed_node()) + ": " + error.message());
    }
}

// Simulated time for Python hosts. The engine shares the value, not a
// Python object: a stored lambda that reaches the engine through module
// globals forms a cycle the garbage collector cannot see.
struct PyManualClock
{
    // Atomic: tick() releases the GIL, so another thread may set the time.
    std::shared_ptr<std::atomic<int64_t>> time{ std::make_shared<std::atomic<int64_t>>(0) };
};

// Python-side name fragment for a scalar T: the canonical pin tag
// without the "_t" ("uint32_t" -> "uint32"). Drives the generated
// method names (engine.input_uint32) and class names (InputUint32).
template<typename T>
std::string py_suffix()
{
    std::string tag = piper::data_type_string<T>();
    if (tag.ends_with("_t"))
    {
        tag.resize(tag.size() - 2);
    }
    return tag;
}

template<typename T>
std::string py_class_suffix()
{
    std::string s = py_suffix<T>();
    s[0] = char(std::toupper(static_cast<unsigned char>(s[0])));
    return s;
}

// nanobind strdup()s every name it is handed, so building them into
// temporaries here is safe.
template<typename T>
void bind_step_accessors(nb::class_<eng::Step, PyStep>& c)
{
    std::string const s = py_suffix<T>();
    c.def(("declare_input_" + s).c_str(),
          [](eng::Step& st, std::string_view name) { raise_on(st.declare_input<T>(name), name); },
          "name"_a)
     .def(("read_input_" + s).c_str(),
          [](eng::Step const& st, std::string_view name) -> T { return value_or_raise(st.input<T>(name), name); },
          "name"_a)
     .def(("read_output_" + s).c_str(),
          [](eng::Step const& st, std::string_view name) -> T { return value_or_raise(st.output<T>(name), name); },
          "name"_a)
     .def(("declare_output_" + s).c_str(),
          [](eng::Step& st, std::string_view name) { raise_on(st.declare_output<T>(name), name); },
          "name"_a)
     .def(("set_output_" + s).c_str(),
          [](eng::Step& st, std::string_view name, T value) {
              raise_on(st.set_output<T>(name, value), name);
          },
          "name"_a, "value"_a);
}

template<typename... Ts>
void bind_step_accessors_for(nb::class_<eng::Step, PyStep>& c, piper::TypeList<Ts...>)
{
    (bind_step_accessors<Ts>(c), ...);
}

// Python wrappers for external I/O pointers. The accessor bindings keep
// the Engine alive, but the next build() invalidates these pointers.
template<typename T>
struct PyExternalInput
{
    T* ptr;
    void set(T value) { *ptr = value; }
    T    get() const  { return *ptr; }
};

template<typename T>
struct PyExternalOutput
{
    T const* ptr;
    T get() const { return *ptr; }
};

template<typename T>
void bind_external_io_classes(nb::module_& m)
{
    std::string const s = py_class_suffix<T>();
    nb::class_<PyExternalInput<T>>(m, ("Input" + s).c_str())
        .def("set", &PyExternalInput<T>::set, "value"_a)
        .def("get", &PyExternalInput<T>::get);

    nb::class_<PyExternalOutput<T>>(m, ("Output" + s).c_str())
        .def("get", &PyExternalOutput<T>::get);
}

template<typename... Ts>
void bind_external_io_classes_for(nb::module_& m, piper::TypeList<Ts...>)
{
    (bind_external_io_classes<Ts>(m), ...);
}

// Return None if the name is missing or the type differs from T.
template<typename T>
nb::object py_engine_input(eng::Engine& self, std::string_view name)
{
    auto const slot = self.input<T>(name);
    if (not slot)
    {
        return nb::none();
    }
    return nb::cast(PyExternalInput<T>{ *slot });
}

template<typename T>
nb::object py_engine_output(eng::Engine const& self, std::string_view name)
{
    auto const slot = self.output<T>(name);
    if (not slot)
    {
        return nb::none();
    }
    return nb::cast(PyExternalOutput<T>{ *slot });
}

template<typename T>
void bind_engine_accessors(nb::class_<eng::Engine>& c)
{
    std::string const s = py_suffix<T>();
    c.def(("input_" + s).c_str(), &py_engine_input<T>, nb::keep_alive<0, 1>(), "name"_a)
     .def(("output_" + s).c_str(), &py_engine_output<T>, nb::keep_alive<0, 1>(), "name"_a);
}

template<typename... Ts>
void bind_engine_accessors_for(nb::class_<eng::Engine>& c, piper::TypeList<Ts...>)
{
    (bind_engine_accessors<Ts>(c), ...);
}

void bind_engine(nb::module_ m)
{
    auto bd_class = nb::class_<eng::BuildDiagnostic>(m, "BuildDiagnostic");
    nb::enum_<eng::BuildDiagnostic::Kind>(bd_class, "Kind")
        .value("UnknownStepFactory",   eng::BuildDiagnostic::Kind::UnknownStepFactory)
        .value("UnresolvedInput",      eng::BuildDiagnostic::Kind::UnresolvedInput)
        .value("TypeMismatchAtLink",   eng::BuildDiagnostic::Kind::TypeMismatchAtLink)
        .value("CycleDetected",        eng::BuildDiagnostic::Kind::CycleDetected)
        .value("UnknownStageOnPin",    eng::BuildDiagnostic::Kind::UnknownStageOnPin)
        .value("NodeNeverScheduled",   eng::BuildDiagnostic::Kind::NodeNeverScheduled)
        .value("StepDeclareIoFailed",  eng::BuildDiagnostic::Kind::StepDeclareIoFailed)
        .value("ExternalIoConflict",   eng::BuildDiagnostic::Kind::ExternalIoConflict)
        .value("ModeChangeFailed",     eng::BuildDiagnostic::Kind::ModeChangeFailed)
        .value("InvalidProfile",       eng::BuildDiagnostic::Kind::InvalidProfile);
    bd_class
        .def(nb::init<>())
        .def_rw("kind",      &eng::BuildDiagnostic::kind)
        .def_rw("message",   &eng::BuildDiagnostic::message)
        .def_rw("node_id",   &eng::BuildDiagnostic::node_id)
        .def_rw("attr_name", &eng::BuildDiagnostic::attr_name)
        .def_rw("link_id",   &eng::BuildDiagnostic::link_id);

    nb::class_<eng::Engine::BuildResult>(m, "BuildResult")
        .def(nb::init<>())
        .def_rw("ok",          &eng::Engine::BuildResult::ok)
        .def_rw("diagnostics", &eng::Engine::BuildResult::diagnostics);

    nb::class_<eng::StepRegistry>(m, "StepRegistry")
        .def(nb::init<>())
        .def("size",  &eng::StepRegistry::size)
        .def("empty", &eng::StepRegistry::empty);

    // Python steps receive a HashedString in compute(); .id can be
    // compared with a precomputed hash from piper.engine.hash_name().
    nb::class_<eng::HashedString>(m, "HashedString")
        .def(nb::init<>())
        .def("__init__",
             [](eng::HashedString* self, std::string_view name) { new (self) eng::HashedString{name}; },
             "name"_a)
        .def_prop_ro("name",
                     [](eng::HashedString const& s) { return std::string{s.name}; })
        .def_ro("id", &eng::HashedString::id)
        .def("__eq__",
             [](eng::HashedString const& a, eng::HashedString const& b) { return a == b; })
        .def("__repr__",
             [](eng::HashedString const& s) {
                 return std::string{"HashedString('"} + std::string{s.name} + "')";
             });

    nb::class_<PyManualClock>(m, "ManualClock")
        .def(nb::init<>())
        .def_prop_rw("time",
                     [](PyManualClock const& c) { return c.time->load(std::memory_order_relaxed); },
                     [](PyManualClock& c, int64_t t) { c.time->store(t, std::memory_order_relaxed); },
                     "Integer nanoseconds.");

    m.def("monotonic_now", [] { return eng::monotonic_now().count(); },
          "Monotonic clock, integer nanoseconds.");
    m.def("since_unix_epoch", [] { return eng::since_unix_epoch().count(); },
          "Wall clock since the Unix epoch, integer nanoseconds.");

    m.def("hash_name",
          [](std::string_view name) { return eng::hash_name(name); },
          "name"_a,
          "Compile-time-stable FNV-1a hash of a stage / profile / mode "
          "name. C++ steps usually compare via the natural form -- "
          "`stage == \"control\"`, `current_mode() == \"loose\"` -- "
          "since the literal hash folds at -O1+; this is the explicit "
          "entry point when the python side needs the same id.");

    // Step + trampoline. Typed read/write helpers are bound as
    // explicit per-type entry points because Step's templates can't
    // cross the language boundary directly.
    auto step_class = nb::class_<eng::Step, PyStep>(m, "Step");
    step_class
        .def(nb::init<>())
        .def("read_member",
             [](eng::Step const& s, std::string_view name) -> std::string {
                 return value_or_raise(s.member(name), name);
             },
             "name"_a)
        .def("on_mode_change",
             [](eng::Step& s, eng::HashedString mode) { raise_on(s.on_mode_change(mode), "on_mode_change"); },
             "new_mode"_a)
        .def("now", [](eng::Step const& s) { return value_or_raise(s.now(), "now").count(); },
             "Tick time in integer nanoseconds on the engine's clock.")
        .def("pin_active",
             [](eng::Step const& s, std::string_view name, eng::HashedString stage)
             {
                 return value_or_raise(s.pin_active(name, stage), name);
             },
             "name"_a, "stage"_a,
             "True if the pin is active on the given stage.")
        .def("current_mode",
             [](eng::Step const& s) { return std::string{ value_or_raise(s.current_mode(), "current_mode").name }; })
        .def("supported_modes",
             [](eng::Step const& s)
             {
                 std::vector<std::string> names;
                 for (auto const& mode : value_or_raise(s.supported_modes(), "supported_modes"))
                 {
                     names.emplace_back(mode.name);
                 }
                 return names;
             });
    // Step owns output storage so Python steps can publish values
    // without exposing C++ slots.
    bind_step_accessors_for(step_class, piper::BuiltinScalars{});
    // Pre-width spellings, kept so existing Python steps keep working.
    step_class
        .def("declare_input_int",
             [](eng::Step& s, std::string_view name) { raise_on(s.declare_input<int32_t>(name), name); },
             "name"_a)
        .def("read_input_int",
             [](eng::Step const& s, std::string_view name) -> int32_t
             {
                 return value_or_raise(s.input<int32_t>(name), name);
             },
             "name"_a)
        .def("read_output_int",
             [](eng::Step const& s, std::string_view name) -> int32_t
             {
                 return value_or_raise(s.output<int32_t>(name), name);
             },
             "name"_a)
        .def("declare_output_int",
             [](eng::Step& s, std::string_view name) { raise_on(s.declare_output<int32_t>(name), name); },
             "name"_a)
        .def("set_output_int",
             [](eng::Step& s, std::string_view name, int32_t value) {
                 raise_on(s.set_output<int32_t>(name, value), name);
             },
             "name"_a, "value"_a);

    bind_external_io_classes_for(m, piper::BuiltinScalars{});
    m.attr("InputInt")  = m.attr("InputInt32");
    m.attr("OutputInt") = m.attr("OutputInt32");

    // Engine
    auto engine_class = nb::class_<eng::Engine>(m, "Engine");
    engine_class
        .def(nb::init<>())
        .def_prop_rw("name",
                     [](eng::Engine const& self) { return self.name(); },
                     [](eng::Engine& self, std::string name) {
                         self.set_name(std::move(name));
                     })
        .def("build", &eng::Engine::build, "graph"_a, "step_registry"_a)
        .def("set_clock",
             [](eng::Engine& self, PyManualClock const& clock) {
                 self.set_clock([time = clock.time] {
                     return eng::nanoseconds{ time->load(std::memory_order_relaxed) };
                 });
             },
             "clock"_a, "Read Step.now() from a ManualClock the host advances.")
        .def("set_clock",
             [](eng::Engine& self, std::function<int64_t()> clock) {
                 self.set_clock([clock = std::move(clock)] { return eng::nanoseconds{ clock() }; });
             },
             "clock"_a,
             "Install the source of Step.now(), a callable returning integer "
             "nanoseconds. The engine keeps a reference: a callable that reaches "
             "the engine is never collected, use a ManualClock for simulated time.")
        .def("now", [](eng::Engine const& self) { return self.now().count(); },
             "Time of the latest build or tick, in integer nanoseconds.")
        .def("set_profile",
             [](eng::Engine& self, std::string_view name) {
                 if (auto ec = self.set_profile(name))
                 {
                     throw nb::value_error(ec.message().c_str());
                 }
             },
             "name"_a, "Switch the active profile; raises ValueError if unknown.")
        .def("current_profile",
             [](eng::Engine const& self) { return std::string{ self.current_profile().name }; })
        .def("tick",
             [](eng::Engine& self, std::string_view stage) {
                 eng::HashedString const s{stage};   // hashes once per call
                 run_engine(self, [&] { return self.tick(s); });
             },
             "stage"_a, "Raises ValueError for an unknown stage, RuntimeError when a step fails.")
        .def("play",
             [](eng::Engine& self) { run_engine(self, [&] { return self.play(); }); })
        .def("step_for",
             [](eng::Engine& self, piper::NodeId id) -> eng::Step* {
                 return self.step_for(id);
             },
             nb::rv_policy::reference_internal,
             "node_id"_a)
        .def("stages",
             [](eng::Engine const& self) {
                 std::vector<std::string> out;
                 out.reserve(self.stages().size());
                 for (auto const& s : self.stages())
                 {
                     out.emplace_back(s.name);
                 }
                 return out;
             });

    // input_float / input_uint32 / ... one pair per scalar width.
    bind_engine_accessors_for(engine_class, piper::BuiltinScalars{});
    // Pre-width spellings, kept so existing host code keeps working.
    engine_class
        .def("input_int",  &py_engine_input<int32_t>,  nb::keep_alive<0, 1>(), "name"_a)
        .def("output_int", &py_engine_output<int32_t>, nb::keep_alive<0, 1>(), "name"_a);

    m.def("register_builtin_steps", &eng::register_builtin_steps,
          "step_registry"_a,
          "Register the bundled Step factories into the given StepRegistry.");

    // Register a Python class as a Step factory. Each call to the
    // factory constructs a fresh Python instance; the resulting C++
    // Step is held by a shared_ptr whose deleter releases the Python
    // reference (which destroys the C++ side).
    m.def("register_step_type_py",
          [](eng::StepRegistry& sr, std::string type_name, nb::object py_class) {
              sr.add(std::move(type_name),
                     [py_class]() -> std::shared_ptr<eng::Step> {
                         nb::gil_scoped_acquire gil;
                         nb::object instance = py_class();
                         eng::Step* raw = nb::cast<eng::Step*>(instance);
                         // Holder keeps the Python ref alive; its
                         // deleter must acquire the GIL because the
                         // engine drops shared_ptrs from C++ paths
                         // that may not hold it.
                         auto holder = std::shared_ptr<nb::object>(
                             new nb::object(std::move(instance)),
                             [](nb::object* p) {
                                 nb::gil_scoped_acquire gil;
                                 delete p;
                             });
                         return std::shared_ptr<eng::Step>(holder, raw);
                     });
          },
          "step_registry"_a, "type_name"_a, "py_class"_a,
          "Register a Python Step subclass under the given type name. "
          "Each engine build that references this type instantiates a "
          "fresh Python instance.");
}
