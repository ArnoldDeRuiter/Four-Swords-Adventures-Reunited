#include "log.h"
#include "folder.h"
#include "system.h"
#include <cstdarg>
#include <cstdio>
#include <coreinit/time.h>
#include <coreinit/thread.h>
#include <whb/log.h>

static const int LINE = 400;
static OSThread *gameThread = nullptr;

void startLog() { gameThread = OSGetCurrentThread(); }

static void writeLine(const char *text) {
    // Closed after every line, so that a crash can't lose any
    static bool started = false;
    if (FILE *log = fopen(APP_FOLDER "boot-log.txt", started ? "a" : "w")) {
        fprintf(log, "%s\n", text);
        fclose(log);
    }
    started = true;
    WHBLogPrint(text);
}

static void writeFormatted(char *line, const char *format, va_list *values) {
    vsnprintf(line, LINE, format, *values);
    writeLine(line);
}

static bool onOwnStack() {
    uint32_t stack;
    asm volatile("mr %0,1" : "=r"(stack));
    return !hostStack || (stack <= (uint32_t)hostStack + 0x1000 && stack > (uint32_t)hostStack - 0x18000);
}

void note(const char *format, ...) {
    va_list values;
    va_start(values, format);
    if (gameThread && OSGetCurrentThread() != gameThread) {
        char line[LINE]; // Another of our threads, which has its own stack
        writeFormatted(line, format, &values);
    }
    else {
        static char line[LINE];
        if (onOwnStack()) writeFormatted(line, format, &values);
        else onOurStack(writeFormatted, line, format, &values);
    }
    va_end(values);
}

void noteStep(const char *step) {
    static bool started = false;
    if (FILE *f = fopen(APP_FOLDER "start-steps.txt", started ? "a" : "w")) {
        fprintf(f, "%s\n", step);
        fclose(f);
    }
    started = true;
}

void waitForEnd(OSThread *thread, const char *name, int seconds) {
    // Looks now and then instead of only joining: a thread that waits to join can't be suspended, and the reports do that
    if (!thread) return;
    const OSTime from = OSGetTime();
    while (!OSIsThreadTerminated(thread)) {
        if (OSGetTime() - from > (OSTime)OSSecondsToTicks(seconds)) {
            // With what it's doing: state 1 ready, 2 running, 4 waiting
            char step[160];
            const OSContext &c = thread->context;
            snprintf(step, sizeof(step), "  DIDN'T END: %s, state %d suspended %d at %08x from %08x stack %08x", name, (int)thread->state,
                (int)thread->suspendCounter, (unsigned)c.srr0, (unsigned)c.lr, (unsigned)c.gpr[1]);
            noteStep(step);
            return;
        }
        OSSleepTicks(OSMillisecondsToTicks(2));
    }
    OSJoinThread(thread, nullptr);
}
