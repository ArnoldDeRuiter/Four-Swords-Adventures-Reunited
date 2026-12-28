// Where some functions and variables of the game are on a GameCube. Most names come from fsa-decomp
#pragma once
#include <cstdint>
#ifdef GAME_PAL
#define AT(us, pal) pal
#else
#define AT(us, pal) us
#endif
namespace at {
    enum : uint32_t {
        // The system library
        OSInit = AT(0x8003FAC4, 0x8003FAFC),
        OSDisableScheduler = AT(0x80045254, 0x80045EE4),
        OSEnableScheduler = AT(0x80045294, 0x80045F24),
        __OSReschedule = AT(0x800457B0, 0x80046440),
        OSSleepThread = AT(0x8004613C, 0x80046DCC),
        OSWakeupThread = AT(0x80046228, 0x80046EB8),
        DecrementerExceptionCallback = AT(0x80040738, 0x80040878),
        OSExceptionTable = AT(0x8053A3F4, 0x80557734),
        __init_user = AT(0x80046804, 0x80047494),
        idleContext = AT(0x804B5548, 0x804D2868), // The current context while no thread runs
        RunQueueBits = AT(0x8053A488, 0x805577D0), // Which priorities have a thread ready
        __VIRetraceHandler = AT(0x8004B7DC, 0x8004C380),
        __ARHandler = AT(0x8005007C, 0x80050BE4),
        __AIDHandler = AT(0x8004FAF0, 0x80050658),
        GXFinishInterruptHandler = AT(0x8005C0D8, 0x8005CC40),
        // The link to the GBAs
        __GBA = AT(0x804B9BA0, 0x804D6EC0),
        __GBAX01 = AT(0x80075D94, 0x80076920),
        controllerOf = AT(0x8008E328, 0x8008EEB4), // Our names, also the next
        afterAskingForFormation = AT(0x8024AF2C, 0x802514DC),
        gbaChannels = AT(0x804DB798, 0x804F8AB8), // The game's record of each player's GBA, 0xE0 bytes each
        // The graphics library
        GXInitTexObjCI = AT(0x8005D92C, 0x8005E494),
        GXLoadTexObj = AT(0x8005DC74, 0x8005E7DC),
        GXInitTlutObj = AT(0x8005DCC8, 0x8005E830),
        GXLoadTlut = AT(0x8005DD00, 0x8005E868),
        GXBegin = AT(0x8005C24C, 0x8005CDB4),
        __GXData = AT(0x8053B348, 0x80558688),
        __GXSetSUTexRegs = AT(0x8005DFD4, 0x8005EB3C),
        __GXUpdateBPMask = AT(0x8005E988, 0x8005F4F0),
        __GXSetGenMode = AT(0x8005C4E4, 0x8005D04C),
        __GXSetVCD = AT(0x8005A958, 0x8005B4C0),
        __GXSetVAT = AT(0x8005B290, 0x8005BDF8),
        __GXCalculateVLim = AT(0x8005AA14, 0x8005B57C),
        __GXSendFlushPrim = AT(0x8005C31C, 0x8005CE84),
        // The game itself
        Dsp_Running_Start = AT(0x8003A500, 0x8003A660),
        soundWritten = AT(0x8053A2E4, 0x80557624), // Which of its three blocks of sound is being mixed, and which was played last
        soundPlayed = AT(0x8053A2E8, 0x80557628),
        main = AT(0x801344C0, 0x80138BB8),
        setMapMatrix = AT(0x8013B3CC, 0x80140F70),
        mapMatrixOwner = AT(0x8053AB10, 0x80557E58), // Our names
        paletteNames = AT(0x8046F9F0, 0x8048AA58),
        startStage = AT(0x8013665C, 0x8013B464),
        stageOwner = AT(0x8053AAF8, 0x80557E40),
        playerPosition = AT(0x8023E724, 0x80244CD4),
        players = AT(0x8053AC90, 0x80557FD8), // Where the list of the four Links is, once a level began
        // The game's program: its code, its data, and where memory after its variables begins
        codeStart = 0x80003100,
        dataStart = AT(0x8045BD00, 0x804764C0),
        dataEnd = AT(0x80544000, 0x80561700),
        allocated = AT(0x80543FE8, 0x80561610),
        firstStack = AT(0x80553F60, 0x80571600),
        settings = AT(0x80529DEC, 0x8054540C), // Of the game's own options
        rumbleSetting = AT(0x246, 0x24B), // Its place in them
#ifdef GAME_PAL
        picture50 = 0x804A52F4, // The settings for a TV of 50 Hz, and for one of 60 Hz
        picture60 = 0x804A5330,
        askedForHertz = 0x23D, // Among the settings: how far its question for 50 or 60 Hz is, and two that go with it
        hertzAnswered = 0x23C,
        hertzChosen = 0x22A,
#endif
    };
}
