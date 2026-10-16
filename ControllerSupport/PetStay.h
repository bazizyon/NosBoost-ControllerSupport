#pragma once
#include "Game.h"

namespace ControllerSupport::PetStay {
    inline bool Enabled = true;

    void Arm();
    void Disarm();
    void Update(const TLBSWidget* root);
}
