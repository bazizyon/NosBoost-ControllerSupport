#include "Game.h"
#include "Camera.h"
#include "Input.h"
#include "Targeting.h"
#include "Safety.h"
#include "Overlay.h"

namespace ControllerSupport {
    void ReadStick(const SHORT RawX, const SHORT RawY, const float Deadzone, float& OutX, float& OutY) {
        const float X = RawX;
        const float Y = RawY;
        const float Magnitude = std::sqrt(X * X + Y * Y);
        if (Magnitude <= Deadzone) {
            OutX = OutY = 0.0f;
            return;
        }
        const float Scaled = std::min((Magnitude - Deadzone) / (32767.0f - Deadzone), 1.0f);
        const float Curved = Scaled * Scaled;
        OutX = X / Magnitude * Curved;
        OutY = Y / Magnitude * Curved;
    }

    void SetAngle(TLBSRotDamper* damper, float angle) {
        if (!damper) {
            return;
        }
        const float Lower = damper->min;
        const float Upper = damper->max;
        if (Lower != 0.0f || Upper != 0.0f) {
            angle = std::clamp(angle, Lower, Upper);
        } else {
            angle = std::remainder(angle, 6.28318530718f);
        }
        damper->startAngle = angle;
        damper->currentAngle = angle;
        damper->goal = angle;
        damper->distance = 0.0f;
        damper->direction = 0;
        damper->hasNewGoal = false;
    }

    void RotateDirect(TLBSRotDamper* damper, float delta) {
        if (!damper) {
            return;
        }
        constexpr float Nudge = 0.0001f;
        const float Current = damper->currentAngle;
        SetAngle(damper, Current + delta - Nudge);
        RotateBy(damper, Nudge);
    }

    float CameraYaw() {
        TSceneManager* Scene = GetSceneManager();
        if (!Scene || !Scene->camera || !Scene->camera->VerticalRotDamper) {
            return 0.0f;
        }
        // The SDK has the two damper names swapped: VerticalRotDamper is the horizontal one.
        const TLBSRotDamper* damper = Scene->camera->VerticalRotDamper;
        return damper->def + damper->currentAngle;
    }

    void UpdateCamera(const float DeltaSeconds, const TLBSWidget* root) {
        float StickX, StickY;
        ReadStick(PadState.Gamepad.sThumbRX, PadState.Gamepad.sThumbRY, RightStickDeadzone, StickX, StickY);
        if (StickX == 0.0f && StickY == 0.0f) {
            return;
        }
        TSceneManager* Scene = GetSceneManager();
        const TLBSWidget* navi = FindNaviWidget(root);
        if (!Scene || !Scene->camera || !navi) {
            return;
        }
        auto* naviWidget = reinterpret_cast<TNaviWidget*>(const_cast<TLBSWidget*>(navi));
        if (naviWidget->busy != 0) {
            return;
        }
        naviWidget->dragging = 0;
        Scene->rotateInputLast = Scene->rotateInput;
        Scene->rotateInput = 0;
        const float Horizontal = StickX * HorizontalCameraSpeed * DeltaSeconds * (InvertHorizontalCamera ? -1.0f : 1.0f);
        const float Vertical = -StickY * VerticalCameraSpeed * DeltaSeconds * (InvertVerticalCamera ? -1.0f : 1.0f);
        const auto Rotate = DirectCamera ? RotateDirect : RotateBy;
        if (Horizontal != 0.0f) Rotate(Scene->camera->VerticalRotDamper, Horizontal);
        if (Vertical != 0.0f) Rotate(Scene->camera->HorizontalRotDamper, Vertical);
    }
}
