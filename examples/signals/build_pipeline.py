#!/usr/bin/env python3
"""Generate examples/signals/signals.piper, a tour of the built-in generators.

Open it in the editor and click Run; every node runs on the control stage
at the default 1 ms tick.

    sine, square, triangle            ─► probe_sine / probe_square / probe_triangle

    drive  (cyclic_error, order-2 error) ─► encoder (quantize, 12 bit) ─┐
    ideal  (cyclic_error, no error)    ─────────────────────────────────┴► error = encoder - ideal ─► probe_error

drive models a strain wave gear: the wave generator turns at 2 rev/s through
a 1:50 reduction, with a 2 mrad transmission error at twice the input angle
and a 0.5 mrad eccentricity at the input angle. probe_error shows the
transmission error with the encoder's quantization on top.

Re-run after editing this file:

    cmake --build build --target piper_py -j
    PYTHONPATH=build/py_bindings python examples/signals/build_pipeline.py
"""
import math
import os
import sys

import piper

OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "signals.piper")


def at(x, y):
    return piper.Point(x, y)


def main():
    reg = piper.NodeRegistry()
    piper.register_builtin_nodes(reg)

    g = piper.Graph()
    s = piper.Stage()
    s.name  = "control"
    s.color = piper.rgba(0x4E69C6FF)
    g.add_stage(s)

    ext_out = reg.find("external_output<double>")
    pin = piper.PinRef

    def probe(name, src, pos):
        nid = g.add_node(ext_out, name, "control", pos)
        g.set_attr_value(nid, "value", name)
        g.add_link(pin(src, "out"), pin(nid, "in"), "double")

    def generator(type_name, name, pos, **members):
        nid = g.add_node(reg.find(type_name), name, "control", pos)
        for key, value in members.items():
            g.set_attr_value(nid, key, value)
        return nid

    sine     = generator("sin_wave<double>",      "sine",     at(0,   0), frequency="0.5")
    square   = generator("square_wave<double>",   "square",   at(0, 150), frequency="0.5", duty="0.3")
    triangle = generator("triangle_wave<double>", "triangle", at(0, 300), frequency="0.5")
    probe("probe_sine",     sine,     at(300,   0))
    probe("probe_square",   square,   at(300, 150))
    probe("probe_triangle", triangle, at(300, 300))

    drive = generator("cyclic_error<double>", "drive", at(0, 500),
                      speed="2.0", ratio="50.0",
                      order_1="2.0", amplitude_1="0.002",
                      order_2="1.0", amplitude_2="0.0005", phase_2="0.7")
    ideal = generator("cyclic_error<double>", "ideal", at(0, 750),
                      speed="2.0", ratio="50.0", amplitude_1="0.0")
    encoder = generator("quantize<double>", "encoder", at(300, 500),
                        step=repr(2.0 * math.pi / 4096.0))
    error = g.add_node(reg.find("subtract<double>"), "error", "control", at(550, 600))
    g.add_link(pin(drive,   "out"), pin(encoder, "in"), "double")
    g.add_link(pin(encoder, "out"), pin(error,   "a"),  "double")
    g.add_link(pin(ideal,   "out"), pin(error,   "b"),  "double")
    probe("probe_error", error, at(800, 600))

    with open(OUT, "w") as f:
        f.write(piper.v2.serialize(g))
    print(f"wrote {OUT}: {len(g.nodes())} nodes, {len(g.links())} links")


if __name__ == "__main__":
    sys.exit(main())
