#pragma once

#include "inttypes.hpp"

struct HeadlessRuntime
{
    bool enabled = false;
    bool seedProvided = false;
    u16 seed = 0;
    u64 maxTicks = 0;
    u64 ticks = 0;

    bool ParseArguments(int argc, char *argv[]);
    void ConfigureEnvironment() const;
    bool AdvanceTick();
};

extern HeadlessRuntime g_HeadlessRuntime;
