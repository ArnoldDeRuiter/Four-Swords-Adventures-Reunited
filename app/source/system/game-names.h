// Where some functions and variables of the game are on a GameCube. Most names come from fsa-decomp
#pragma once
#include <cstdint>
namespace at {
    enum : uint32_t {
        // The system library
        OSInit = 0x8003FAC4,
        OSDisableScheduler = 0x80045254,
        OSEnableScheduler = 0x80045294,
        __OSReschedule = 0x800457B0,
        OSSleepThread = 0x8004613C,
        OSWakeupThread = 0x80046228,
        DecrementerExceptionCallback = 0x80040738,
        OSExceptionTable = 0x8053A3F4,
        __init_user = 0x80046804,
        idleContext = 0x804B5548, // The current context while no thread runs
        RunQueueBits = 0x8053A488, // Which priorities have a thread ready
        __VIRetraceHandler = 0x8004B7DC,
        __ARHandler = 0x8005007C,
        __AIDHandler = 0x8004FAF0,
        GXFinishInterruptHandler = 0x8005C0D8,
        // The link to the GBAs
        __GBA = 0x804B9BA0,
        __GBAX01 = 0x80075D94,
        controllerOf = 0x8008E328, // Our names, also the next
        afterAskingForFormation = 0x8024AF2C,
        gbaChannels = 0x804DB798, // The game's record of each player's GBA, 0xE0 bytes each
        // The graphics library
        GXInitTexObjCI = 0x8005D92C,
        GXLoadTexObj = 0x8005DC74,
        GXInitTlutObj = 0x8005DCC8,
        GXLoadTlut = 0x8005DD00,
        GXBegin = 0x8005C24C,
        __GXData = 0x8053B348,
        __GXSetSUTexRegs = 0x8005DFD4,
        __GXUpdateBPMask = 0x8005E988,
        __GXSetGenMode = 0x8005C4E4,
        __GXSetVCD = 0x8005A958,
        __GXSetVAT = 0x8005B290,
        __GXCalculateVLim = 0x8005AA14,
        __GXSendFlushPrim = 0x8005C31C,
        // The game itself
        Dsp_Running_Start = 0x8003A500,
        soundWritten = 0x8053A2E4, // Which of its three blocks of sound is being mixed, and which was played last
        soundPlayed = 0x8053A2E8,
        main = 0x801344C0,
        setMapMatrix = 0x8013B3CC,
        mapMatrixOwner = 0x8053AB10, // Our names
        paletteNames = 0x8046F9F0,
        startStage = 0x8013665C,
        stageOwner = 0x8053AAF8,
        playerPosition = 0x8023E724,
        players = 0x8053AC90, // Where the list of the four Links is, once a level began
        settings = 0x80529DEC, // Of the game's own options
    };
}
