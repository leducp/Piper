"""Python objects kept past the engine, graph or build they come from."""

import gc
import threading
import unittest

import piper
import piper.engine as eng

Role = piper.AttributeSpec.Role


def make_graph():
    stage = piper.Stage()
    stage.name = "control"
    g = piper.Graph()
    g.add_stage(stage)
    return g


def make_type(name, *pins, modes=()):
    nt = piper.NodeType()
    nt.type = name
    attributes = []
    for pin, role in pins:
        a = piper.AttributeSpec()
        a.name, a.data_type, a.role = pin, "float", role
        attributes.append(a)
    nt.attributes = attributes
    nt.modes = list(modes)
    return nt


class LifetimeTest(unittest.TestCase):
    def setUp(self):
        self.nodes = piper.NodeRegistry()
        piper.register_builtin_nodes(self.nodes)
        self.steps = eng.StepRegistry()
        eng.register_builtin_steps(self.steps)
        self.graph = make_graph()
        self.engine = eng.Engine()

    def tearDown(self):
        # The collector does not see the steps an engine or a registry holds.
        self.engine = self.steps = None

    def add(self, node_type, **values):
        if isinstance(node_type, str):
            node_type = self.nodes.find(node_type)
        node = self.graph.add_node(node_type, "n", "control", piper.Point(0, 0))
        for name, value in values.items():
            self.assertTrue(self.graph.set_attr_value(node, name, value))
        return node

    def build(self):
        result = self.engine.build(self.graph, self.steps)
        self.assertTrue(result.ok, msg=[d.message for d in result.diagnostics])


class Source(eng.Step):
    def declare_io(self):
        self.declare_output_float("out")

    def compute(self, stage):
        self.set_output_float("out", 1.0)


class TestStepLifetime(LifetimeTest):
    def assert_unbound(self, step):
        for call in (step.now, step.current_mode, step.supported_modes,
                     lambda: step.read_output_float("out"),
                     lambda: step.set_output_float("out", 1.0),
                     lambda: step.read_member("value"),
                     lambda: step.pin_active("out", eng.HashedString("control"))):
            with self.assertRaisesRegex(RuntimeError, "rebuilt"):
                call()

    def test_step_outlives_its_build_and_its_engine(self):
        eng.register_step_type_py(self.steps, "source", Source)
        ids = [self.add("constant<float>", value="4"),
               self.add(make_type("source", ("out", Role.Output)))]
        self.build()
        self.engine.play()
        old = [self.engine.step_for(i) for i in ids]
        self.assertEqual([s.read_output_float("out") for s in old], [4.0, 1.0])

        self.build()
        for step in old:
            self.assert_unbound(step)
        last = [self.engine.step_for(i) for i in ids]
        self.assertEqual(last[0].read_output_float("out"), 4.0)

        self.engine = None
        gc.collect()
        for step in last:
            self.assert_unbound(step)

    def test_step_shared_by_two_engines(self):
        shared = Source()
        eng.register_step_type_py(self.steps, "source", lambda: shared)
        node = self.add(make_type("source", ("out", Role.Output)))
        self.build()
        other = eng.Engine()
        self.assertTrue(other.build(self.graph, self.steps).ok)
        del other
        self.assert_unbound(shared)
        self.engine.play()
        self.assertEqual(self.engine.step_for(node).read_output_float("out"), 1.0)

    def test_finalizer_reaching_the_engine_during_a_rebuild(self):
        test = self
        seen = []

        class Finalized(Source):
            def __del__(self):
                engine = test.engine
                if engine is None:
                    return
                seen.append([engine.step_for(i) for i in range(1, 60)])
                for call in (engine.play, lambda: engine.build(test.graph, test.steps)):
                    try:
                        call()
                    except RuntimeError as error:
                        seen.append(str(error))
                    else:
                        seen.append(None)

        eng.register_step_type_py(self.steps, "finalized", Finalized)
        kind = make_type("finalized", ("out", Role.Output))
        for _ in range(20):
            self.add("constant<float>")
            self.add(kind)
        self.build()
        self.build()
        gc.collect()
        self.assertEqual(len(seen), 20 * 3)
        self.assertNotIn(None, seen)
        self.engine.play()

    def test_builtin_step_does_not_declare_pins(self):
        node = self.add("constant<float>", value="4")
        self.build()
        step = self.engine.step_for(node)
        for declare in (step.declare_input_float, step.declare_output_float):
            with self.assertRaisesRegex(TypeError, "written in Python"):
                declare("late")


class TestExternalHandles(LifetimeTest):
    def test_handles_follow_a_rebuild(self):
        source = self.add("external_input<float>", value="target")
        sink = self.add("external_output<float>", value="measured")
        self.graph.add_link(piper.PinRef(source, "out"), piper.PinRef(sink, "in"), "float")
        self.build()
        target = self.engine.input_float("target")
        measured = self.engine.output_float("measured")
        target.set(1.0)
        self.engine.play()
        self.assertEqual(measured.get(), 1.0)

        self.build()
        self.assertEqual(target.get(), 0.0)
        target.set(5.0)
        self.engine.play()
        self.assertEqual(measured.get(), 5.0)

        self.graph.set_attr_value(source, "value", "renamed")
        self.graph.set_attr_value(sink, "value", "renamed")
        self.build()
        for call in (target.get, measured.get, lambda: target.set(2.0)):
            with self.assertRaisesRegex(IndexError, "target|measured"):
                call()

    def test_handle_refuses_another_type(self):
        node = self.add("external_input<float>", value="target")
        self.build()
        target = self.engine.input_float("target")
        self.graph.remove_node(node)
        self.add("external_input<double>", value="target")
        self.build()
        with self.assertRaisesRegex(RuntimeError, "another type"):
            target.set(1.0)

    def test_handle_keeps_the_engine(self):
        self.add("external_input<float>", value="target")
        self.build()
        target = self.engine.input_float("target")
        self.engine = None
        gc.collect()
        target.set(2.0)
        self.assertEqual(target.get(), 2.0)


class TestBusyEngine(LifetimeTest):
    def test_step_rebuilding_its_engine(self):
        test = self

        class Rebuilder(eng.Step):
            def compute(self, stage):
                self.action()

        eng.register_step_type_py(self.steps, "rebuilder", Rebuilder)
        node = self.add(make_type("rebuilder"))
        self.build()
        step = self.engine.step_for(node)
        for step.action in (lambda: test.engine.build(test.graph, test.steps),
                            lambda: test.engine.set_clock(eng.ManualClock())):
            with self.assertRaisesRegex(RuntimeError, "busy"):
                self.engine.play()
        self.build()

    def test_build_from_another_thread(self):
        entered, leave = threading.Event(), threading.Event()

        class Slow(eng.Step):
            def compute(self, stage):
                entered.set()
                leave.wait(10)

        eng.register_step_type_py(self.steps, "slow", Slow)
        self.add(make_type("slow"))
        self.build()
        ticking = threading.Thread(target=self.engine.play)
        ticking.start()
        entered.wait(10)
        try:
            with self.assertRaisesRegex(RuntimeError, "busy"):
                self.build()
        finally:
            leave.set()
            ticking.join()
        self.build()

    def test_step_editing_the_graph_during_the_build(self):
        test = self

        class Editor(eng.Step):
            def declare_io(self):
                for _ in range(200):
                    test.add("constant<float>")

            def compute(self, stage):
                pass

        eng.register_step_type_py(self.steps, "editor", Editor)
        self.add(make_type("editor"))
        self.add("constant<float>")
        self.build()
        self.assertEqual(len(self.graph.nodes()), 202)


class TestGraphCopies(LifetimeTest):
    def test_found_objects_outlive_the_graph_edits(self):
        node = self.add("constant<float>", value="0.123456789012345678901234567890")
        sink = self.add("external_output<float>")
        link = self.graph.add_link(piper.PinRef(node, "out"), piper.PinRef(sink, "in"), "float")
        found = self.graph.find_node(node)
        attr = found.find_attr("value")
        wire = self.graph.find_link(link)
        self.graph.remove_node(node)
        for _ in range(200):
            self.add("constant<float>")
        self.assertEqual((found.id, found.name, found.type), (node, "n", "constant<float>"))
        self.assertEqual(attr.value, "0.123456789012345678901234567890")
        self.assertEqual((wire.id, wire.from_.node, wire.to.attr), (link, node, "in"))
        self.assertIsNone(self.graph.find_node(node))
        self.assertIsNone(self.graph.find_link(link))
        self.assertIsNone(found.find_attr("nope"))

        own = piper.Node()
        own.attrs = [piper.Attribute()]
        attr = own.find_attr("")
        own.attrs = []
        self.assertEqual(attr.value, "")

    def test_found_objects_refuse_edits(self):
        node = self.add("constant<float>")
        sink = self.add("external_output<float>")
        link = self.graph.add_link(piper.PinRef(node, "out"), piper.PinRef(sink, "in"), "float")
        found = self.graph.find_node(node)
        wire = self.graph.find_link(link)
        for target, field, value, advice in (
                (found, "id", 77, "rename_node"),
                (found, "name", "x", "rename_node"),
                (found.pos, "x", 5.0, "move_node"),
                (found.attrs[0], "value", "2", "set_attr_value"),
                (found.find_attr("value"), "value", "2", "set_attr_value"),
                (wire, "to", piper.PinRef(node, "in"), "add_link"),
                (wire.to, "attr", "x", "add_link"),
                (self.nodes.find("constant<float>"), "type", "x", "NodeRegistry.add")):
            with self.subTest(field=field), self.assertRaisesRegex(AttributeError, advice):
                setattr(target, field, value)
        self.assertEqual([n.id for n in self.graph.nodes()], [node, sink])

    def test_found_objects_are_accepted_where_the_type_is(self):
        node = self.add("constant<float>")
        found = self.graph.find_node(node)
        self.assertIsInstance(found, piper.Node)
        self.assertEqual(found.pos, piper.Point(0, 0))
        other = make_graph()
        self.assertTrue(other.insert_node(found))
        self.assertTrue(other.move_node(node, found.pos))
        self.assertEqual(piper.modes_of(found, self.nodes), ["enable", "disable"])


class TestHashedString(LifetimeTest):
    def test_step_keeps_a_mode_and_a_stage(self):
        class Keeper(eng.Step):
            def on_mode_change(self, mode):
                self.mode = mode

            def compute(self, stage):
                self.stage = stage

        eng.register_step_type_py(self.steps, "keeper", Keeper)
        long_mode = "a_mode_with_a_name_too_long_to_be_stored_inline"
        node = self.add(make_type("keeper", modes=[long_mode, "other"]))
        profile = piper.Profile()
        profile.name = "second"
        profile.per_node = {node: "disable"}
        self.graph.add_profile(profile)
        self.build()
        self.engine.play()
        step = self.engine.step_for(node)
        self.engine.set_profile("second")
        self.graph = make_graph()
        self.build()
        self.assertEqual(step.mode.name, long_mode)
        self.assertEqual(step.stage.name, "control")

    def test_compares_with_a_str(self):
        control = eng.HashedString("control")
        self.assertTrue(control == "control")
        self.assertTrue("control" == control)
        self.assertTrue(control != "sample")
        self.assertFalse(control == "sample")
        self.assertFalse(control == None)  # noqa: E711
        self.assertEqual(control, eng.HashedString("control"))
        self.assertEqual({"control": 1}[control], 1)


class TestPythonStepTypes(LifetimeTest):
    def test_overrides_are_optional(self):
        class Minimal(eng.Step):
            ticks = 0

            def compute(self, stage):
                self.ticks += 1

        eng.register_step_type_py(self.steps, "minimal", Minimal)
        node = self.add(make_type("minimal", modes=["a", "b"]))
        self.build()
        self.engine.play()
        self.assertEqual(self.engine.step_for(node).ticks, 1)

    def test_super_calls(self):
        class Polite(eng.Step):
            def declare_io(self):
                super().declare_io()

            def on_mode_change(self, mode):
                super().on_mode_change(mode)

            def compute(self, stage):
                pass

        eng.register_step_type_py(self.steps, "polite", Polite)
        self.add(make_type("polite"))
        self.build()

    def test_registering_twice_raises(self):
        eng.register_step_type_py(self.steps, "source", Source)
        for name in ("source", "constant<float>"):
            with self.assertRaisesRegex(RuntimeError, name + ".*already registered"):
                eng.register_step_type_py(self.steps, name, Source)

    def test_factory_that_makes_no_step(self):
        class NoSuper(eng.Step):
            def __init__(self):
                pass

        self.add("constant<float>")
        self.build()
        builtin = self.engine.step_for(1)
        for i, factory in enumerate((dict, lambda: None, NoSuper, eng.Step, lambda: builtin)):
            with self.subTest(factory=i):
                eng.register_step_type_py(self.steps, f"bad{i}", factory)
                self.graph = make_graph()
                self.add(make_type(f"bad{i}"))
                result = self.engine.build(self.graph, self.steps)
                self.assertFalse(result.ok)
                self.assertRegex(result.diagnostics[0].message, f"bad{i}.*piper.engine.Step")
                with self.assertRaisesRegex(RuntimeError, "not built"):
                    self.engine.play()


if __name__ == "__main__":
    unittest.main()
