"""Tests for piper.engine bindings.

Run with: python -m unittest py_bindings.tests.test_engine
"""

import unittest

import piper
import piper.engine as eng


def _make_stage(name: str) -> "piper.Stage":
    s = piper.Stage()
    s.name = name
    return s


def _build_constant_to_probe(value: float):
    """Single-stage chain: constant<float> -> probe<float>."""
    nr = piper.NodeRegistry()
    piper.register_builtin_nodes(nr)

    g = piper.Graph()
    g.add_stage(_make_stage("control"))

    cf = nr.find("constant<float>")
    pr = nr.find("external_output<float>")
    src_id   = g.add_node(cf, "src",   "control", piper.Point(0, 0))
    probe_id = g.add_node(pr, "probe", "control", piper.Point(1, 0))
    g.set_attr_value(src_id, "value", str(value))
    g.add_link(piper.PinRef(src_id, "out"),
               piper.PinRef(probe_id, "in"),
               "float")
    return g, probe_id


class TestEngineDriveOnly(unittest.TestCase):
    def test_build_and_tick_constant_to_probe(self):
        g, probe_id = _build_constant_to_probe(3.5)

        sr = eng.StepRegistry()
        eng.register_builtin_steps(sr)

        e = eng.Engine()
        result = e.build(g, sr)
        self.assertTrue(result.ok, msg=[d.message for d in result.diagnostics])

        e.tick("control")

        probe = e.step_for(probe_id)
        self.assertIsNotNone(probe)
        self.assertAlmostEqual(probe.read_input_float("in"), 3.5, places=5)

    def test_play_iterates_all_stages(self):
        g, probe_id = _build_constant_to_probe(1.25)
        sr = eng.StepRegistry()
        eng.register_builtin_steps(sr)
        e = eng.Engine()
        self.assertTrue(e.build(g, sr).ok)

        for _ in range(10):
            e.play()

        probe = e.step_for(probe_id)
        self.assertAlmostEqual(probe.read_input_float("in"), 1.25, places=5)
        self.assertEqual(e.stages(), ["control"])

    def test_tick_and_play_raise_on_an_error(self):
        g, _ = _build_constant_to_probe(1.0)
        sr = eng.StepRegistry()
        eng.register_builtin_steps(sr)
        e = eng.Engine()
        for run in (e.play, lambda: e.tick("control")):
            with self.assertRaisesRegex(RuntimeError, "not built yet"):
                run()
        self.assertTrue(e.build(g, sr).ok)
        with self.assertRaises(ValueError):
            e.tick("no_such_stage")
        e.tick("control")

    def test_unknown_factory_emits_diagnostic(self):
        g, _ = _build_constant_to_probe(0.0)
        sr = eng.StepRegistry()  # intentionally empty -- no factories
        e = eng.Engine()
        result = e.build(g, sr)
        self.assertFalse(result.ok)
        kinds = {d.kind for d in result.diagnostics}
        self.assertIn(eng.BuildDiagnostic.Kind.UnknownStepFactory, kinds)


class TestPythonAuthoredStep(unittest.TestCase):
    def test_python_step_runs(self):
        # A doubler implemented entirely in Python.
        class Doubler(eng.Step):
            def declare_io(self):
                self.declare_input_float("in")

            def compute(self, _stage):
                # The doubler doesn't publish an output here; this test
                # only verifies that compute() is called and can read
                # its input. A more elaborate output path is exercised
                # below.
                self.observed = self.read_input_float("in")

        # Build: constant<float>(2.0) -> doubler.
        nr = piper.NodeRegistry()
        piper.register_builtin_nodes(nr)
        # Author metadata for the doubler so the editor side accepts it.
        doubler_meta = piper.NodeType()
        doubler_meta.type     = "py_doubler"
        doubler_meta.attributes = [
            _attr("in", "float", piper.AttributeSpec.Role.Input),
        ]
        nr.add(doubler_meta)

        g = piper.Graph()
        g.add_stage(_make_stage("control"))
        cf = nr.find("constant<float>")
        src_id     = g.add_node(cf,           "src",     "control", piper.Point(0, 0))
        doubler_id = g.add_node(doubler_meta, "doubler", "control", piper.Point(1, 0))
        g.set_attr_value(src_id, "value", "2.0")
        g.add_link(piper.PinRef(src_id, "out"),
                   piper.PinRef(doubler_id, "in"),
                   "float")

        sr = eng.StepRegistry()
        eng.register_builtin_steps(sr)
        eng.register_step_type_py(sr, "py_doubler", Doubler)

        e = eng.Engine()
        result = e.build(g, sr)
        self.assertTrue(result.ok, msg=[d.message for d in result.diagnostics])

        e.tick("control")

        step = e.step_for(doubler_id)
        self.assertIsNotNone(step)
        # The Doubler stored the observed input on the Python instance.
        self.assertAlmostEqual(step.observed, 2.0, places=5)


    def test_python_step_publishes_output_to_downstream(self):
        # Python-authored counter feeds a C++ probe.
        class Counter(eng.Step):
            def declare_io(self):
                self.declare_output_int32("out")
                self.value = 0

            def compute(self, _stage):
                self.value += 1
                self.set_output_int32("out", self.value)

        nr = piper.NodeRegistry()
        piper.register_builtin_nodes(nr)
        counter_meta = piper.NodeType()
        counter_meta.type = "py_counter"
        counter_meta.attributes = [
            _attr("out", "int32_t", piper.AttributeSpec.Role.Output),
        ]
        nr.add(counter_meta)

        g = piper.Graph()
        g.add_stage(_make_stage("control"))
        ctr_id   = g.add_node(counter_meta,
                              "ctr",   "control", piper.Point(0, 0))
        probe_id = g.add_node(nr.find("external_output<int32_t>"),
                              "probe", "control", piper.Point(1, 0))
        g.add_link(piper.PinRef(ctr_id, "out"),
                   piper.PinRef(probe_id, "in"),
                   "int")

        sr = eng.StepRegistry()
        eng.register_builtin_steps(sr)
        eng.register_step_type_py(sr, "py_counter", Counter)

        e = eng.Engine()
        result = e.build(g, sr)
        self.assertTrue(result.ok, msg=[d.message for d in result.diagnostics])

        for _ in range(5):
            e.tick("control")

        probe = e.step_for(probe_id)
        self.assertEqual(probe.read_input_int32("in"), 5)


    def test_python_step_raising_reaches_the_host(self):
        class Failing(eng.Step):
            def declare_io(self):
                pass

            def compute(self, _stage):
                raise KeyError("lost")

        meta = piper.NodeType()
        meta.type = "py_failing"
        g = piper.Graph()
        g.add_stage(_make_stage("control"))
        g.add_node(meta, "f", "control", piper.Point(0, 0))
        sr = eng.StepRegistry()
        eng.register_step_type_py(sr, "py_failing", Failing)
        e = eng.Engine()
        self.assertTrue(e.build(g, sr).ok)
        with self.assertRaises(KeyError):
            e.tick("control")


class TestExternalIO(unittest.TestCase):
    def test_set_input_flows_to_output(self):
        # Mimics the HAL scenario: external_input -> low_pass -> external_output.
        nr = piper.NodeRegistry()
        piper.register_builtin_nodes(nr)

        g = piper.Graph()
        g.add_stage(_make_stage("control"))

        in_t  = nr.find("external_input<float>")
        out_t = nr.find("external_output<float>")
        lp_t  = nr.find("low_pass<float>")

        in_id  = g.add_node(in_t,  "ipc_in",  "control", piper.Point(0, 0))
        lp_id  = g.add_node(lp_t,  "filter",  "control", piper.Point(1, 0))
        out_id = g.add_node(out_t, "ipc_out", "control", piper.Point(2, 0))

        g.set_attr_value(in_id,  "value",  "target")
        g.set_attr_value(lp_id,  "cutoff", "100.0")
        g.set_attr_value(out_id, "value",  "measured")
        g.add_link(piper.PinRef(in_id,  "out"), piper.PinRef(lp_id,  "in"), "float")
        g.add_link(piper.PinRef(lp_id,  "out"), piper.PinRef(out_id, "in"), "float")

        sr = eng.StepRegistry()
        eng.register_builtin_steps(sr)

        e = eng.Engine()
        result = e.build(g, sr)
        self.assertTrue(result.ok, msg=[d.message for d in result.diagnostics])

        # Resolve handles ONCE -- HAL hot path uses the cached pointers.
        target = e.input_float("target")
        meas   = e.output_float("measured")
        self.assertIsNotNone(target)
        self.assertIsNotNone(meas)

        target.set(0.75)
        for _ in range(1000):
            e.play()
        self.assertAlmostEqual(meas.get(), 0.75, places=3)

    def test_unknown_name_returns_none(self):
        nr = piper.NodeRegistry()
        piper.register_builtin_nodes(nr)
        g = piper.Graph()
        g.add_stage(_make_stage("control"))
        in_id = g.add_node(nr.find("external_input<float>"),
                           "anon", "control", piper.Point(0, 0))
        g.set_attr_value(in_id, "value", "valid")

        sr = eng.StepRegistry()
        eng.register_builtin_steps(sr)
        e = eng.Engine()
        self.assertTrue(e.build(g, sr).ok)

        self.assertIsNone(e.input_float("does_not_exist"))
        self.assertIsNotNone(e.input_float("valid"))
        # Wrong type also returns None.
        self.assertIsNone(e.input_int32("valid"))


    def test_duplicate_input_name_reports_external_io_conflict(self):
        nr = piper.NodeRegistry()
        piper.register_builtin_nodes(nr)
        g = piper.Graph()
        g.add_stage(_make_stage("control"))
        for i, name in enumerate(("a", "b")):
            node = g.add_node(nr.find("external_input<float>"),
                              name, "control", piper.Point(0, i))
            g.set_attr_value(node, "value", "same")

        sr = eng.StepRegistry()
        eng.register_builtin_steps(sr)
        result = eng.Engine().build(g, sr)
        self.assertFalse(result.ok)
        kinds = {d.kind for d in result.diagnostics}
        self.assertIn(eng.BuildDiagnostic.Kind.ExternalIoConflict, kinds)

    def test_unnamed_input_builds_and_is_not_exported(self):
        nr = piper.NodeRegistry()
        piper.register_builtin_nodes(nr)
        g = piper.Graph()
        g.add_stage(_make_stage("control"))
        g.add_node(nr.find("external_input<float>"),
                   "anon", "control", piper.Point(0, 0))

        sr = eng.StepRegistry()
        eng.register_builtin_steps(sr)
        e = eng.Engine()
        self.assertTrue(e.build(g, sr).ok)
        self.assertIsNone(e.input_float(""))


class TestProfiles(unittest.TestCase):
    def test_set_profile(self):
        g, _ = _build_constant_to_probe(1.0)
        sr = eng.StepRegistry()
        eng.register_builtin_steps(sr)
        e = eng.Engine()
        with self.assertRaisesRegex(RuntimeError, "not built"):
            e.set_profile("default")
        self.assertTrue(e.build(g, sr).ok)
        self.assertEqual(e.current_profile(), "default")
        e.set_profile("default")
        with self.assertRaises(ValueError):
            e.set_profile("no_such_profile")
        self.assertEqual(e.current_profile(), "default")


class TestClock(unittest.TestCase):
    def test_python_step_reads_manual_clock(self):
        class TimeRecorder(eng.Step):
            def declare_io(self):
                self.seen = []

            def compute(self, _stage):
                self.seen.append(self.now())

        meta = piper.NodeType()
        meta.type = "py_time_recorder"
        g = piper.Graph()
        g.add_stage(_make_stage("control"))
        rec_id = g.add_node(meta, "rec", "control", piper.Point(0, 0))

        sr = eng.StepRegistry()
        eng.register_step_type_py(sr, "py_time_recorder", TimeRecorder)

        e = eng.Engine()
        clock = eng.ManualClock()
        e.set_clock(clock)
        self.assertTrue(e.build(g, sr).ok)

        clock.time = 1_500_000_001
        e.tick("control")
        clock.time = 2_000_000_000
        e.play()
        # Beyond double precision and negative: the time must stay an exact integer.
        clock.time = 2**53 + 1
        e.play()
        clock.time = -5
        e.play()
        self.assertEqual(e.now(), -5)
        self.assertEqual(e.step_for(rec_id).seen,
                         [1_500_000_001, 2_000_000_000, 2**53 + 1, -5])

    def test_callable_clock(self):
        g, _ = _build_constant_to_probe(1.0)
        sr = eng.StepRegistry()
        eng.register_builtin_steps(sr)
        e = eng.Engine()
        e.set_clock(lambda: 2**53 + 1)
        self.assertTrue(e.build(g, sr).ok)
        e.play()
        self.assertEqual(e.now(), 2**53 + 1)

    def test_clock_functions(self):
        self.assertGreater(eng.monotonic_now(), 0)
        self.assertGreater(eng.since_unix_epoch(), 1_700_000_000 * 10**9)


class TestPinStages(unittest.TestCase):
    def test_python_step_sees_pin_stages(self):
        class Recorder(eng.Step):
            def declare_io(self):
                self.declare_input_double("in")
                self.declare_output_double("out")
                self.seen = []

            def compute(self, stage):
                self.seen.append((stage.name, self.now(),
                                  self.pin_active("in", stage),
                                  self.pin_active("out", stage)))

        nr = piper.NodeRegistry()
        piper.register_builtin_nodes(nr)
        meta = piper.NodeType()
        meta.type = "py_recorder"
        meta.attributes = [
            _attr("in",  "double", piper.AttributeSpec.Role.Input),
            _attr("out", "double", piper.AttributeSpec.Role.Output),
        ]
        nr.add(meta)

        g = piper.Graph()
        g.add_stage(_make_stage("sample"))
        g.add_stage(_make_stage("control"))
        src_id = g.add_node(nr.find("constant<double>"), "src", "sample", piper.Point(0, 0))
        rec_id = g.add_node(meta, "rec", "control", piper.Point(1, 0))
        g.set_attr_stages(rec_id, "in", ["sample"])
        g.add_link(piper.PinRef(src_id, "out"), piper.PinRef(rec_id, "in"), "double")

        sr = eng.StepRegistry()
        eng.register_builtin_steps(sr)
        eng.register_step_type_py(sr, "py_recorder", Recorder)

        e = eng.Engine()
        clock = eng.ManualClock()
        e.set_clock(clock)
        self.assertTrue(e.build(g, sr).ok)

        clock.time = 1_000
        e.tick("sample")
        clock.time = 2_000
        e.tick("control")
        self.assertEqual(e.step_for(rec_id).seen,
                         [("sample", 1_000, True, False), ("control", 2_000, False, True)])


class TestUnbuiltStep(unittest.TestCase):
    def test_accessors_raise_before_build(self):
        class EarlyClock(eng.Step):
            def __init__(self):
                super().__init__()
                self.now()

        with self.assertRaisesRegex(RuntimeError, "not built yet"):
            EarlyClock()

        class Idle(eng.Step):
            pass

        step = Idle()
        for call in (step.now,
                     lambda: step.pin_active("in", eng.HashedString("control")),
                     lambda: step.read_member("gain"),
                     lambda: step.read_input_double("in"),
                     lambda: step.set_output_double("out", 1.0),
                     lambda: step.declare_input_double("in"),
                     step.current_mode,
                     step.supported_modes):
            with self.assertRaisesRegex(RuntimeError, "not built yet"):
                call()


def _attr(name, dtype, role, default=""):
    a = piper.AttributeSpec()
    a.name          = name
    a.data_type     = dtype
    a.role          = role
    a.default_value = default
    return a


if __name__ == "__main__":
    unittest.main()
