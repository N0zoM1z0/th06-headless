#pragma once

#include "inttypes.hpp"

#include <cstdio>
#include <vector>

struct Bullet;
struct Laser;

struct HeadlessBulletBirth
{
    u32 slot;
    f32 x;
    f32 y;
    f32 vx;
    f32 vy;
    f32 halfWidth;
    f32 halfHeight;
    f32 speed;
    f32 angle;
    i32 timer;
    u16 state;
    u16 exFlags;
};

struct HeadlessLaserBirth
{
    u32 slot;
    f32 x;
    f32 y;
    f32 angle;
    f32 startOffset;
    f32 endOffset;
    f32 startLength;
    f32 width;
    f32 speed;
    i32 startTime;
    i32 grazeDelay;
    i32 duration;
    i32 endTime;
    i32 grazeInterval;
    i32 timer;
    u16 flags;
    u8 state;
};

struct HeadlessHitEvent
{
    bool valid;
    u8 kind;
    u32 slot;
    f32 centerX;
    f32 centerY;
    f32 halfWidth;
    f32 halfHeight;
    f32 originX;
    f32 originY;
    f32 angle;
    i32 timer;
    u16 state;
    u16 flags;
    i32 eclTime;
    i32 eclSub;
};

struct HeadlessDialogueInputSegment
{
    u64 startTick;
    u64 endTick;
    u16 input;
};

struct HeadlessRuntime
{
    bool enabled = false;
    bool seedProvided = false;
    u16 seed = 0;
    u16 actualSeed = 0;
    bool stageRngSeedProvided = false;
    u16 stageRngSeed = 0;
    u64 maxTicks = 0;
    u64 ticks = 0;
    u64 forkserverCheckpointTick = 0;
    i32 practiceStage = 0;
    i32 difficulty = 1;
    i32 character = 0;
    i32 shotType = 0;
    bool autoShoot = false;
    bool autoShootAfterTickProvided = false;
    u64 autoShootAfterTick = 0;
    bool retailDialogueControl = false;
    bool retailDialogueControlAfterTickProvided = false;
    u64 retailDialogueControlAfterTick = 0;
    const char *retailDialogueInputsPath = NULL;
    std::vector<HeadlessDialogueInputSegment> retailDialogueInputs;
    u64 retailDialogueInputIndex = 0;
    bool dialogueWasActive = false;
    bool dialogueWasUnskippable = false;
    u64 dialoguePulseTick = 0;
    bool stepMode = false;
    bool forkserverMode = false;
    bool forkserverChild = false;
    bool traceFinalOnly = false;
    bool continueAfterHit = false;
    const char *actionsPath = NULL;
    const char *tracePath = NULL;
    FILE *actionsFile = NULL;
    FILE *traceFile = NULL;
    bool ownsActionsFile = false;
    bool ownsTraceFile = false;
    u64 actionRepeatsRemaining = 0;
    u16 repeatedAction = 0;
    bool inputReady = false;
    bool inputError = false;
    f32 previousLaserAngles[64] = {};
    bool previousLaserActive[64] = {};
    f32 observedLaserAngularVelocities[64] = {};
    bool observedLaserAngleTracked[64] = {};
    bool observedLaserAngleInitialized[64] = {};
    u64 laserHistoryTick = 0;
    bool laserHistoryInitialized = false;
    HeadlessBulletBirth bulletBirths[640] = {};
    HeadlessLaserBirth laserBirths[64] = {};
    u32 bulletBirthCount = 0;
    u32 laserBirthCount = 0;
    HeadlessHitEvent hitEvent = {};

    bool ParseArguments(int argc, char *argv[]);
    void ConfigureEnvironment() const;
    bool InitializeIo();
    bool LoadRetailDialogueInputs();
    void CloseIo();
    void ConfigureDirectPractice();
    u16 ApplyRetailDialogueControl(u16 movement, bool shoot);
    u16 NextInput();
    void WriteState(const char *terminalReason);
    bool ShouldStopForHit() const;
    bool ShouldStopForStageClear() const;
    void BeginTick();
    void RecordBulletBirth(u32 slot, const Bullet &bullet);
    void RecordLaserBirth(u32 slot, const Laser &laser);
    void RecordBulletHit(u32 slot, const Bullet &bullet);
    void RecordLaserHit(u32 slot, const Laser &laser, f32 centerX, f32 centerY,
                        f32 halfWidth, f32 halfHeight);
    void RecordContactHitGeometry(f32 centerX, f32 centerY, f32 halfWidth, f32 halfHeight);
    void RecordLaserHitGeometry(f32 centerX, f32 centerY, f32 halfWidth, f32 halfHeight,
                                f32 originX, f32 originY, f32 angle);
    void RecordEnemyHit(u32 slot, f32 centerX, f32 centerY,
                        f32 halfWidth, f32 halfHeight, i32 eclTime, u16 eclSub);
    bool AdvanceTick();
    bool EnterForkserverChild();
};

extern HeadlessRuntime g_HeadlessRuntime;
