#include "HeadlessRuntime.hpp"

#include "BulletManager.hpp"
#include "Controller.hpp"
#include "EnemyManager.hpp"
#include "GameManager.hpp"
#include "Gui.hpp"
#include "Player.hpp"
#include "Rng.hpp"
#include "Supervisor.hpp"

#include <SDL2/SDL.h>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

#if defined(__linux__)
#include <sys/wait.h>
#include <unistd.h>
#endif

HeadlessRuntime g_HeadlessRuntime;

namespace
{
bool IsCoherentTimelineInstruction(const EclTimelineInstr *instruction)
{
    if (instruction == NULL || g_EclManager.eclFile == NULL)
    {
        return false;
    }
    const std::uintptr_t base = reinterpret_cast<std::uintptr_t>(g_EclManager.eclFile);
    const std::uintptr_t address = reinterpret_cast<std::uintptr_t>(instruction);
    const u32 start = g_EclManager.eclFile->timelineOffsets[0];
    u32 end = std::numeric_limits<u32>::max();
    for (u32 index = 1; index < 3; index++)
    {
        const u32 offset = g_EclManager.eclFile->timelineOffsets[index];
        if (offset > start && offset < end)
        {
            end = offset;
        }
    }
    for (i32 index = 0; index < g_EclManager.eclFile->subCount; index++)
    {
        const u32 offset = g_EclManager.eclFile->subOffsets[index];
        if (offset > start && offset < end)
        {
            end = offset;
        }
    }
    if (end == std::numeric_limits<u32>::max() || address < base)
    {
        return false;
    }
    const std::uintptr_t offset = address - base;
    if (offset < start || offset + 8 > end)
    {
        return false;
    }
    const i32 size = instruction->size;
    const i32 opcode = instruction->opCode;
    return instruction->time >= 0 && opcode >= 0 && opcode <= 0xc && size >= 8 &&
           size <= static_cast<i32>(sizeof(EclTimelineInstr)) && size % 4 == 0 && offset + size <= end;
}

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
    std::fprintf(stderr,
                 "Usage: %s [--headless] [--max-ticks N] [--seed N] [--stage-rng-seed N] "
                 "[--practice-stage 1..6] [--difficulty 0..3] [--character 0..1] "
                 "[--shot-type 0..1] [--actions PATH] [--trace PATH] [--step] [--auto-shoot] "
                 "[--auto-shoot-after-tick N] [--retail-dialogue-control] "
                 "[--retail-dialogue-control-after-tick N] "
                 "[--retail-dialogue-inputs PATH] "
                 "[--trace-final-only] [--continue-after-hit] [--forkserver]\n",
                 program);
}

bool ParseAction(const char *name, u16 *mask)
{
    struct NamedAction
    {
        const char *name;
        u16 direction;
    };
    static const NamedAction actions[] = {
        {"stay", 0},
        {"up", TH_BUTTON_UP},
        {"down", TH_BUTTON_DOWN},
        {"left", TH_BUTTON_LEFT},
        {"right", TH_BUTTON_RIGHT},
        {"up_left", TH_BUTTON_UP_LEFT},
        {"up_right", TH_BUTTON_UP_RIGHT},
        {"down_left", TH_BUTTON_DOWN_LEFT},
        {"down_right", TH_BUTTON_DOWN_RIGHT},
    };
    for (const NamedAction &action : actions)
    {
        if (std::strcmp(name, action.name) == 0)
        {
            *mask = action.direction | TH_BUTTON_FOCUS;
            return true;
        }
        char fastName[32];
        std::snprintf(fastName, sizeof(fastName), "%s_fast", action.name);
        if (std::strcmp(name, fastName) == 0)
        {
            *mask = action.direction;
            return true;
        }
    }
    return false;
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
        else if (std::strcmp(argv[i], "--stage-rng-seed") == 0)
        {
            u64 parsed;
            if (++i >= argc ||
                !ParseUnsigned("--stage-rng-seed", argv[i], std::numeric_limits<u16>::max(), &parsed))
            {
                PrintUsage(argv[0]);
                return false;
            }
            this->stageRngSeed = (u16)parsed;
            this->stageRngSeedProvided = true;
        }
        else if (std::strcmp(argv[i], "--practice-stage") == 0)
        {
            u64 parsed;
            if (++i >= argc || !ParseUnsigned("--practice-stage", argv[i], 6, &parsed) || parsed == 0)
            {
                PrintUsage(argv[0]);
                return false;
            }
            this->practiceStage = (i32)parsed;
        }
        else if (std::strcmp(argv[i], "--difficulty") == 0)
        {
            u64 parsed;
            if (++i >= argc || !ParseUnsigned("--difficulty", argv[i], 3, &parsed))
            {
                PrintUsage(argv[0]);
                return false;
            }
            this->difficulty = (i32)parsed;
        }
        else if (std::strcmp(argv[i], "--character") == 0)
        {
            u64 parsed;
            if (++i >= argc || !ParseUnsigned("--character", argv[i], 1, &parsed))
            {
                PrintUsage(argv[0]);
                return false;
            }
            this->character = (i32)parsed;
        }
        else if (std::strcmp(argv[i], "--shot-type") == 0)
        {
            u64 parsed;
            if (++i >= argc || !ParseUnsigned("--shot-type", argv[i], 1, &parsed))
            {
                PrintUsage(argv[0]);
                return false;
            }
            this->shotType = (i32)parsed;
        }
        else if (std::strcmp(argv[i], "--actions") == 0)
        {
            if (++i >= argc)
            {
                PrintUsage(argv[0]);
                return false;
            }
            this->actionsPath = argv[i];
        }
        else if (std::strcmp(argv[i], "--trace") == 0)
        {
            if (++i >= argc)
            {
                PrintUsage(argv[0]);
                return false;
            }
            this->tracePath = argv[i];
        }
        else if (std::strcmp(argv[i], "--auto-shoot") == 0)
        {
            this->autoShoot = true;
        }
        else if (std::strcmp(argv[i], "--auto-shoot-after-tick") == 0)
        {
            u64 parsed;
            if (++i >= argc ||
                !ParseUnsigned("--auto-shoot-after-tick", argv[i], std::numeric_limits<u64>::max(), &parsed))
            {
                PrintUsage(argv[0]);
                return false;
            }
            this->autoShootAfterTick = parsed;
            this->autoShootAfterTickProvided = true;
        }
        else if (std::strcmp(argv[i], "--retail-dialogue-control") == 0)
        {
            this->retailDialogueControl = true;
        }
        else if (std::strcmp(argv[i], "--retail-dialogue-control-after-tick") == 0)
        {
            u64 parsed;
            if (++i >= argc ||
                !ParseUnsigned("--retail-dialogue-control-after-tick", argv[i],
                               std::numeric_limits<u64>::max(), &parsed))
            {
                PrintUsage(argv[0]);
                return false;
            }
            this->retailDialogueControlAfterTick = parsed;
            this->retailDialogueControlAfterTickProvided = true;
        }
        else if (std::strcmp(argv[i], "--retail-dialogue-inputs") == 0)
        {
            if (++i >= argc)
            {
                PrintUsage(argv[0]);
                return false;
            }
            this->retailDialogueInputsPath = argv[i];
        }
        else if (std::strcmp(argv[i], "--step") == 0)
        {
            this->stepMode = true;
        }
        else if (std::strcmp(argv[i], "--forkserver") == 0)
        {
            this->forkserverMode = true;
        }
        else if (std::strcmp(argv[i], "--trace-final-only") == 0)
        {
            this->traceFinalOnly = true;
        }
        else if (std::strcmp(argv[i], "--continue-after-hit") == 0)
        {
            this->continueAfterHit = true;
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

    if (!this->enabled &&
        (this->maxTicks != 0 || this->seedProvided || this->stageRngSeedProvided ||
         this->practiceStage != 0 || this->actionsPath != NULL ||
         this->tracePath != NULL || this->autoShoot || this->stepMode || this->forkserverMode ||
         this->traceFinalOnly || this->continueAfterHit))
    {
        std::fprintf(stderr, "headless-only runtime options require --headless\n");
        return false;
    }
    if (this->actionsPath != NULL && this->practiceStage == 0)
    {
        std::fprintf(stderr, "--actions requires --practice-stage\n");
        return false;
    }
    if (this->stageRngSeedProvided && (this->practiceStage == 0 || !this->seedProvided))
    {
        std::fprintf(stderr,
                     "--stage-rng-seed requires fixed-seed headless Practice mode\n");
        return false;
    }
    if (this->autoShootAfterTickProvided &&
        (!this->autoShoot || this->practiceStage == 0))
    {
        std::fprintf(stderr,
                     "--auto-shoot-after-tick requires --auto-shoot and headless Practice mode\n");
        return false;
    }
    if (this->retailDialogueControl && (!this->autoShoot || this->practiceStage == 0))
    {
        std::fprintf(stderr,
                     "--retail-dialogue-control requires --auto-shoot and headless Practice mode\n");
        return false;
    }
    if (this->retailDialogueControlAfterTickProvided && !this->retailDialogueControl)
    {
        std::fprintf(stderr,
                     "--retail-dialogue-control-after-tick requires --retail-dialogue-control\n");
        return false;
    }
    if (this->retailDialogueInputsPath != NULL && !this->retailDialogueControl)
    {
        std::fprintf(stderr,
                     "--retail-dialogue-inputs requires --retail-dialogue-control\n");
        return false;
    }
    if (this->stepMode && this->practiceStage == 0)
    {
        std::fprintf(stderr, "--step requires --practice-stage\n");
        return false;
    }
    if (this->stepMode && (this->actionsPath != NULL || this->tracePath != NULL))
    {
        std::fprintf(stderr, "--step cannot be combined with --actions or --trace\n");
        return false;
    }
    if (this->traceFinalOnly && this->tracePath == NULL)
    {
        std::fprintf(stderr, "--trace-final-only requires --trace\n");
        return false;
    }
    if (this->forkserverMode &&
        (this->practiceStage == 0 || !this->seedProvided || this->maxTicks != 0 || this->stepMode ||
         this->actionsPath != NULL || this->tracePath != NULL || this->traceFinalOnly || this->continueAfterHit))
    {
        std::fprintf(stderr,
                     "--forkserver requires fixed-seed Practice mode and cannot combine with "
                     "--max-ticks, --step, --actions, --trace, or --continue-after-hit\n");
        return false;
    }
#if !defined(__linux__)
    if (this->forkserverMode)
    {
        std::fprintf(stderr, "--forkserver is available only on Linux\n");
        return false;
    }
#endif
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

bool HeadlessRuntime::InitializeIo()
{
    if (this->stepMode)
    {
        this->actionsFile = stdin;
        this->traceFile = stdout;
    }
    else if (this->actionsPath != NULL)
    {
        this->actionsFile = std::fopen(this->actionsPath, "r");
        if (this->actionsFile == NULL)
        {
            std::perror(this->actionsPath);
            return false;
        }
        this->ownsActionsFile = true;
    }
    if (this->tracePath != NULL)
    {
        this->traceFile = std::fopen(this->tracePath, "w");
        if (this->traceFile == NULL)
        {
            std::perror(this->tracePath);
            CloseIo();
            return false;
        }
        this->ownsTraceFile = true;
    }
    if (!this->LoadRetailDialogueInputs())
    {
        CloseIo();
        return false;
    }
    return true;
}

bool HeadlessRuntime::LoadRetailDialogueInputs()
{
    if (this->retailDialogueInputsPath == NULL)
    {
        return true;
    }
    FILE *input = std::fopen(this->retailDialogueInputsPath, "r");
    if (input == NULL)
    {
        std::perror(this->retailDialogueInputsPath);
        return false;
    }
    const u16 allowed = TH_BUTTON_SHOOT | TH_BUTTON_FOCUS | TH_BUTTON_DIRECTION | TH_BUTTON_SKIP;
    char line[256];
    u64 previousEnd = 0;
    bool havePrevious = false;
    while (std::fgets(line, sizeof(line), input) != NULL)
    {
        char *cursor = line;
        while (std::isspace((unsigned char)*cursor))
        {
            cursor++;
        }
        if (*cursor == '\0' || *cursor == '#')
        {
            continue;
        }
        unsigned long long start;
        unsigned long long count;
        unsigned long long mask;
        char extra;
        if (std::sscanf(cursor, "%llu %llu %llu %c", &start, &count, &mask, &extra) != 3 ||
            count == 0 || mask > std::numeric_limits<u16>::max() ||
            count - 1 > std::numeric_limits<u64>::max() - start ||
            (havePrevious && start <= previousEnd))
        {
            std::fprintf(stderr, "Invalid or overlapping retail dialogue input line: %s", line);
            std::fclose(input);
            return false;
        }
        const u16 parsed = (u16)mask;
        if ((parsed & TH_BUTTON_BOMB) != 0 || (parsed & ~allowed) != 0)
        {
            std::fprintf(stderr, "Forbidden retail dialogue input mask: %llu\n", mask);
            std::fclose(input);
            return false;
        }
        HeadlessDialogueInputSegment segment = {
            (u64)start,
            (u64)(start + count - 1),
            parsed,
        };
        this->retailDialogueInputs.push_back(segment);
        previousEnd = segment.endTick;
        havePrevious = true;
    }
    const bool readError = std::ferror(input) != 0;
    const bool closeError = std::fclose(input) != 0;
    if (readError || closeError || this->retailDialogueInputs.empty())
    {
        std::fprintf(stderr, "Retail dialogue input stream is empty or unreadable\n");
        return false;
    }
    return true;
}

void HeadlessRuntime::CloseIo()
{
    if (this->actionsFile != NULL && this->ownsActionsFile)
    {
        std::fclose(this->actionsFile);
        this->actionsFile = NULL;
    }
    if (this->traceFile != NULL && this->ownsTraceFile)
    {
        std::fclose(this->traceFile);
        this->traceFile = NULL;
    }
    this->actionsFile = NULL;
    this->traceFile = NULL;
    this->ownsActionsFile = false;
    this->ownsTraceFile = false;
}

void HeadlessRuntime::ConfigureDirectPractice()
{
    if (this->practiceStage == 0)
    {
        return;
    }
    g_GameManager.isInPracticeMode = 1;
    g_GameManager.difficulty = (Difficulty)this->difficulty;
    g_GameManager.character = (u8)this->character;
    g_GameManager.shotType = (u8)this->shotType;
    g_GameManager.currentStage = this->practiceStage - 1;
    g_GameManager.livesRemaining = 2;
    g_GameManager.bombsRemaining = 3;
    g_GameManager.isInReplay = 0;
    g_GameManager.demoMode = 0;

    // Reproduce the generic state transition made after Practice selection,
    // without driving or depending on the title menu.
    g_Supervisor.wantedState = SUPERVISOR_STATE_MAINMENU;
    g_Supervisor.curState = SUPERVISOR_STATE_GAMEMANAGER;
}

u16 HeadlessRuntime::ApplyRetailDialogueControl(u16 movement, bool shoot)
{
    while (this->retailDialogueInputIndex < this->retailDialogueInputs.size() &&
           this->ticks > this->retailDialogueInputs[this->retailDialogueInputIndex].endTick)
    {
        this->retailDialogueInputIndex++;
    }
    if (this->retailDialogueInputIndex < this->retailDialogueInputs.size())
    {
        const HeadlessDialogueInputSegment &exact =
            this->retailDialogueInputs[this->retailDialogueInputIndex];
        if (this->ticks >= exact.startTick && this->ticks <= exact.endTick)
        {
            // This is a Bomb-free diagnostic replay of the retail Supervisor's
            // sampled input global. It never enters resident movement policy.
            return exact.input;
        }
    }
    const bool dialogueActive = this->retailDialogueControl &&
                                (!this->retailDialogueControlAfterTickProvided ||
                                 this->ticks >= this->retailDialogueControlAfterTick) &&
                                g_Gui.HasCurrentMsgIdx();
    if (!dialogueActive)
    {
        this->dialogueWasActive = false;
        this->dialogueWasUnskippable = false;
        this->dialoguePulseTick = 0;
        return movement | (shoot ? TH_BUTTON_SHOOT : 0);
    }
    if (g_Gui.IsDialogueSkippable())
    {
        // Physical retail control releases battle movement and lets Ctrl own
        // skippable dialogue. Shoot remains held independently.
        this->dialogueWasActive = true;
        this->dialogueWasUnskippable = false;
        this->dialoguePulseTick = 0;
        return (shoot ? TH_BUTTON_SHOOT : 0) | TH_BUTTON_SKIP;
    }

    // GuiImpl::RunMsg requires a fresh Shoot edge at an unskippable WAIT.
    // Mirror DialogueSkipper's 50 ms release every 250 ms at the fixed 60 Hz
    // logic clock: three released ticks followed by twelve held ticks. This is
    // generic dialogue delivery, never movement policy.
    if (!this->dialogueWasActive || !this->dialogueWasUnskippable)
    {
        this->dialoguePulseTick = 0;
    }
    const bool pulsedShoot = shoot && this->dialoguePulseTick % 15 >= 3;
    this->dialoguePulseTick++;
    this->dialogueWasActive = true;
    this->dialogueWasUnskippable = true;
    return pulsedShoot ? TH_BUTTON_SHOOT : 0;
}

u16 HeadlessRuntime::NextInput()
{
    if (!this->enabled)
    {
        return 0;
    }
    if (!this->inputReady)
    {
        return 0;
    }
    if (this->forkserverMode && !this->forkserverChild && this->ticks >= this->forkserverCheckpointTick)
    {
        if (!this->EnterForkserverChild())
        {
            this->inputError = true;
            return 0;
        }
    }
    if (this->actionsFile == NULL)
    {
        const bool shoot = this->autoShoot &&
                           (!this->autoShootAfterTickProvided || this->ticks >= this->autoShootAfterTick);
        return this->ApplyRetailDialogueControl(0, shoot);
    }
    while (this->actionRepeatsRemaining == 0)
    {
        char line[256];
        if (std::fgets(line, sizeof(line), this->actionsFile) == NULL)
        {
            std::fprintf(stderr, "Headless action stream exhausted at tick %llu\n", (unsigned long long)this->ticks);
            this->inputError = true;
            return 0;
        }
        char *cursor = line;
        while (std::isspace((unsigned char)*cursor))
        {
            cursor++;
        }
        if (*cursor == '\0' || *cursor == '#')
        {
            continue;
        }
        unsigned long long repeats = 1;
        char action[64];
        char extra;
        int parsed = std::sscanf(cursor, "%llu %63s %c", &repeats, action, &extra);
        if (parsed == 2 && repeats != 0)
        {
            // Parsed the run-length form.
        }
        else if (std::sscanf(cursor, "%63s %c", action, &extra) == 1)
        {
            repeats = 1;
        }
        else
        {
            std::fprintf(stderr, "Invalid headless action line: %s", line);
            this->inputError = true;
            return 0;
        }
        if (!ParseAction(action, &this->repeatedAction))
        {
            std::fprintf(stderr, "Unknown or forbidden headless action: %s\n", action);
            this->inputError = true;
            return 0;
        }
        this->actionRepeatsRemaining = repeats;
    }
    this->actionRepeatsRemaining--;
    const bool shoot = this->autoShoot &&
                       (!this->autoShootAfterTickProvided || this->ticks >= this->autoShootAfterTick);
    u16 result = this->ApplyRetailDialogueControl(this->repeatedAction, shoot);
    if ((result & TH_BUTTON_BOMB) != 0)
    {
        std::fprintf(stderr, "Headless input contract attempted Bomb\n");
        this->inputError = true;
        return 0;
    }
    return result;
}

bool HeadlessRuntime::EnterForkserverChild()
{
#if !defined(__linux__)
    return false;
#else
    std::fprintf(stdout, "READY %llu\n", (unsigned long long)this->ticks);
    std::fflush(stdout);
    for (;;)
    {
        char line[4096];
        if (std::fgets(line, sizeof(line), stdin) == NULL)
        {
            std::fprintf(stderr, "Headless forkserver control stream closed\n");
            std::_Exit(0);
        }
        char command[16];
        unsigned long long terminalTick;
        char actions[1536] = {};
        char trace[1536] = {};
        char extra;
        if (std::sscanf(line, "%15s", command) != 1)
        {
            std::fprintf(stdout, "ERROR empty-command\n");
            std::fflush(stdout);
            continue;
        }
        if (std::strcmp(command, "QUIT") == 0)
        {
            std::fflush(NULL);
            std::_Exit(0);
        }
        const bool checkpointCommand = std::strcmp(command, "CHECKPOINT") == 0;
        const bool stepCommand = std::strcmp(command, "STEP") == 0;
        const bool runCommand = std::strcmp(command, "RUN") == 0;
        const bool finalOnlyCommand = std::strcmp(command, "RUN_FINAL") == 0;
        const int parsed = stepCommand
                               ? std::sscanf(line, "%15s %llu %c", command, &terminalTick, &extra)
                           : checkpointCommand
                               ? std::sscanf(line, "%15s %llu %1535s %c", command, &terminalTick, actions, &extra)
                               : std::sscanf(line, "%15s %llu %1535s %1535s %c", command, &terminalTick, actions,
                                             trace, &extra);
        const int expectedFields = stepCommand ? 2 : (checkpointCommand ? 3 : 4);
        if ((!checkpointCommand && !stepCommand && !runCommand && !finalOnlyCommand) ||
            parsed != expectedFields || terminalTick <= this->ticks)
        {
            std::fprintf(stdout,
                         "ERROR expected-RUN-or-RUN_FINAL-tick-actions-trace-or-"
                         "CHECKPOINT-tick-actions-or-STEP-tick\n");
            std::fflush(stdout);
            continue;
        }
        std::fflush(NULL);
        pid_t child = fork();
        if (child < 0)
        {
            std::fprintf(stdout, "ERROR fork-failed\n");
            std::fflush(stdout);
            continue;
        }
        if (child == 0)
        {
            this->CloseIo();
            this->actionRepeatsRemaining = 0;
            this->repeatedAction = 0;
            this->inputError = false;
            this->actionsFile = std::fopen(actions, "r");
            this->ownsActionsFile = this->actionsFile != NULL;
            if (checkpointCommand)
            {
                this->forkserverChild = false;
                this->forkserverCheckpointTick = terminalTick;
                this->maxTicks = 0;
                this->traceFinalOnly = false;
                if (this->actionsFile == NULL)
                {
                    std::perror(actions);
                    this->CloseIo();
                    std::_Exit(125);
                }
                // Continue the already-entered input callback. At the target
                // tick, NextInput enters this same server loop on the exact
                // replayed physical state.
                return true;
            }

            if (stepCommand)
            {
                // The child temporarily owns the same ordinary pipes while
                // the immutable parent is blocked in waitpid().  This gives
                // an external policy an exact COW-restored lockstep episode
                // without serializing game state or involving a PTY.
                this->forkserverChild = true;
                this->stepMode = true;
                this->maxTicks = terminalTick;
                this->traceFinalOnly = false;
                this->actionsFile = stdin;
                this->traceFile = stdout;
                this->ownsActionsFile = false;
                this->ownsTraceFile = false;
                this->WriteState(NULL);
                return true;
            }

            this->forkserverChild = true;
            this->maxTicks = terminalTick;
            this->traceFinalOnly = finalOnlyCommand;
            this->traceFile = std::fopen(trace, "w");
            this->ownsTraceFile = this->traceFile != NULL;
            if (this->actionsFile == NULL || this->traceFile == NULL)
            {
                std::perror(this->actionsFile == NULL ? actions : trace);
                this->CloseIo();
                std::_Exit(125);
            }
            // Include the exact fork checkpoint so a forked trace has the same
            // observation contract as a fresh process trace.
            this->WriteState(NULL);
            return true;
        }

        int status = 0;
        pid_t waited;
        do
        {
            waited = waitpid(child, &status, 0);
        } while (waited < 0 && errno == EINTR);
        if (waited < 0)
        {
            std::fprintf(stdout, "ERROR waitpid-failed\n");
        }
        else if (WIFEXITED(status))
        {
            std::fprintf(stdout, "%s %d %d\n", checkpointCommand ? "CHECKPOINT_DONE" : "DONE", (int)child,
                         WEXITSTATUS(status));
        }
        else if (WIFSIGNALED(status))
        {
            // Keep the completion protocol machine-readable.  128+signal is
            // the conventional shell representation of a signalled child.
            std::fprintf(stdout, "%s %d %d\n", checkpointCommand ? "CHECKPOINT_DONE" : "DONE", (int)child,
                         128 + WTERMSIG(status));
        }
        else
        {
            std::fprintf(stdout, "%s %d unknown-status\n", checkpointCommand ? "CHECKPOINT_DONE" : "DONE",
                         (int)child);
        }
        std::fflush(stdout);
    }
#endif
}

bool HeadlessRuntime::ShouldStopForHit() const
{
    return this->inputReady && !this->continueAfterHit && g_Player.playerState == PLAYER_STATE_DEAD;
}

bool HeadlessRuntime::ShouldStopForStageClear() const
{
    return this->inputReady && this->practiceStage != 0 && g_GameManager.isInPracticeMode &&
           g_GameManager.currentStage == this->practiceStage && g_Gui.HasStageResults();
}

void HeadlessRuntime::BeginTick()
{
    this->bulletBirthCount = 0;
    this->laserBirthCount = 0;
    this->hitEvent = {};
}

void HeadlessRuntime::RecordBulletBirth(u32 slot, const Bullet &bullet)
{
    if (!this->enabled || this->bulletBirthCount >= 640)
    {
        return;
    }
    HeadlessBulletBirth &birth = this->bulletBirths[this->bulletBirthCount++];
    birth.slot = slot;
    birth.x = bullet.pos.x;
    birth.y = bullet.pos.y;
    birth.vx = bullet.velocity.x;
    birth.vy = bullet.velocity.y;
    birth.halfWidth = bullet.sprites.grazeSize.x / 2.0f;
    birth.halfHeight = bullet.sprites.grazeSize.y / 2.0f;
    birth.speed = bullet.speed;
    birth.angle = bullet.angle;
    birth.timer = bullet.timer.current;
    birth.state = bullet.state;
    birth.exFlags = bullet.exFlags;
}

void HeadlessRuntime::RecordLaserBirth(u32 slot, const Laser &laser)
{
    if (!this->enabled || this->laserBirthCount >= 64)
    {
        return;
    }
    HeadlessLaserBirth &birth = this->laserBirths[this->laserBirthCount++];
    birth.slot = slot;
    birth.x = laser.pos.x;
    birth.y = laser.pos.y;
    birth.angle = laser.angle;
    birth.startOffset = laser.startOffset;
    birth.endOffset = laser.endOffset;
    birth.startLength = laser.startLength;
    birth.width = laser.width;
    birth.speed = laser.speed;
    birth.startTime = laser.startTime;
    birth.grazeDelay = laser.grazeDelay;
    birth.duration = laser.duration;
    birth.endTime = laser.endTime;
    birth.grazeInterval = laser.grazeInterval;
    birth.timer = laser.timer.current;
    birth.flags = laser.flags;
    birth.state = laser.state;
}

void HeadlessRuntime::RecordBulletHit(u32 slot, const Bullet &bullet)
{
    if (!this->enabled)
    {
        return;
    }
    this->hitEvent = {
        true, 1, slot, bullet.pos.x, bullet.pos.y,
        bullet.sprites.grazeSize.x / 2.0f, bullet.sprites.grazeSize.y / 2.0f,
        bullet.pos.x, bullet.pos.y, bullet.angle, bullet.timer.current,
        bullet.state, bullet.exFlags, -1, -1,
    };
}

void HeadlessRuntime::RecordLaserHit(u32 slot, const Laser &laser, f32 centerX, f32 centerY,
                                     f32 halfWidth, f32 halfHeight)
{
    if (!this->enabled)
    {
        return;
    }
    this->hitEvent = {
        true, 2, slot, centerX, centerY, halfWidth, halfHeight,
        laser.pos.x, laser.pos.y, laser.angle, laser.timer.current,
        laser.state, laser.flags, -1, -1,
    };
}

void HeadlessRuntime::RecordContactHitGeometry(f32 centerX, f32 centerY,
                                                f32 halfWidth, f32 halfHeight)
{
    if (!this->enabled)
    {
        return;
    }
    this->hitEvent = {
        true, 0, std::numeric_limits<u32>::max(), centerX, centerY,
        halfWidth, halfHeight, centerX, centerY, 0.0f, 0, 0, 0, -1, -1,
    };
}

void HeadlessRuntime::RecordLaserHitGeometry(f32 centerX, f32 centerY,
                                              f32 halfWidth, f32 halfHeight,
                                              f32 originX, f32 originY, f32 angle)
{
    if (!this->enabled)
    {
        return;
    }
    this->hitEvent = {
        true, 2, std::numeric_limits<u32>::max(), centerX, centerY,
        halfWidth, halfHeight, originX, originY, angle, 0, 0, 0, -1, -1,
    };
}

void HeadlessRuntime::RecordEnemyHit(u32 slot, f32 centerX, f32 centerY,
                                     f32 halfWidth, f32 halfHeight,
                                     i32 eclTime, u16 eclSub)
{
    if (!this->enabled)
    {
        return;
    }
    this->hitEvent = {
        true, 3, slot, centerX, centerY, halfWidth, halfHeight,
        centerX, centerY, 0.0f, 0, 0, 0, eclTime, eclSub,
    };
}

void HeadlessRuntime::WriteState(const char *terminalReason)
{
    if (this->practiceStage != 0 && g_GameManager.currentStage == this->practiceStage)
    {
        this->inputReady = true;
    }
    if (!this->laserHistoryInitialized || this->laserHistoryTick != this->ticks)
    {
        // Laser angular velocity is observation history, not render state.
        // Preserve it while replaying an untraced checkpoint prefix and while
        // suppressing intermediate JSON for a terminal-only branch. Cache the
        // result so a fork child can emit the checkpoint without advancing the
        // same observation history twice.
        bool currentLaserActive[64] = {};
        for (u32 laserIndex = 0;
             laserIndex < sizeof(g_BulletManager.lasers) / sizeof(g_BulletManager.lasers[0]);
             laserIndex++)
        {
            const Laser &laser = g_BulletManager.lasers[laserIndex];
            if (!laser.inUse)
            {
                continue;
            }
            currentLaserActive[laserIndex] = true;
            // Laser has no intrinsic angular-velocity field. Spawn and timer
            // reset states source-initialize the observed derivative to zero;
            // later observations use the measured angle delta. This explicit
            // evidence lets consumers distinguish initialization from a
            // genuinely missing history sample.
            this->observedLaserAngleInitialized[laserIndex] = laser.timer.current <= 1;
            this->observedLaserAngleTracked[laserIndex] =
                this->previousLaserActive[laserIndex] && !this->observedLaserAngleInitialized[laserIndex];
            this->observedLaserAngularVelocities[laserIndex] =
                this->observedLaserAngleTracked[laserIndex]
                    ? std::remainder(laser.angle - this->previousLaserAngles[laserIndex], 6.28318530717958647692f)
                    : 0.0f;
            this->previousLaserAngles[laserIndex] = laser.angle;
        }
        for (u32 laserIndex = 0; laserIndex < 64; laserIndex++)
        {
            this->previousLaserActive[laserIndex] = currentLaserActive[laserIndex];
            if (!currentLaserActive[laserIndex])
            {
                this->observedLaserAngleTracked[laserIndex] = false;
                this->observedLaserAngleInitialized[laserIndex] = false;
                this->observedLaserAngularVelocities[laserIndex] = 0.0f;
            }
        }
        this->laserHistoryTick = this->ticks;
        this->laserHistoryInitialized = true;
    }
    if (this->traceFile == NULL || (this->traceFinalOnly && terminalReason == NULL))
    {
        return;
    }
    std::fprintf(this->traceFile,
                 "{\"schema\":\"th06-headless-observation-v2\","
                 "\"tick\":%llu,\"terminal_reason\":%s,"
                 "\"scope\":{\"difficulty\":%d,\"character\":%d,\"shot_type\":%d,\"stage\":%d},"
                 "\"initial_seed\":%u,\"supervisor_state\":%d,\"stage\":%d,\"game_frame\":%u,"
                 "\"rng_seed\":%u,\"rng_generation\":%u,\"input\":%u,"
                 "\"player\":{\"x\":%.9g,\"y\":%.9g,\"state\":%d,"
                 "\"half_width\":%.9g,\"half_height\":%.9g,\"focused\":%s},"
                 "\"lives\":%d,\"bombs\":%d,\"score\":%u,\"power\":%d,"
                 "\"rank\":%d,\"deaths\":%d,\"bombs_used\":%d,\"graze\":%d,"
                 "\"spell_active\":%s,"
                 "\"source_context\":{\"timeline_time\":%d,\"next\":",
                 (unsigned long long)this->ticks, terminalReason == NULL ? "null" : terminalReason,
                 this->difficulty, this->character, this->shotType, this->practiceStage, this->actualSeed,
                 g_Supervisor.curState, g_GameManager.currentStage,
                 g_GameManager.gameFrames, g_Rng.seed, g_Rng.generationCount, g_CurFrameInput,
                 g_Player.positionCenter.x, g_Player.positionCenter.y, g_Player.playerState,
                 g_Player.hitboxSize.x, g_Player.hitboxSize.y, g_Player.isFocus ? "true" : "false",
                 g_GameManager.livesRemaining, g_GameManager.bombsRemaining, g_GameManager.score,
                 g_GameManager.currentPower, g_GameManager.rank, g_GameManager.deaths,
                 g_GameManager.bombsUsed, g_GameManager.grazeInStage,
                 g_EnemyManager.spellcardInfo.isActive != 0 ? "true" : "false",
                 g_EnemyManager.timelineTime.current);
    if (!IsCoherentTimelineInstruction(g_EnemyManager.timelineInstr))
    {
        std::fprintf(this->traceFile, "null");
    }
    else
    {
        std::fprintf(this->traceFile, "{\"time\":%d,\"arg0\":%d,\"opcode\":%d,\"size\":%d}",
                     (i32)g_EnemyManager.timelineInstr->time, (i32)g_EnemyManager.timelineInstr->arg0,
                     (i32)g_EnemyManager.timelineInstr->opCode, (i32)g_EnemyManager.timelineInstr->size);
    }
    std::fprintf(this->traceFile, "},\"events\":{\"bullet_births\":[");
    for (u32 index = 0; index < this->bulletBirthCount; index++)
    {
        const HeadlessBulletBirth &birth = this->bulletBirths[index];
        std::fprintf(this->traceFile,
                     "%s{\"slot\":%u,\"x\":%.9g,\"y\":%.9g,\"vx\":%.9g,\"vy\":%.9g,"
                     "\"half_width\":%.9g,\"half_height\":%.9g,\"speed\":%.9g,\"angle\":%.9g,"
                     "\"timer\":%d,\"state\":%u,\"ex_flags\":%u}",
                     index == 0 ? "" : ",", birth.slot, birth.x, birth.y, birth.vx, birth.vy,
                     birth.halfWidth, birth.halfHeight, birth.speed, birth.angle, birth.timer,
                     birth.state, birth.exFlags);
    }
    std::fprintf(this->traceFile, "],\"laser_births\":[");
    for (u32 index = 0; index < this->laserBirthCount; index++)
    {
        const HeadlessLaserBirth &birth = this->laserBirths[index];
        std::fprintf(this->traceFile,
                     "%s{\"slot\":%u,\"x\":%.9g,\"y\":%.9g,\"angle\":%.9g,"
                     "\"start\":%.9g,\"end\":%.9g,\"start_length\":%.9g,\"width\":%.9g,"
                     "\"speed\":%.9g,\"start_time\":%d,\"graze_delay\":%d,"
                     "\"duration\":%d,\"end_time\":%d,\"graze_interval\":%d,"
                     "\"timer\":%d,\"flags\":%u,\"state\":%u}",
                     index == 0 ? "" : ",", birth.slot, birth.x, birth.y, birth.angle,
                     birth.startOffset, birth.endOffset, birth.startLength, birth.width, birth.speed,
                     birth.startTime, birth.grazeDelay, birth.duration, birth.endTime,
                     birth.grazeInterval, birth.timer, birth.flags, birth.state);
    }
    std::fprintf(this->traceFile, "],\"hit\":");
    if (!this->hitEvent.valid)
    {
        std::fprintf(this->traceFile, "null");
    }
    else
    {
        const HeadlessHitEvent &hit = this->hitEvent;
        static const char *kindNames[] = {"contact", "bullet", "laser", "enemy"};
        const char *kind = hit.kind < 4 ? kindNames[hit.kind] : "unknown";
        std::fprintf(this->traceFile,
                     "{\"kind\":\"%s\",\"slot\":%u,\"center_x\":%.9g,\"center_y\":%.9g,"
                     "\"half_width\":%.9g,\"half_height\":%.9g,\"origin_x\":%.9g,"
                     "\"origin_y\":%.9g,\"angle\":%.9g,\"timer\":%d,\"state\":%u,"
                     "\"flags\":%u,\"ecl_time\":%d,\"ecl_sub\":%d}",
                     kind, hit.slot, hit.centerX, hit.centerY,
                     hit.halfWidth, hit.halfHeight, hit.originX, hit.originY, hit.angle,
                     hit.timer, hit.state, hit.flags, hit.eclTime, hit.eclSub);
    }
    std::fprintf(this->traceFile, "},\"bullets\":[");
    bool first = true;
    for (const Bullet &bullet : g_BulletManager.bullets)
    {
        if (bullet.state == 0)
        {
            continue;
        }
        const f32 spriteWidth = bullet.sprites.spriteBullet.sprite == NULL
                                    ? 0.0f
                                    : bullet.sprites.spriteBullet.sprite->widthPx;
        const f32 spriteHeight = bullet.sprites.spriteBullet.sprite == NULL
                                     ? 0.0f
                                     : bullet.sprites.spriteBullet.sprite->heightPx;
        std::fprintf(this->traceFile,
                     "%s{\"x\":%.9g,\"y\":%.9g,\"vx\":%.9g,\"vy\":%.9g,"
                     "\"half_width\":%.9g,\"half_height\":%.9g,"
                     "\"sprite_half_width\":%.9g,\"sprite_half_height\":%.9g,"
                     "\"state\":%u,\"ex_flags\":%u,\"acceleration_x\":%.9g,"
                     "\"acceleration_y\":%.9g,\"speed\":%.9g,\"angle\":%.9g,"
                     "\"curve_speed_acceleration\":%.9g,\"curve_angular_velocity\":%.9g,"
                     "\"turn_speed\":%.9g,\"direction_rotation\":%.9g,"
                     "\"timer\":%d,\"timer_float\":%.9g,\"acceleration_duration\":%d,"
                     "\"direction_interval\":%d,\"direction_num_times\":%d,"
                     "\"direction_max_times\":%d}",
                     first ? "" : ",", bullet.pos.x, bullet.pos.y, bullet.velocity.x, bullet.velocity.y,
                     bullet.sprites.grazeSize.x / 2.0f, bullet.sprites.grazeSize.y / 2.0f,
                     spriteWidth / 2.0f, spriteHeight / 2.0f, bullet.state, bullet.exFlags,
                     bullet.ex4Acceleration.x, bullet.ex4Acceleration.y, bullet.speed, bullet.angle,
                     bullet.ex5Float0, bullet.ex5Float1, bullet.dirChangeSpeed, bullet.dirChangeRotation,
                     bullet.timer.current, bullet.timer.AsFramesFloat(), bullet.ex5Int0,
                     bullet.dirChangeInterval, bullet.dirChangeNumTimes, bullet.dirChangeMaxTimes);
        first = false;
    }
    std::fprintf(this->traceFile, "],\"lasers\":[");
    first = true;
    for (u32 laserIndex = 0;
         laserIndex < sizeof(g_BulletManager.lasers) / sizeof(g_BulletManager.lasers[0]);
         laserIndex++)
    {
        const Laser &laser = g_BulletManager.lasers[laserIndex];
        if (!laser.inUse)
        {
            continue;
        }
        const bool angleTracked = this->observedLaserAngleTracked[laserIndex];
        const bool angleInitialized = this->observedLaserAngleInitialized[laserIndex];
        const f32 angularVelocity = this->observedLaserAngularVelocities[laserIndex];
        std::fprintf(this->traceFile,
                     "%s{\"slot\":%u,\"x\":%.9g,\"y\":%.9g,\"angle\":%.9g,\"start\":%.9g,"
                     "\"end\":%.9g,\"start_length\":%.9g,\"width\":%.9g,\"speed\":%.9g,"
                     "\"start_time\":%d,\"graze_delay\":%d,\"duration\":%d,"
                     "\"end_time\":%d,\"graze_interval\":%d,\"timer\":%d,"
                     "\"flags\":%u,\"state\":%u,\"angular_velocity\":%.9g,"
                     "\"angle_tracked\":%s,\"angle_initialized\":%s}",
                     first ? "" : ",", laserIndex, laser.pos.x, laser.pos.y, laser.angle, laser.startOffset,
                     laser.endOffset, laser.startLength, laser.width, laser.speed, laser.startTime,
                     laser.grazeDelay, laser.duration, laser.endTime, laser.grazeInterval,
                     laser.timer.current, laser.flags, laser.state, angularVelocity,
                     angleTracked ? "true" : "false", angleInitialized ? "true" : "false");
        first = false;
    }
    std::fprintf(this->traceFile, "],\"enemies\":[");
    first = true;
    for (u32 enemyIndex = 0;
         enemyIndex < sizeof(g_EnemyManager.enemies) / sizeof(g_EnemyManager.enemies[0]);
         enemyIndex++)
    {
        const Enemy &enemy = g_EnemyManager.enemies[enemyIndex];
        if (!enemy.flags.active)
        {
            continue;
        }
        std::fprintf(this->traceFile,
                     "%s{\"slot\":%u,\"x\":%.9g,\"y\":%.9g,\"vx\":%.9g,\"vy\":%.9g,"
                     "\"axis_vx\":%.9g,\"axis_vy\":%.9g,\"angle\":%.9g,"
                     "\"angular_velocity\":%.9g,\"speed\":%.9g,\"acceleration\":%.9g,"
                     "\"movement_mode\":%u,\"movement_ease\":%u,\"invert_x\":%s,"
                     "\"move_interp_x\":%.9g,\"move_interp_y\":%.9g,"
                     "\"move_start_x\":%.9g,\"move_start_y\":%.9g,"
                     "\"move_timer\":%d,\"move_timer_float\":%.9g,"
                     "\"move_start_time\":%d,"
                     "\"hitbox_width\":%.9g,\"hitbox_height\":%.9g,\"life\":%d,"
                     "\"boss\":%s,\"boss_id\":%u,\"contact_active\":%s,"
                     "\"ecl_sub\":%u,\"ecl_time\":%d,"
                     "\"life_callback_sub\":%d,\"timer_callback_sub\":%d}",
                     first ? "" : ",", enemyIndex, enemy.position.x, enemy.position.y,
                     enemy.flags.unk4 ? -enemy.axisSpeed.x : enemy.axisSpeed.x, enemy.axisSpeed.y,
                     enemy.axisSpeed.x, enemy.axisSpeed.y, enemy.angle, enemy.angularVelocity,
                     enemy.speed, enemy.acceleration, enemy.flags.unk1, enemy.flags.unk2,
                     enemy.flags.unk4 ? "true" : "false", enemy.moveInterp.x, enemy.moveInterp.y,
                     enemy.moveInterpStartPos.x, enemy.moveInterpStartPos.y,
                     enemy.moveInterpTimer.current, enemy.moveInterpTimer.AsFramesFloat(),
                     enemy.moveInterpStartTime,
                     enemy.hitboxDimensions.x / 1.5f, enemy.hitboxDimensions.y / 1.5f, enemy.life,
                     enemy.flags.isBoss ? "true" : "false",
                     enemy.bossId,
                     (enemy.flags.unk8 && !enemy.flags.unk15 && enemy.flags.unk7 && enemy.flags.unk6)
                         ? "true"
                         : "false",
                     enemy.currentContext.subId, enemy.currentContext.time.current,
                     enemy.lifeCallbackSub, enemy.timerCallbackSub);
        first = false;
    }
    std::fprintf(this->traceFile, "]}\n");
    std::fflush(this->traceFile);
}

bool HeadlessRuntime::AdvanceTick()
{
    this->ticks++;
    return this->maxTicks != 0 && this->ticks >= this->maxTicks;
}
