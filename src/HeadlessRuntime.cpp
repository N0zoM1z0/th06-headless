#include "HeadlessRuntime.hpp"

#include <SDL2/SDL.h>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

HeadlessRuntime g_HeadlessRuntime;

namespace
{
bool ParseUnsigned(const char *name, const char *value, u64 maxValue, u64 *result)
{
    char *end = NULL;
    errno = 0;
    unsigned long long parsed = std::strtoull(value, &end, 10);
    if (errno != 0 || end == value || *end != '\0' || parsed > maxValue)
    {
        std::fprintf(stderr, "Invalid %s value: %s\n", name, value);
        return false;
    }
    *result = parsed;
    return true;
}

void PrintUsage(const char *program)
{
    std::fprintf(stderr, "Usage: %s [--headless] [--max-ticks N] [--seed N]\n", program);
}
} // namespace

bool HeadlessRuntime::ParseArguments(int argc, char *argv[])
{
    for (int i = 1; i < argc; i++)
    {
        if (std::strcmp(argv[i], "--headless") == 0)
        {
            this->enabled = true;
        }
        else if (std::strcmp(argv[i], "--max-ticks") == 0)
        {
            u64 parsed;
            if (++i >= argc || !ParseUnsigned("--max-ticks", argv[i], std::numeric_limits<u64>::max(), &parsed))
            {
                PrintUsage(argv[0]);
                return false;
            }
            this->maxTicks = parsed;
        }
        else if (std::strcmp(argv[i], "--seed") == 0)
        {
            u64 parsed;
            if (++i >= argc || !ParseUnsigned("--seed", argv[i], std::numeric_limits<u16>::max(), &parsed))
            {
                PrintUsage(argv[0]);
                return false;
            }
            this->seed = (u16)parsed;
            this->seedProvided = true;
        }
        else if (std::strcmp(argv[i], "--help") == 0)
        {
            PrintUsage(argv[0]);
            return false;
        }
        else
        {
            std::fprintf(stderr, "Unknown argument: %s\n", argv[i]);
            PrintUsage(argv[0]);
            return false;
        }
    }

    if (!this->enabled && (this->maxTicks != 0 || this->seedProvided))
    {
        std::fprintf(stderr, "--max-ticks and --seed require --headless\n");
        return false;
    }
    return true;
}

void HeadlessRuntime::ConfigureEnvironment() const
{
    if (!this->enabled)
    {
        return;
    }
    // Headless mode is a runtime contract, so stale launcher environment must
    // not silently select a display or audio device.
    SDL_setenv("SDL_VIDEODRIVER", "dummy", 1);
    SDL_setenv("SDL_AUDIODRIVER", "dummy", 1);
    std::fprintf(stderr, "TH06 headless logic mode enabled (max_ticks=%llu, seed=%s)\n",
                 (unsigned long long)this->maxTicks, this->seedProvided ? "fixed" : "wall-clock");
}

bool HeadlessRuntime::AdvanceTick()
{
    this->ticks++;
    return this->maxTicks != 0 && this->ticks >= this->maxTicks;
}
