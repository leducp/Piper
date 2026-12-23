#include "runner.h"

int main(int argc, char** argv)
{
    piper_demo::Demo const demo{ "filter_demo", { "probe_raw", "probe_filtered" } };
    return piper_demo::run(demo, argc, argv);
}
