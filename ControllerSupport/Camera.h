#pragma once
#include "Game.h"

namespace ControllerSupport {
    constexpr int DefaultLeftDeadzone = 24;
    constexpr int DefaultRightDeadzone = 27;
    constexpr int DefaultTriggerThreshold = 12;

    inline float LeftStickDeadzone = 7849.0f;
    inline float RightStickDeadzone = 8689.0f;
    inline BYTE TriggerThreshold = XINPUT_GAMEPAD_TRIGGER_THRESHOLD;

    inline void SetDeadzones(const int LeftPercent, const int RightPercent, const int TriggerPercent) {
        LeftStickDeadzone = 32767.0f * LeftPercent / 100.0f;
        RightStickDeadzone = 32767.0f * RightPercent / 100.0f;
        TriggerThreshold = static_cast<BYTE>(255 * TriggerPercent / 100);
    }

    inline float HorizontalCameraSpeed = 2.5f;
    inline float VerticalCameraSpeed = 0.8f;
    inline bool InvertHorizontalCamera = false;
    inline bool InvertVerticalCamera = false;

    inline bool CameraRelativeMovement = true;
    inline float ForwardYaw = 0.0f;
    inline bool FlipMovementRotation = true;

    inline bool DirectCamera = true;

    void ReadStick(const SHORT RawX, const SHORT RawY, const float Deadzone, float& OutX, float& OutY);
    void SetAngle(TLBSRotDamper* damper, float angle);
    void RotateDirect(TLBSRotDamper* damper, float delta);
    float CameraYaw();
    void UpdateCamera(const float DeltaSeconds, const TLBSWidget* root);
}
