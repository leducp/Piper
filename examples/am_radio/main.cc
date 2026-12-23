#include "runner.h"

int main(int argc, char** argv)
{
    piper_demo::Demo const demo{ "am_radio", { "probe_envelope", "probe_carrier", "probe_modulated",
                                               "probe_transmitted", "probe_rectified", "probe_recovered" } };
    return piper_demo::run(demo, argc, argv);
}
