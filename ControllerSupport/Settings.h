#pragma once
#include "Game.h"

namespace ControllerSupport {
    extern bool StandStill;
    extern char Commands[2][128];
    void LoadCommands();
    void SaveCommand(int i);
}

namespace ControllerSupport::Settings {
    void Load();
    void Toggle();
    void Tick(TLBSWidget* root, const TickContext& context);
    void Destroy();
}
