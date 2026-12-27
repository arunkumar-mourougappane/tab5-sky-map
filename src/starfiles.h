// Fetching newer star and deep-sky files from this project's release on GitHub.
#pragma once
#include <stdint.h>

namespace starfiles {

enum class State { Idle, Working, Current, Installed, NoWifi, NoCard, Failed, Damaged };
struct Status {
    State state;
    int percent;  // of what is being downloaded
};

void finishInstall();  // call once the card is mounted, before reading the files
void begin();
void requestUpdate();
Status status();
uint32_t revision();
#ifdef SKY_CONSOLE
void spoilNextCheck();  // expect a wrong checksum, to test the refusal
#endif

}  // namespace starfiles
