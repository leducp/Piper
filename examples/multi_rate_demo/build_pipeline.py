#!/usr/bin/env python3
"""Generate examples/multi_rate_demo/multi_rate_demo.piper.

A 50 Hz jittered sensor resampled to a 1 kHz output. The host ticks
"sample" each time a measurement arrives and "control" every 1 ms.
Each alpha_beta node has its measurement pins staged on "sample", so
it corrects on arrival and extrapolates on every control tick.

Topology:

    [sample]                        [control]
    sensor_value ─► foh_stamp.in      foh_stamp      ─► probe_foh_stamp
    sensor_stamp ─► foh_stamp.stamp
    sensor_value ─► foh_reception.in  foh_reception  ─► probe_foh_reception
    sensor_value ─► tracker.in        tracker        ─► probe_tracker
    sensor_stamp ─► tracker.stamp
    sensor_value ────────────────────────────────────► probe_zoh

    foh_stamp     : alpha = beta = 1, producer timestamp
    foh_reception : alpha = beta = 1, stamp unwired -> reception time
    tracker       : alpha = 0.7, beta = 0.3, producer timestamp

Also writes multi_rate_studio.piper, a variant for the editor (see
make_studio_graph).

Re-run after editing this file:

    cmake --build build --target piper_py -j
    PYTHONPATH=build/py_bindings python examples/multi_rate_demo/build_pipeline.py
"""
import math
import os
import sys

import piper

HERE = os.path.dirname(os.path.abspath(__file__))
OUT        = os.path.join(HERE, "multi_rate_demo.piper")
STUDIO_OUT = os.path.join(HERE, "multi_rate_studio.piper")

def at(x, y):
    return piper.Point(x, y)


def make_stage(name, color):
    s = piper.Stage()
    s.name  = name
    s.color = piper.rgba(color)
    return s


def main():
    reg = piper.NodeRegistry()
    piper.register_builtin_nodes(reg)

    g = piper.Graph()
    g.add_stage(make_stage("sample",  0xE0A030FF))   # amber
    g.add_stage(make_stage("control", 0x4E69C6FF))   # blue

    ext_in_d   = reg.find("external_input<double>")
    ext_in_ns  = reg.find("external_input<int64_t>")
    ext_out_d  = reg.find("external_output<double>")
    alpha_beta = reg.find("alpha_beta<double>")

    def make_external(node_type, name, stage, pos):
        nid = g.add_node(node_type, name, stage, pos)
        g.set_attr_value(nid, "value", name)
        return nid

    sensor_value = make_external(ext_in_d, "sensor_value", "sample", at(-350,   0))
    sensor_stamp = make_external(ext_in_ns, "sensor_stamp", "sample", at(-350, 120))

    def make_tracker(name, pos, alpha, beta, stamped):
        nid = g.add_node(alpha_beta, name, "control", pos)
        g.set_attr_value(nid, "alpha", alpha)
        g.set_attr_value(nid, "beta",  beta)
        g.set_attr_stages(nid, "in", ["sample"])
        if stamped:
            g.set_attr_stages(nid, "stamp", ["sample"])
        return nid

    foh_stamp     = make_tracker("foh_stamp",     at(0,   0), "1.0", "1.0",  True)
    foh_reception = make_tracker("foh_reception", at(0, 180), "1.0", "1.0",  False)
    tracker       = make_tracker("tracker",       at(0, 360), "0.7", "0.3",  True)

    probe_zoh           = make_external(ext_out_d, "probe_zoh",           "control", at(350, -120))
    probe_foh_stamp     = make_external(ext_out_d, "probe_foh_stamp",     "control", at(350,    0))
    probe_foh_reception = make_external(ext_out_d, "probe_foh_reception", "control", at(350,  180))
    probe_tracker       = make_external(ext_out_d, "probe_tracker",       "control", at(350,  360))

    pin = piper.PinRef
    for t in (foh_stamp, foh_reception, tracker):
        g.add_link(pin(sensor_value, "out"), pin(t, "in"), "double")
    for t in (foh_stamp, tracker):
        g.add_link(pin(sensor_stamp, "out"), pin(t, "stamp"), "int64_t")
    g.add_link(pin(sensor_value,  "out"), pin(probe_zoh,           "in"), "double")
    g.add_link(pin(foh_stamp,     "out"), pin(probe_foh_stamp,     "in"), "double")
    g.add_link(pin(foh_reception, "out"), pin(probe_foh_reception, "in"), "double")
    g.add_link(pin(tracker,       "out"), pin(probe_tracker,       "in"), "double")

    write(g, OUT)
    write(make_studio_graph(reg), STUDIO_OUT)


def write(g, path):
    with open(path, "w") as f:
        f.write(piper.v2.serialize(g))
    print(f"wrote {path}: {len(g.nodes())} nodes, {len(g.links())} links, "
          f"{len(g.stages())} stages, {len(g.profiles())} profiles")


def make_studio_graph(reg):
    """Self-contained variant for the editor.

    The sensor is a generator computed every control tick; the trackers read
    it only when "sample" runs. Set "sample" to every 20 ticks with some
    jitter under Stages in the Run workspace. The profile picks the sensor:

        sine        : 0.5 Hz sine + uniform noise
        square      : 0.5 Hz square + uniform noise
        strain_wave : harmonic drive output read by a 16-bit encoder
    """
    g = piper.Graph()
    g.add_stage(make_stage("sample",  0xE0A030FF))   # amber
    g.add_stage(make_stage("control", 0x4E69C6FF))   # blue

    pin = piper.PinRef

    def node(type_name, name, pos, **members):
        nid = g.add_node(reg.find(type_name), name, "control", pos)
        for key, value in members.items():
            g.set_attr_value(nid, key, value)
        return nid

    def link(src, dst, dst_pin, data_type="double"):
        g.add_link(pin(src, "out"), pin(dst, dst_pin), data_type)

    def probe(name, src, pos):
        nid = node("external_output<double>", name, pos, value=name)
        link(src, nid, "in")

    # ---- generators -------------------------------------------------
    sine   = node("sin_wave<double>",    "sine",   at(-1000, -200), frequency="0.5")
    square = node("square_wave<double>", "square", at(-1000,    0), frequency="0.5")
    drive  = node("cyclic_error<double>", "drive", at(-1000,  250),
                  speed="2.0", ratio="50.0",
                  order_1="2.0", amplitude_1="0.002",
                  order_2="1.0", amplitude_2="0.0005", phase_2="0.7")

    noise   = node("random", "noise", at(-1000, 500), min="-0.02", max="0.02")
    noise_d = node("cast<float,double>", "noise_d", at(-800, 500))
    link(noise, noise_d, "in", "float")
    noisy_sine   = node("add<double>", "noisy_sine",   at(-750, -200))
    noisy_square = node("add<double>", "noisy_square", at(-750,    0))
    link(sine,    noisy_sine,   "a")
    link(noise_d, noisy_sine,   "b")
    link(square,  noisy_square, "a")
    link(noise_d, noisy_square, "b")
    encoder = node("quantize<double>", "encoder", at(-750, 250), step=repr(2.0 * math.pi / 65536.0))
    link(drive, encoder, "in")

    # ---- source selection: one mode per profile -----------------------
    source = node("constant<int32_t>", "source", at(-450, 350), value="0")
    g.rename_node_mode(source, "enable", "sine")
    g.add_node_mode(source, "square")
    g.add_node_mode(source, "strain_wave")
    g.set_mode_overload(source, "value", "square",      "1")
    g.set_mode_overload(source, "value", "strain_wave", "2")

    truth  = node("mux3<double>", "truth",  at(-450, -350))
    sensor = node("mux3<double>", "sensor", at(-450,    0))
    for mux, inputs in ((truth, (sine, square, drive)), (sensor, (noisy_sine, noisy_square, encoder))):
        for i, src in enumerate(inputs):
            link(src, mux, f"in{i}")
        link(source, mux, "select", "int32_t")

    # ---- resampling: corrected on "sample", output on "control" ------
    trackers = []
    for name, y, alpha, beta in (("zoh", -150, "1.0", "0.0"),
                                 ("foh",   50, "1.0", "1.0"),
                                 ("tracker", 250, "0.7", "0.3")):
        nid = node("alpha_beta<double>", name, at(-150, y), alpha=alpha, beta=beta)
        g.set_attr_stages(nid, "in", ["sample"])
        link(sensor, nid, "in")
        trackers.append((name, nid, y))

    # ---- probes: values and errors against the true signal -----------
    probe("probe_truth", truth, at(450, -350))
    for name, nid, y in trackers:
        probe(f"probe_{name}", nid, at(450, y))
        err = node("subtract<double>", f"{name}_error", at(150, y + 80))
        link(nid,   err, "a")
        link(truth, err, "b")
        probe(f"probe_{name}_error", err, at(450, y + 80))

    profiles = []
    for mode in ("sine", "square", "strain_wave"):
        prof = piper.Profile()
        prof.name = mode
        per_node = {source: mode}
        for n in g.nodes():
            per_node.setdefault(n.id, piper.modes_of(n, reg)[0])
        prof.per_node = per_node
        profiles.append(prof)
    g.replace_profiles(profiles, "sine")
    return g


if __name__ == "__main__":
    sys.exit(main())
