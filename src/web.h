// Setup from a phone. The server and the tablet's own network exist only while asked for.
#pragma once
#include <stdint.h>

namespace web {

enum class Closed { No, Idle, WrongPins };

struct Info {
    bool running;
    Closed closed;
    char name[16], password[12], pin[5];
    char ownIp[16], homeIp[16];  // on the tablet's network, and on the home one if joined
    bool saved;                  // the phone has changed something
};

void begin();
void want(bool open);  // call every frame with whether the setup screen is showing
void restart();        // after it closed itself
Info info();
uint32_t revision();
void forgetTestData();  // what the test script adds

}  // namespace web
