#include "Game.h"
#include "Camera.h"
#include "Input.h"
#include "Targeting.h"
#include "Safety.h"
#include "Overlay.h"
#include "Navigator.h"

namespace ControllerSupport::Overlay {
    int ActiveLayer(const XINPUT_GAMEPAD& pad) {
        const bool lt = pad.bLeftTrigger > TriggerThreshold;
        const bool rt = pad.bRightTrigger > TriggerThreshold;
        if (lt && rt) return LTRT;
        const bool lb = (pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0;
        const bool rb = (pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
        if (lt && rb) return LTRB;
        if (lb && rt) return LBRT;
        if (lb && rb) return LBRB;
        if (lt) return LT;
        if (rt) return RT;
        if (pad.wButtons & XINPUT_GAMEPAD_LEFT_SHOULDER) return LB;
        if (pad.wButtons & XINPUT_GAMEPAD_RIGHT_SHOULDER) return RB;
        return Base;
    }

    bool GridLayout() {
        return GridMode;
    }

    void DestroyGridParts() {
        if (GridFrame) Detach(GridFrame);
        GridFrame = nullptr;
        for (TEWCustomPanelWidget*& board : GridBoards) {
            if (board) Detach(board);
            board = nullptr;
        }
    }

    void BuildGridBoards(TLBSWidget* root, const int16_t width, const int16_t height) {
        for (int block = 0; block < 2; block++) {
            const int16_t blockWidth = GridLabel + 8 * GridStep;
            const auto left = static_cast<int16_t>(width / 2 - blockWidth - GridGap / 2 + block * (blockWidth + GridGap) - GridPad);
            const auto top = static_cast<int16_t>(height - GridBottom - GridSplit * GridStep - GridHeader - GridPad);
            const auto rows = static_cast<int16_t>(block ? LayerCount - GridSplit : GridSplit);
            const auto boardWidth = static_cast<int16_t>(blockWidth + 2 * GridPad);
            const auto boardHeight = static_cast<int16_t>(GridHeader + rows * GridStep + 2 * GridPad);
            if ((GridBoards[block] = Navigator::AddBoard(root, boardWidth, boardHeight))) {
                GridBoards[block]->rect = {left, top, static_cast<int16_t>(left + boardWidth), static_cast<int16_t>(top + boardHeight)};
                GridBoards[block]->isVisible = false;
            }
        }
    }

    void BuildBars(TLBSWidget* root, const int16_t width, const int16_t height) {
        LoadImages();
        DestroyGridParts();
        if (AppliedGridMode) BuildGridBoards(root, width, height);
        for (int layer = 0; layer < LayerCount; layer++) {
            int row = -1;
            for (int r = 0; AppliedGridMode && r < LayerCount; r++) if (GridRows[r] == layer) row = r;
            const bool spread = EditMode && !AppliedGridMode;
            Build(Panels[layer], root, LayerGlyphs[layer], layer, spread ? EditLift[layer] : 0, spread ? EditShift[layer] : 0,
                  Bindings[layer], row);
        }
        if (EditMode && Panels[RB].container) {
            int16_t right = 0;
            for (const Panel& panel : Panels) {
                if (panel.container) right = std::max(right, panel.container->rect.right);
            }
            BuildPalette(root, static_cast<int16_t>(right - PanelSpill));
            BuildEditBoard(root);
        }
    }

    struct NextLayers {
        int left;
        int right;
    };

    NextLayers NextFrom(const int layer) {
        switch (layer) {
            case Base: return {LT, RT};
            case LT: return {LTRT, LTRB};
            case RT: return {LTRT, LBRT};
            case LB: return {LBRT, LBRB};
            case RB: return {LTRB, LBRB};
            default: return {-1, -1};
        }
    }

    void ShowPeekBars(const TLBSWidget* root, const int active) {
        const auto [left, right] = NextFrom(active);
        for (int layer = 0; layer < LayerCount; layer++) {
            const int place = active < 0 ? -1 : layer == active ? Full : layer == left ? PeekLeft : layer == right ? PeekRight : -1;
            if (place >= 0) LayOut(Panels[layer], root, place);
            Show(Panels[layer], place >= 0, Bindings[layer]);
        }
    }

    void ShowBars(TLBSWidget* root, const int active) {
        if (AppliedPeekMode && !EditMode) {
            ShowPeekBars(root, active);
            return;
        }
        const bool any = EditMode || active >= 0;
        for (int layer = 0; layer < LayerCount; layer++) {
            Show(Panels[layer], EditMode || (active >= 0 && (AppliedGridMode || layer == active)), Bindings[layer]);
        }
        for (TEWCustomPanelWidget* board : GridBoards) {
            if (board && board->isVisible != any) board->isVisible = any;
        }
        if (!AppliedGridMode) return;
        if (!GridFrame) GridFrame = AddFrame(root);
        const Panel* row = !EditMode && active >= 0 ? &Panels[active] : nullptr;
        if (GridFrame && row && row->container) {
            Rect span = row->slots[0].rect;
            for (const SlotView& slot : row->slots) {
                span.left = std::min(span.left, slot.rect.left);
                span.right = std::max(span.right, slot.rect.right);
            }
            const Rect frame{static_cast<int16_t>(span.left - 6), static_cast<int16_t>(span.top - 6),
                             static_cast<int16_t>(span.right + 6), static_cast<int16_t>(span.bottom + 6)};
            if (frame.left != GridFrame->rect.left || frame.top != GridFrame->rect.top || !GridFrame->isVisible) {
                PlaceFrame(GridFrame, frame);
                GridFrame->isVisible = true;
                GridFrame->BubbleUp();
            }
        } else if (GridFrame && GridFrame->isVisible) {
            GridFrame->isVisible = false;
        }
    }

    void Update(TLBSWidget* root, const bool padActive, const XINPUT_GAMEPAD& pad, const int32_t mouseX, const int32_t mouseY) {
        if (!root || !root->childrenList) return;
        const auto width = static_cast<int16_t>(root->rect.right - root->rect.left);
        const auto height = static_cast<int16_t>(root->rect.bottom - root->rect.top);
        const bool peek = PeekMode && !GridLayout();
        if (root != AttachedRoot || EditMode != AppliedEditMode || GridLayout() != AppliedGridMode || peek != AppliedPeekMode
            || width != BuiltWidth || height != BuiltHeight) {
            AppliedGridMode = GridLayout();
            AppliedPeekMode = peek;
            BuiltWidth = width;
            BuiltHeight = height;
            DestroyHint();
            DestroyPalette();
            if (root == AttachedRoot) {
                for (Panel& panel : Panels) Destroy(panel);
            } else {
                for (Panel& panel : Panels) panel = {};
                for (auto& layer : Bindings) for (Binding& binding : layer) binding = {};
                RequestLoad();
            }
            AttachedRoot = root;
            AppliedEditMode = EditMode;
            BuildBars(root, width, height);
        }
        const bool barsInUse = padActive || EditMode || Casting.active;
        static DWORD nextTrack = 0;
        if (barsInUse || static_cast<int32_t>(GetTickCount() - nextTrack) >= 0) {
            TrackCharacter(root);
            nextTrack = GetTickCount() + 500;
        }
        UpdateLoad(root);
        StepCast();
        if (barsInUse) {
            LinkRecasts(root);
            ResolveSkills(root);
            ShowMotions(root);
            ShowBarSkills(root);
            SyncCooldowns(root);
        }
        UpdateHint(root, padActive && !EditMode && !AppliedGridMode);
        UpdateEditHint(root, mouseX, mouseY);
        if (EditMode) {
            WatchDrag(root, mouseX, mouseY);
            WatchPaletteDrag(root, mouseX, mouseY);
            WatchRightClick(mouseX, mouseY);
            ShowBars(root, -1);
            return;
        }
        int active = padActive ? ActiveLayer(pad) : -1;
        if (Casting.active) active = Casting.layer;
        ShowBars(root, active);
        UpdateGlow(active, pad);
    }

    void HideAll(TLBSWidget* root) {
        if (!AttachedRoot) return;
        UpdateHint(root, false);
        HideEditHint();
        for (Panel& panel : Panels) {
            if (!panel.shown || !panel.container) continue;
            panel.shown = false;
            panel.container->isVisible = false;
        }
        for (TEWCustomPanelWidget* board : GridBoards) {
            if (board && board->isVisible) board->isVisible = false;
        }
        if (GridFrame && GridFrame->isVisible) GridFrame->isVisible = false;
    }
}
