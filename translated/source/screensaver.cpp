// The TV doesn't notice phones and controllers, so its screen saver would start while people play. It asks apps first, and this one refuses
// for as long as someone pressed something in the last two minutes
#ifdef __WEBOS__
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <webos-helpers/libhelpers.h>
#include "screensaver.h"

#define POWER "luna://com.webos.service.tvpower/power/"
static const int64_t REST = 120000;
static std::atomic<int64_t> lastPlayed{ -REST };
static decltype(&HLunaServiceCall) call;
static decltype(&HLunaServiceMessage) textOf;
static std::string name;

static int64_t milliseconds() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

static bool answered(LSHandle *, LSMessage *, void *) { return true; }
static bool asked(LSHandle *, LSMessage *message, void *) {
    static HContext context;
    const char *const text = textOf(message), *const field = text ? strstr(text, "\"timestamp\"") : nullptr;
    if (!field) return true; // The answer to registering
    const char *value = field + 11;
    value += strspn(value, ": ");
    const std::string timestamp(value, *value == '"' ? strcspn(value + 1, "\"") + 2 : strcspn(value, ",} "));
    const bool playing = milliseconds() - lastPlayed < REST;
    const std::string answer = "{\"clientName\":\"" + name + "\",\"ack\":" + (playing ? "false" : "true") + ",\"timestamp\":" + timestamp + "}";
    context.pub = 1, context.callback = answered;
    const int failed = call(POWER "responseScreenSaverRequest", answer.c_str(), &context);
    fprintf(stderr, "Screen saver: %s%s\n", playing ? "not now" : "go ahead", failed ? ", but the TV didn't take the answer" : "");
    return true;
}

void startScreensaver() {
    static HContext context;
    void *const helpers = dlopen("libhelpers.so.2", RTLD_NOW);
    if (!helpers) return;
    call = (decltype(call))dlsym(helpers, "HLunaServiceCall");
    textOf = (decltype(textOf))dlsym(helpers, "HLunaServiceMessage");
    if (!call || !textOf) return;
    // A new name at every start: the TV remembers old ones, and never asks a second app with the same
    const char *const app = getenv("APPID");
    name = std::string(app ? app : "org.reunited.fourswords") + "." + std::to_string(std::chrono::system_clock::now().time_since_epoch().count());
    context.pub = 1, context.multiple = 1, context.callback = asked;
    const std::string request = "{\"clientName\":\"" + name + "\",\"subscribe\":true}";
    if (call(POWER "registerScreenSaverRequest", request.c_str(), &context)) fprintf(stderr, "Screen saver: the TV won't ask\n");
}
void someonePlays() { lastPlayed = milliseconds(); }
#endif
