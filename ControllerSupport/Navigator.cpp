#include "Game.h"
#include "Camera.h"
#include "Input.h"
#include "Overlay.h"
#include "Navigator.h"
#include "Keyboard.h"

namespace ControllerSupport::Navigator {
    int FrameImage = 0;
    int ScreenWidth = 32767, ScreenHeight = 32767;
    uint16_t FrameSize = 0;

    bool IsA(const TLBSWidget* widget, const char* name) {
        uintptr_t vmt = widget ? widget->vTable : 0;
        const size_t length = strlen(name);
        while (vmt) {
            const auto* className = *reinterpret_cast<const uint8_t**>(vmt - 0x2C);
            if (className && className[0] == length && memcmp(className + 1, name, length) == 0) return true;
            const uintptr_t parent = *reinterpret_cast<const uintptr_t*>(vmt - 0x24);
            vmt = parent ? *reinterpret_cast<const uintptr_t*>(parent) : 0;
        }
        return false;
    }

    bool Selectable(const TLBSWidget* widget) {
        return widget->isInteractable && widget->rect.right > widget->rect.left && widget->rect.bottom > widget->rect.top
            && (IsA(widget, "TEWCustomButtonWidget") || IsA(widget, "TEWRollOverButtonWidget") || IsA(widget, "TEWEditWidget")
                || IsA(widget, "TNTIconWidget"));
    }

    void Collect(TLBSWidget* widget, const int16_t x, const int16_t y, std::vector<Target>& out);

    void CollectWindow(TLBSWidget* window, std::vector<Target>& out) {
        if (Selectable(window)) out.push_back({window, window->rect});
        Collect(window, window->rect.left, window->rect.top, out);
    }

    // Lists draw their own rows: +0x72 rows shown, +0x86 row height, +0x98 the entries, +0xA0 the first one shown.
    // +0x76 is 0 on text-only lists. TEWListView rows (+0xC8 selected) are clicked through their window.
    void CollectRows(TLBSWidget* list, const Rect& rect, std::vector<Target>& out) {
        const auto* bytes = reinterpret_cast<const uint8_t*>(list);
        if (!bytes[0x76] && !IsA(list, "TEWListView")) return;
        const uint16_t shown = *reinterpret_cast<const uint16_t*>(bytes + 0x72);
        const uint16_t height = *reinterpret_cast<const uint16_t*>(bytes + 0x86);
        const auto* entries = *reinterpret_cast<const uint8_t* const*>(bytes + 0x98);
        const int32_t first = *reinterpret_cast<const int32_t*>(bytes + 0xA0);
        if (!entries || !height || !IsA(reinterpret_cast<const TLBSWidget*>(entries), "TStringList")) return;
        const int32_t count = *reinterpret_cast<const int32_t*>(entries + 0x14);
        const int32_t rows = std::min<int32_t>(shown, count - std::clamp<int32_t>(first, 0, count));
        for (int32_t row = 0; row < rows; row++) {
            const auto top = static_cast<int16_t>(rect.top + row * height);
            if (top + height > rect.bottom + 2) break;
            out.push_back({list, {rect.left, top, rect.right, static_cast<int16_t>(top + height)}, row});
        }
    }

    void Collect(TLBSWidget* widget, const int16_t x, const int16_t y, std::vector<Target>& out) {
        if (!widget->childrenList || !widget->childrenList->list) return;
        for (uint32_t i = 0; i < widget->childrenList->count; i++) {
            TLBSWidget* child = widget->childrenList->list[i];
            if (!child || !child->isVisible) continue;
            const Rect rect{static_cast<int16_t>(x + child->rect.left), static_cast<int16_t>(y + child->rect.top),
                            static_cast<int16_t>(x + child->rect.right), static_cast<int16_t>(y + child->rect.bottom)};
            const bool shown = rect.right > 0 && rect.bottom > 0 && rect.left < ScreenWidth && rect.top < ScreenHeight;
            if (Selectable(child) && shown) out.push_back({child, rect});
            if (IsA(child, "TEWStringListView")) CollectRows(child, rect, out);
            Collect(child, rect.left, rect.top, out);
        }
    }

    int32_t Entries(const TLBSWidget* list) {
        const auto* entries = *reinterpret_cast<const uint8_t* const*>(reinterpret_cast<const uint8_t*>(list) + 0x98);
        return entries ? *reinterpret_cast<const int32_t*>(entries + 0x14) : -1;
    }

    void MergeColumns(std::vector<Target>& targets) {
        std::vector<bool> drop(targets.size());
        for (size_t i = 0; i < targets.size(); i++) {
            Target& row = targets[i];
            if (row.row < 0 || drop[i]) continue;
            for (size_t j = i + 1; j < targets.size(); j++) {
                const Target& other = targets[j];
                if (other.row < 0 || drop[j] || other.widget->parent != row.widget->parent || other.rect.top != row.rect.top
                    || other.rect.bottom != row.rect.bottom || Entries(other.widget) != Entries(row.widget)) {
                    continue;
                }
                row.rect.left = std::min(row.rect.left, other.rect.left);
                row.rect.right = std::max(row.rect.right, other.rect.right);
                drop[j] = true;
            }
        }
        size_t kept = 0;
        for (size_t i = 0; i < targets.size(); i++) {
            if (!drop[i]) targets[kept++] = targets[i];
        }
        targets.resize(kept);
    }

    // A label or marker inside a button is a target of its own, keep only the button around it.
    void DropNested(std::vector<Target>& targets) {
        const auto area = [](const Rect& r) { return (r.right - r.left) * (r.bottom - r.top); };
        const auto inside = [](const Rect& inner, const Rect& outer) {
            return inner.left >= outer.left - 2 && inner.top >= outer.top - 2 && inner.right <= outer.right + 2
                && inner.bottom <= outer.bottom + 2;
        };
        const auto close = [&](const Rect& inner, const Rect& outer) {
            return inside(inner, outer) && area(outer) <= area(inner) * 4;
        };
        std::vector<bool> drop(targets.size());
        // List rows stay, a hover widget over a row comes and goes with the selection.
        for (size_t i = 0; i < targets.size(); i++) {
            if (targets[i].row >= 0) continue;
            for (size_t j = 0; j < targets.size() && !drop[i]; j++) {
                if (i == j || drop[j]) continue;
                const Rect& mine = targets[i].rect;
                const Rect& other = targets[j].rect;
                if (targets[j].row >= 0) drop[i] = close(mine, other) || close(other, mine);
                else if (close(mine, other)) drop[i] = area(mine) < area(other) || j < i;
            }
        }
        size_t kept = 0;
        for (size_t i = 0; i < targets.size(); i++) {
            if (!drop[i]) targets[kept++] = targets[i];
        }
        targets.resize(kept);
    }

    // Only a window that just appeared with the focus, not one already on screen that the focus falls back to.
    TLBSWidget* FocusedWindow(TLBSWidget* root) {
        TLBSWidget* focus = root->someChild;
        const bool valid = focus && focus->isVisible && focus != FindNaviWidget(root) && root->childrenList
            && root->childrenList->index_of(focus) >= 0;
        const bool appeared = valid && !ShownBefore.empty() && std::ranges::find(ShownBefore, focus) == ShownBefore.end();
        ShownBefore.clear();
        if (root->childrenList && root->childrenList->list) {
            for (uint32_t i = 0; i < root->childrenList->count; i++) {
                TLBSWidget* child = root->childrenList->list[i];
                if (child && child->isVisible) ShownBefore.push_back(child);
            }
        }
        if (!valid) return nullptr;
        return focus == Window || appeared ? focus : nullptr;
    }

    bool EditPiece(const TLBSWidget* widget) {
        if (!Overlay::EditMode || !widget) return false;
        if (widget == Overlay::PaletteContainer) return true;
        for (const Overlay::Panel& panel : Overlay::Panels) {
            if (panel.container == widget) return true;
        }
        return false;
    }

    bool Ours(const TLBSWidget* widget) {
        if (EditPiece(widget)) return false;
        for (const Overlay::Panel& panel : Overlay::Panels) {
            if (panel.container == widget) return true;
        }
        for (const TEWCustomPanelWidget* piece : Frame) {
            if (piece == widget) return true;
        }
        for (const Badge& badge : Badges) {
            if (badge.box == widget) return true;
        }
        for (const TEWCustomPanelWidget* piece : Pointer) {
            if (piece == widget) return true;
        }
        for (const TEWCustomPanelWidget* piece : AreaFrame) {
            if (piece == widget) return true;
        }
        if (widget == Backdrop || widget == Legend) return true;
        return widget == Overlay::PaletteContainer || widget == Overlay::EditBoard || widget == Overlay::DragLabel;
    }

    std::vector<TLBSWidget*> OpenWindows(TLBSWidget* root) {
        std::vector<TLBSWidget*> windows;
        if (!root->childrenList || !root->childrenList->list) return windows;
        ScreenWidth = root->rect.right - root->rect.left;
        ScreenHeight = root->rect.bottom - root->rect.top;
        // Everything listed before TNaviWidget is drawn under it and can't be seen.
        const int32_t navi = root->childrenList->index_of(FindNaviWidget(root));
        bool typing = false;
        for (uint32_t i = 0; i < root->childrenList->count; i++) {
            TLBSWidget* child = root->childrenList->list[i];
            if (child && child->isVisible && IsA(child, "TNTChatEditWidget") && Keyboard::FindEditing(child)) typing = true;
        }
        std::vector<Target> found;
        for (uint32_t i = navi < 0 ? 0 : navi + 1; i < root->childrenList->count; i++) {
            TLBSWidget* child = root->childrenList->list[i];
            if (!child || !child->isVisible || Ours(child) || (child->rect.left < 0 && child->rect.right <= 0)) continue;
            if ((IsA(child, "TNTChatEditWidget") || IsA(child, "TNTChatViewerWidget")) && !typing) continue;
            if (IsClass(child, "TEWStringListView")) continue;
            found.clear();
            CollectWindow(child, found);
            if (!found.empty()) windows.push_back(child);
        }
        std::ranges::stable_sort(windows, [](const TLBSWidget* a, const TLBSWidget* b) {
            const int ax = a->rect.left + a->rect.right, bx = b->rect.left + b->rect.right;
            return ax != bx ? ax < bx : a->rect.top + a->rect.bottom < b->rect.top + b->rect.bottom;
        });
        return windows;
    }

    int Area(const TLBSWidget* window) {
        if (IsA(window, "TNTCharacterSummaryInfoWidget") || IsA(window, "TNTNewBuffSlotWidget")) return 1;
        if (IsA(window, "TNTPartySummaryInfoWidget") || IsA(window, "TNTPartySummaryTitleBarWidget")) return 2;
        if (IsA(window, "TNTMiniMapWidget") || IsA(window, "TNTServerInoWidget") || IsA(window, "TNTQuestSimpleViewer")) return 3;
        if (IsA(window, "TNTTrayWidget")) return 4;
        if (EditPiece(window)) return 5;
        return 0;
    }

    Rect Union(const Rect& a, const Rect& b) {
        return {std::min(a.left, b.left), std::min(a.top, b.top), std::max(a.right, b.right), std::max(a.bottom, b.bottom)};
    }

    int Distance(const Rect& a, const Rect& b) {
        const int dx = std::max({0, a.left - b.right, b.left - a.right});
        const int dy = std::max({0, a.top - b.bottom, b.top - a.bottom});
        return std::max(dx, dy);
    }

    std::vector<Group> OpenGroups(TLBSWidget* root) {
        std::vector<Group> groups;
        std::vector<TLBSWidget*> loose;
        for (TLBSWidget* window : OpenWindows(root)) {
            const int area = Area(window);
            const bool button = !window->childrenList || window->childrenList->count == 0;
            if (!area && button) {
                loose.push_back(window);
                continue;
            }
            auto same = area ? std::ranges::find_if(groups, [&](const Group& g) { return g.area == area; }) : groups.end();
            if (same != groups.end()) {
                same->members.push_back(window);
                same->bounds = Union(same->bounds, window->rect);
            } else {
                groups.push_back({{window}, window->rect, area});
            }
        }
        for (TLBSWidget* button : loose) {
            Group* nearest = nullptr;
            for (Group& group : groups) {
                if (Distance(group.bounds, button->rect) <= 40 && (!nearest || Distance(group.bounds, button->rect) < Distance(nearest->bounds, button->rect))) {
                    nearest = &group;
                }
            }
            if (!nearest) {
                for (Group& group : groups) {
                    if (!group.area && group.members.size() == 1 && Distance(group.bounds, button->rect) <= 40) nearest = &group;
                }
            }
            if (nearest) {
                nearest->members.push_back(button);
                nearest->bounds = Union(nearest->bounds, button->rect);
            } else {
                groups.push_back({{button}, button->rect, 0});
            }
        }
        std::ranges::stable_sort(groups, [](const Group& a, const Group& b) {
            const int ax = a.bounds.left + a.bounds.right, bx = b.bounds.left + b.bounds.right;
            return ax != bx ? ax < bx : a.bounds.top + a.bounds.bottom < b.bounds.top + b.bounds.bottom;
        });
        return groups;
    }

    ptrdiff_t GroupOf(const std::vector<Group>& groups, const TLBSWidget* window) {
        for (size_t i = 0; i < groups.size(); i++) {
            if (std::ranges::find(groups[i].members, window) != groups[i].members.end()) return static_cast<ptrdiff_t>(i);
        }
        return -1;
    }

    POINT Centre(const Rect& rect) {
        return {(rect.left + rect.right) / 2, (rect.top + rect.bottom) / 2};
    }

    // The bottom row's left button, which is confirm in the game's message boxes.
    // Windows where the first thing to pick is at the top, not the confirm button.
    constexpr const char* StartAtTop[] = {"TCharacterSelectWidget"};

    const Target* Primary() {
        const Target* best = nullptr;
        for (const char* name : StartAtTop) {
            if (!Window || !IsA(Window, name)) continue;
            for (const Target& target : Targets) {
                if (!best || target.rect.top < best->rect.top - 4
                    || (std::abs(target.rect.top - best->rect.top) <= 4 && target.rect.left < best->rect.left)) {
                    best = &target;
                }
            }
            if (best) return best;
        }
        for (const Target& target : Targets) {
            if (target.row == 0 && (!best || target.rect.left < best->rect.left)) best = &target;
        }
        if (best) return best;
        for (const Target& target : Targets) {
            if (!IsA(target.widget, "TEWCustomButtonWidget")) continue;
            if (!best || target.rect.bottom > best->rect.bottom + 4
                || (std::abs(target.rect.bottom - best->rect.bottom) <= 4 && target.rect.left < best->rect.left)) {
                best = &target;
            }
        }
        return best ? best : Targets.empty() ? nullptr : &Targets.front();
    }

    const Target* Find(const TLBSWidget* widget) {
        for (const Target& target : Targets) {
            if (target.widget == widget && target.row == SelectedRow) return &target;
        }
        return nullptr;
    }

    const Target* Step(const Target& from, const float dx, const float dy) {
        const POINT origin = Centre(from.rect);
        for (const float cone : {1.75f, 1.0e9f}) {
            const Target* best = nullptr;
            float bestScore = 0.0f;
            for (const Target& target : Targets) {
                if (&target == &from) continue;
                const POINT centre = Centre(target.rect);
                const float vx = static_cast<float>(centre.x - origin.x), vy = static_cast<float>(centre.y - origin.y);
                const float along = vx * dx + vy * dy;
                const float across = std::abs(vx * dy - vy * dx);
                if (along <= 0.0f || across > along * cone) continue;
                const float score = along + 2.0f * across;
                if (!best || score < bestScore) {
                    best = &target;
                    bestScore = score;
                }
            }
            if (best) return best;
        }
        return nullptr;
    }

    void PostMouse(const UINT message, const WPARAM keys, const Rect& rect) {
        HWND window = FindGameWindow();
        if (!window) return;
        const POINT at = Centre(rect);
        PostMessageA(window, message, keys, MAKELPARAM(at.x, at.y));
    }

    TEWCustomPanelWidget* AddPiece(TLBSWidget* root, const AtlasFrame& frame) {
        auto* piece = Widget::Create<TEWCustomPanelWidget>(CachedHost);
        if (!piece) return nullptr;
        delete[] piece->imageData.atlasFrames;
        piece->imageData.imageName = FrameImage;
        piece->imageData.imageWidth = static_cast<int16_t>(FrameSize);
        piece->imageData.imageHeight = static_cast<int16_t>(FrameSize);
        piece->imageData.frameCount = 1;
        piece->imageData.atlasFrames = new AtlasFrame[1]{frame};
        piece->drawMode = 0;
        piece->isMoveable = false;
        piece->isInteractable = false;
        piece->isVisible = false;
        Overlay::Attach(root, piece);
        return piece;
    }

    Rect OnScreen(const TLBSWidget* root, const Rect& r, const int16_t C) {
        const int width = root->rect.right - root->rect.left, height = root->rect.bottom - root->rect.top;
        return {static_cast<int16_t>(std::max<int>(r.left, C)), static_cast<int16_t>(std::max<int>(r.top, C)),
                static_cast<int16_t>(std::min<int>(r.right, width - C)), static_cast<int16_t>(std::min<int>(r.bottom, height - C))};
    }

    // Eight pieces around the target, none over it, so posted clicks land on the target itself.
    void PlaceFrame(TLBSWidget* root, const Rect* around) {
        if (Pointing) around = nullptr;
        if (!FrameImage) {
            uint16_t height = 0;
            FrameImage = LoadUiImageResource("FRAME", FrameSize, height);
            if (!FrameImage) return;
        }
        constexpr int16_t C = 8;
        const int16_t S = static_cast<int16_t>(FrameSize);
        const AtlasFrame frames[8] = {{0, 0, C, C}, {C, 0, static_cast<int16_t>(S - 2 * C), C}, {static_cast<int16_t>(S - C), 0, C, C},
                                      {static_cast<int16_t>(S - C), C, C, static_cast<int16_t>(S - 2 * C)},
                                      {static_cast<int16_t>(S - C), static_cast<int16_t>(S - C), C, C},
                                      {C, static_cast<int16_t>(S - C), static_cast<int16_t>(S - 2 * C), C},
                                      {0, static_cast<int16_t>(S - C), C, C}, {0, C, C, static_cast<int16_t>(S - 2 * C)}};
        if (FrameRoot != root) Destroy();
        FrameRoot = root;
        for (int i = 0; i < 8; i++) {
            if (!Frame[i]) Frame[i] = AddPiece(root, frames[i]);
        }
        if (!around) {
            for (TEWCustomPanelWidget* piece : Frame) {
                if (piece && piece->isVisible) piece->isVisible = false;
            }
            FrameAround = {};
            return;
        }
        const Rect r = OnScreen(root, *around, C);
        if (r.left != FrameAround.left || r.top != FrameAround.top || r.right != FrameAround.right || r.bottom != FrameAround.bottom) {
            FrameAround = r;
            const int16_t l = static_cast<int16_t>(r.left - C), t = static_cast<int16_t>(r.top - C);
            const int16_t rr = r.right, b = r.bottom;
            const Rect rects[8] = {{l, t, r.left, r.top}, {r.left, t, rr, r.top}, {rr, t, static_cast<int16_t>(rr + C), r.top},
                                   {rr, r.top, static_cast<int16_t>(rr + C), b}, {rr, b, static_cast<int16_t>(rr + C), static_cast<int16_t>(b + C)},
                                   {r.left, b, rr, static_cast<int16_t>(b + C)}, {l, b, r.left, static_cast<int16_t>(b + C)},
                                   {l, r.top, r.left, b}};
            for (int i = 0; i < 8; i++) {
                if (Frame[i]) Frame[i]->rect = rects[i];
            }
        }
        for (TEWCustomPanelWidget* piece : Frame) {
            if (!piece) continue;
            if (!piece->isVisible) piece->isVisible = true;
            if (root->childrenList->index_of(piece) < root->childrenList->index_of(Window)) piece->BubbleUp();
        }
    }

    void PlaceArea(TLBSWidget* root, const Rect* around) {
        if (!FrameImage || FrameRoot != root) around = nullptr;
        constexpr int16_t C = 8, Margin = 4;
        const auto S = static_cast<int16_t>(FrameSize);
        const AtlasFrame frames[8] = {{0, 0, C, C}, {C, 0, static_cast<int16_t>(S - 2 * C), C}, {static_cast<int16_t>(S - C), 0, C, C},
                                      {static_cast<int16_t>(S - C), C, C, static_cast<int16_t>(S - 2 * C)},
                                      {static_cast<int16_t>(S - C), static_cast<int16_t>(S - C), C, C},
                                      {C, static_cast<int16_t>(S - C), static_cast<int16_t>(S - 2 * C), C},
                                      {0, static_cast<int16_t>(S - C), C, C}, {0, C, C, static_cast<int16_t>(S - 2 * C)}};
        if (around) {
            for (int i = 0; i < 8; i++) {
                if (AreaFrame[i]) continue;
                AreaFrame[i] = AddPiece(root, frames[i]);
                if (AreaFrame[i]) AreaFrame[i]->color = Color(255, 255, 120, 20);
            }
        }
        if (!around) {
            for (TEWCustomPanelWidget* piece : AreaFrame) {
                if (piece && piece->isVisible) piece->isVisible = false;
            }
            AreaAround = {};
            return;
        }
        const Rect r = OnScreen(root, {static_cast<int16_t>(around->left - Margin), static_cast<int16_t>(around->top - Margin),
                                       static_cast<int16_t>(around->right + Margin), static_cast<int16_t>(around->bottom + Margin)}, C);
        if (r.left != AreaAround.left || r.top != AreaAround.top || r.right != AreaAround.right || r.bottom != AreaAround.bottom) {
            AreaAround = r;
            const int16_t l = static_cast<int16_t>(r.left - C), t = static_cast<int16_t>(r.top - C);
            const int16_t rr = r.right, b = r.bottom;
            const Rect rects[8] = {{l, t, r.left, r.top}, {r.left, t, rr, r.top}, {rr, t, static_cast<int16_t>(rr + C), r.top},
                                   {rr, r.top, static_cast<int16_t>(rr + C), b}, {rr, b, static_cast<int16_t>(rr + C), static_cast<int16_t>(b + C)},
                                   {r.left, b, rr, static_cast<int16_t>(b + C)}, {l, b, r.left, static_cast<int16_t>(b + C)},
                                   {l, r.top, r.left, b}};
            for (int i = 0; i < 8; i++) {
                if (AreaFrame[i]) AreaFrame[i]->rect = rects[i];
            }
        }
        for (TEWCustomPanelWidget* piece : AreaFrame) {
            if (!piece) continue;
            if (!piece->isVisible) piece->isVisible = true;
            if (root->childrenList->index_of(piece) < root->childrenList->index_of(Window)) piece->BubbleUp();
        }
    }

    void KeepOnTop(TLBSWidget* root, TLBSWidget* widget) {
        if (root->childrenList->index_of(widget) < root->childrenList->index_of(Window)) widget->BubbleUp();
    }

    // The real cursor, saved first so it can go back when UI mode ends.
    void MoveCursor(const Rect& rect) {
        HWND window = FindGameWindow();
        if (!window) return;
        if (!CursorSaved) CursorSaved = GetCursorPos(&SavedCursor) != 0;
        POINT at = Centre(rect);
        ClientToScreen(window, &at);
        SetCursorPos(at.x, at.y);
        LastCursor = at;
        if (Holding) PostMouse(WM_MOUSEMOVE, MK_LBUTTON, rect);
    }

    void RestoreCursor() {
        if (!CursorSaved) return;
        SetCursorPos(SavedCursor.x, SavedCursor.y);
        LastCursor = SavedCursor;
        CursorSaved = false;
    }

    struct Hint {
        const char* glyphs[2];
        const wchar_t* text;
        int16_t width;
    };
    constexpr Hint Hints[] = {
        {{"XBOX_DPAD_SMALL", "XBOX_STICK_L_SMALL"}, L"Move", 32}, {{"XBOX_STICK_R_SMALL", nullptr}, L"Cursor", 36},
        {{"XBOX_BUTTON_COLOR_A_SMALL", nullptr}, L"Left click", 51}, {{"XBOX_BUTTON_COLOR_B_SMALL", nullptr}, L"Escape", 40},
        {{"XBOX_BUTTON_COLOR_X_SMALL", nullptr}, L"Right click", 56}, {{"XBOX_BUTTON_COLOR_Y_SMALL", nullptr}, L"Enter", 32},
        {{"XBOX_LB_SMALL", "XBOX_RB_SMALL"}, L"Switch", 39}, {{"XBOX_BUTTON_MENU_SMALL", nullptr}, L"Keyboard", 54},
        {{"XBOX_BUTTON_VIEW_SMALL", nullptr}, L"Exit", 22},
    };
    Overlay::Image HintGlyphs[std::size(Hints)][2];

    TEWCustomPanelWidget* AddBoard(TLBSWidget* parent, const int16_t width, const int16_t height) {
        auto* board = Widget::Create<TEWCustomPanelWidget>(CachedHost);
        if (!board || !Overlay::SlotImage.id) return board;
        constexpr int16_t C = 10;
        const int16_t S = static_cast<int16_t>(Overlay::SlotImage.width);
        const int16_t M = static_cast<int16_t>(S - 2 * C);
        delete[] board->imageData.atlasFrames;
        board->imageData.imageName = Overlay::SlotImage.id;
        board->imageData.imageWidth = S;
        board->imageData.imageHeight = static_cast<int16_t>(Overlay::SlotImage.height);
        board->imageData.frameCount = 9;
        board->imageData.atlasFrames = new AtlasFrame[9]{
            {C, C, M, M}, {0, 0, C, C}, {C, 0, M, C}, {static_cast<int16_t>(S - C), 0, C, C},
            {static_cast<int16_t>(S - C), C, C, M}, {static_cast<int16_t>(S - C), static_cast<int16_t>(S - C), C, C},
            {C, static_cast<int16_t>(S - C), M, C}, {0, static_cast<int16_t>(S - C), C, C}, {0, C, C, M},
        };
        const uint16_t middleWidth = static_cast<uint16_t>(width - 2 * C);
        const uint16_t middleHeight = static_cast<uint16_t>(height - 2 * C);
        board->nineSliceInfo = {middleWidth, middleHeight, static_cast<uint16_t>(C + middleWidth),
                                static_cast<uint16_t>(C + middleHeight), C, C, C, C};
        board->sliceCount = 1;
        board->drawMode = 5;
        board->isMoveable = false;
        board->isInteractable = false;
        board->color = Color(215, 255, 255, 255);
        board->rect = {0, 0, width, height};
        Overlay::Attach(parent, board);
        return board;
    }

    void BuildLegend(TLBSWidget* root) {
        Overlay::LoadImages();
        constexpr int16_t Glyph = 28, Gap = 6, Space = 16, Pad = 12, Height = 40;
        int16_t width = Pad;
        int16_t labels[std::size(Hints)]{};
        for (size_t i = 0; i < std::size(Hints); i++) {
            for (int g = 0; g < 2; g++) {
                if (Hints[i].glyphs[g] && !HintGlyphs[i][g].id) HintGlyphs[i][g] = Overlay::Load(Hints[i].glyphs[g]);
                if (Hints[i].glyphs[g]) width = static_cast<int16_t>(width + Glyph);
            }
            labels[i] = Hints[i].width;
            width = static_cast<int16_t>(width + Gap + labels[i] + Space);
        }
        width = static_cast<int16_t>(width - Space + Pad);
        auto* legend = Widget::Create<TLBSWidget>(CachedHost);
        if (!legend) return;
        const int16_t left = static_cast<int16_t>((root->rect.right - root->rect.left - width) / 2);
        const int16_t top = static_cast<int16_t>(root->rect.bottom - root->rect.top - Height - 70);
        legend->rect = {left, top, static_cast<int16_t>(left + width), static_cast<int16_t>(top + Height)};
        legend->isVisible = false;
        Overlay::Attach(root, legend);
        AddBoard(legend, width, Height);
        int16_t x = Pad;
        for (size_t i = 0; i < std::size(Hints); i++) {
            for (int g = 0; g < 2; g++) {
                if (!Hints[i].glyphs[g]) continue;
                Overlay::AddImage(legend, HintGlyphs[i][g], x, static_cast<int16_t>((Height - Glyph) / 2));
                x = static_cast<int16_t>(x + Glyph);
            }
            x = static_cast<int16_t>(x + Gap);
            if (TEWLabel* label = Overlay::AddLabel(legend, x, 14, labels[i], 1, Hints[i].text)) label->isInteractable = false;
            x = static_cast<int16_t>(x + labels[i] + Space);
        }
        Legend = legend;
    }

    // The login and character screens have buttons where the in-game spot is, so the legend sits higher there.
    void ShowLegend(TLBSWidget* root, const bool shown, const bool preGame) {
        if (shown && !Legend) BuildLegend(root);
        if (!Legend) return;
        const auto height = static_cast<int16_t>(Legend->rect.bottom - Legend->rect.top);
        auto top = static_cast<int16_t>(root->rect.bottom - root->rect.top - height - (preGame ? 120 : 70));
        // Never over the window being used, like the NPC conversation at the bottom of the screen.
        if (Window && Window->rect.bottom > top && Window->rect.top < top + height && Window->rect.left < Legend->rect.right
            && Window->rect.right > Legend->rect.left && Window->rect.top - height - 8 >= 0) {
            top = static_cast<int16_t>(Window->rect.top - height - 8);
        }
        const auto width = static_cast<int16_t>(Legend->rect.right - Legend->rect.left);
        const auto left = static_cast<int16_t>((root->rect.right - root->rect.left - width) / 2);
        if (Legend->rect.left != left) {
            Legend->rect.left = left;
            Legend->rect.right = static_cast<int16_t>(left + width);
        }
        if (Legend->rect.top != top) {
            Legend->rect.top = top;
            Legend->rect.bottom = static_cast<int16_t>(top + height);
        }
        if (Legend->isVisible != shown) Legend->isVisible = shown;
        if (shown) KeepOnTop(root, Legend);
    }

    TEWCustomPanelWidget* AddFill(TLBSWidget* root, const Color color) {
        auto* fill = Widget::Create<TEWCustomPanelWidget>(CachedHost);
        if (!fill || !Overlay::SlotImage.id) return fill;
        constexpr int16_t C = 10;
        delete[] fill->imageData.atlasFrames;
        fill->imageData.imageName = Overlay::SlotImage.id;
        fill->imageData.imageWidth = static_cast<int16_t>(Overlay::SlotImage.width);
        fill->imageData.imageHeight = static_cast<int16_t>(Overlay::SlotImage.height);
        fill->imageData.frameCount = 1;
        fill->imageData.atlasFrames = new AtlasFrame[1]{{C, C, static_cast<int16_t>(Overlay::SlotImage.width - 2 * C),
                                                         static_cast<int16_t>(Overlay::SlotImage.height - 2 * C)}};
        fill->drawMode = 0;
        fill->isMoveable = false;
        fill->isInteractable = false;
        fill->isVisible = false;
        fill->color = color;
        Overlay::Attach(root, fill);
        return fill;
    }

    void ShowBadges(TLBSWidget* root, const std::vector<Group>& groups, const bool shown) {
        const ptrdiff_t current = GroupOf(groups, Window);
        const auto screenWidth = static_cast<int16_t>(root->rect.right - root->rect.left);
        const auto screenHeight = static_cast<int16_t>(root->rect.bottom - root->rect.top);
        for (size_t i = 0; i < groups.size() || i < Badges.size(); i++) {
            const bool show = shown && current >= 0 && i < groups.size() && static_cast<ptrdiff_t>(i) != current;
            if (show && i >= Badges.size()) {
                constexpr int16_t Width = 34, Height = 24;
                auto* box = Widget::Create<TLBSWidget>(CachedHost);
                if (!box) break;
                box->rect = {0, 0, Width, Height};
                box->isVisible = false;
                Overlay::Attach(root, box);
                AddBoard(box, Width, Height);
                TEWLabel* label = Overlay::AddLabel(box, 0, 6, Width, 3, L"");
                if (label) label->isInteractable = false;
                Badges.push_back({box, label, 0});
            }
            if (i >= Badges.size()) continue;
            Badge& badge = Badges[i];
            if (!show) {
                if (badge.box->isVisible) badge.box->isVisible = false;
                continue;
            }
            const int offset = static_cast<int>(static_cast<ptrdiff_t>(i) - current);
            if (badge.shown != offset && badge.label) {
                badge.label->SetText((offset > 0 ? L"+" + std::to_wstring(offset) : std::to_wstring(offset)).c_str());
                badge.shown = offset;
            }
            const Rect& r = groups[i].bounds;
            const auto width = static_cast<int16_t>(badge.box->rect.right - badge.box->rect.left);
            const auto height = static_cast<int16_t>(badge.box->rect.bottom - badge.box->rect.top);
            const auto left = static_cast<int16_t>(std::clamp((r.left + r.right - width) / 2, 0, screenWidth - width));
            const int above = r.top - height - 2;
            const auto top = static_cast<int16_t>(std::clamp(above >= 0 ? above : r.bottom + 2, 0, screenHeight - height));
            if (badge.box->rect.left != left || badge.box->rect.top != top) {
                badge.box->rect = {left, top, static_cast<int16_t>(left + width), static_cast<int16_t>(top + height)};
            }
            if (!badge.box->isVisible) badge.box->isVisible = true;
            KeepOnTop(root, badge.box);
        }
    }

    void EndPicking() {
        Picking = false;
        PickStarted = false;
        Picked = nullptr;
        if (Backdrop && Backdrop->isVisible) Backdrop->isVisible = false;
        for (TEWCustomPanelWidget* piece : Pointer) {
            if (piece && piece->isVisible) piece->isVisible = false;
        }
    }

    void UpdatePicking(TLBSWidget* root, const XINPUT_GAMEPAD& pad, const std::vector<Group>& groups) {
        if (!Backdrop) Backdrop = AddFill(root, Color(191, 0, 0, 0));
        for (int i = 0; i < 4; i++) {
            if (Pointer[i]) continue;
            constexpr int16_t C = 8;
            const auto S = static_cast<int16_t>(FrameSize);
            const AtlasFrame corners[4] = {{0, 0, C, C}, {static_cast<int16_t>(S - C), 0, C, C},
                                           {0, static_cast<int16_t>(S - C), C, C}, {static_cast<int16_t>(S - C), static_cast<int16_t>(S - C), C, C}};
            if (FrameImage) Pointer[i] = AddPiece(root, corners[i]);
        }
        const auto width = static_cast<int16_t>(root->rect.right - root->rect.left);
        const auto height = static_cast<int16_t>(root->rect.bottom - root->rect.top);
        std::vector<TLBSWidget*> windows;
        for (const Group& group : groups) windows.insert(windows.end(), group.members.begin(), group.members.end());
        if (Backdrop) {
            if (Backdrop->rect.right != width || Backdrop->rect.bottom != height) Backdrop->rect = {0, 0, width, height};
            if (!Backdrop->isVisible) Backdrop->isVisible = true;
            int32_t lowest = INT32_MAX;
            for (TLBSWidget* window : windows) lowest = std::min(lowest, root->childrenList->index_of(window));
            const int32_t index = root->childrenList->index_of(Backdrop);
            if (lowest != INT32_MAX && index > lowest) root->childrenList->move_to_index(Backdrop, static_cast<uint32_t>(lowest));
        }
        const DWORD tick = GetTickCount();
        if (!PickStarted) {
            const ptrdiff_t current = GroupOf(groups, Window);
            const POINT start = current >= 0 ? Centre(groups[current].bounds) : POINT{width / 2, height / 2};
            PickX = static_cast<float>(start.x);
            PickY = static_cast<float>(start.y);
            PickTick = tick;
            PickStarted = true;
        }
        const float seconds = std::min(static_cast<float>(tick - PickTick) / 1000.0f, 0.1f);
        PickTick = tick;
        float sx, sy;
        ReadStick(pad.sThumbLX, pad.sThumbLY, LeftStickDeadzone, sx, sy);
        constexpr float Speed = 1600.0f;
        PickX = std::clamp(PickX + sx * Speed * seconds, 0.0f, static_cast<float>(width - 1));
        PickY = std::clamp(PickY - sy * Speed * seconds, 0.0f, static_cast<float>(height - 1));
        const auto x = static_cast<int16_t>(PickX), y = static_cast<int16_t>(PickY);
        Picked = nullptr;
        const Rect* pickedBounds = nullptr;
        int32_t topmost = -1;
        for (const Group& group : groups) {
            for (TLBSWidget* window : group.members) {
                const Rect& r = window->rect;
                const int32_t index = root->childrenList->index_of(window);
                if (x >= r.left && x < r.right && y >= r.top && y < r.bottom && index > topmost) {
                    topmost = index;
                    Picked = group.members.front();
                    pickedBounds = &group.bounds;
                }
            }
        }
        PlaceFrame(root, pickedBounds);
        constexpr int16_t C = 8;
        const Rect rects[4] = {{static_cast<int16_t>(x - C), static_cast<int16_t>(y - C), x, y}, {x, static_cast<int16_t>(y - C), static_cast<int16_t>(x + C), y},
                               {static_cast<int16_t>(x - C), y, x, static_cast<int16_t>(y + C)}, {x, y, static_cast<int16_t>(x + C), static_cast<int16_t>(y + C)}};
        for (int i = 0; i < 4; i++) {
            if (!Pointer[i]) continue;
            if (Pointer[i]->rect.left != rects[i].left || Pointer[i]->rect.top != rects[i].top) Pointer[i]->rect = rects[i];
            if (!Pointer[i]->isVisible) Pointer[i]->isVisible = true;
            Pointer[i]->BubbleUp();
        }
    }

    void Select(TLBSWidget* root, const Target* target) {
        Selected = target ? target->widget : nullptr;
        SelectedRow = target ? target->row : -1;
        SelectedRect = target ? target->rect : Rect{};
        if (target && Holding) MoveCursor(target->rect);
        else if (target) PostMouse(WM_MOUSEMOVE, 0, target->rect);
        PlaceFrame(root, target ? &target->rect : nullptr);
    }

    bool Update(TLBSWidget* root, const XINPUT_GAMEPAD& pad, const bool always) {
        const bool viewDown = (pad.wButtons & XINPUT_GAMEPAD_BACK) != 0;
        const bool viewPressed = viewDown && !ViewWasDown;
        ViewWasDown = viewDown;
        TLBSWidget* window = FocusedWindow(root);
        if (viewPressed && (Manual || Window) && !always) {
            Close();
            PreviousButtons = pad.wButtons;
            return true;
        }
        if (!window && (viewPressed || Manual || always)) {
            const std::vector<TLBSWidget*> windows = OpenWindows(root);
            if (Manual && std::ranges::find(windows, Window) != windows.end()) {
                window = Window;
            } else if (!windows.empty()) {
                const auto focused = std::ranges::find(windows, root->someChild);
                window = focused != windows.end() ? *focused : windows.back();
            }
            Manual = window != nullptr;
        }
        if (!window) {
            Close();
            return false;
        }
        ShowLegend(root, true, always);
        Targets.clear();
        const std::vector<Group> groups = OpenGroups(root);
        const ptrdiff_t area = GroupOf(groups, window);
        if (area >= 0) {
            for (TLBSWidget* member : groups[area].members) CollectWindow(member, Targets);
        } else {
            CollectWindow(window, Targets);
        }
        Rect reach = Targets.empty() ? window->rect : Targets.front().rect;
        for (const Target& target : Targets) reach = Union(reach, target.rect);
        PlaceArea(root, &reach);
        MergeColumns(Targets);
        DropNested(Targets);
        if (window != Window) {
            Window = window;
            Holding = false;
            Select(root, Primary());
            PreviousButtons = pad.wButtons;
            WaitNeutral = true;
            return true;
        }
        const Target* current = Find(Selected);
        if (!current) {
            current = Primary();
            Select(root, current);
        } else if (current->rect.left != SelectedRect.left || current->rect.top != SelectedRect.top
                   || current->rect.right != SelectedRect.right || current->rect.bottom != SelectedRect.bottom) {
            Select(root, current);
        } else {
            PlaceFrame(root, &current->rect);
        }

        const WORD buttons = pad.wButtons;
        const WORD pressed = buttons & ~PreviousButtons;
        const WORD released = PreviousButtons & ~buttons;
        PreviousButtons = buttons;

        if (pressed & XINPUT_GAMEPAD_LEFT_SHOULDER) LeftShoulderTick = GetTickCount();
        if (buttons & XINPUT_GAMEPAD_LEFT_SHOULDER && LeftShoulderTick && GetTickCount() - LeftShoulderTick >= 300) Picking = true;
        if (Picking) {
            if (buttons & XINPUT_GAMEPAD_LEFT_SHOULDER) {
                ShowBadges(root, groups, true);
                UpdatePicking(root, pad, groups);
                return true;
            }
            if (Picked && Picked != Window) {
                Window = Picked;
                Selected = nullptr;
                Manual = true;
            }
            EndPicking();
            LeftShoulderTick = 0;
            WaitNeutral = true;
            PlaceFrame(root, nullptr);
            return true;
        }
        ShowBadges(root, groups, true);
        WORD step = pressed & XINPUT_GAMEPAD_RIGHT_SHOULDER;
        if (released & XINPUT_GAMEPAD_LEFT_SHOULDER && LeftShoulderTick) {
            step = XINPUT_GAMEPAD_LEFT_SHOULDER;
            LeftShoulderTick = 0;
        }

        float dx = 0.0f, dy = 0.0f;
        if (buttons & XINPUT_GAMEPAD_DPAD_LEFT) dx = -1.0f;
        if (buttons & XINPUT_GAMEPAD_DPAD_RIGHT) dx = 1.0f;
        if (buttons & XINPUT_GAMEPAD_DPAD_UP) dy = -1.0f;
        if (buttons & XINPUT_GAMEPAD_DPAD_DOWN) dy = 1.0f;
        const float sx = pad.sThumbLX, sy = pad.sThumbLY;
        const float magnitude = std::sqrt(sx * sx + sy * sy);
        if (dx == 0.0f && dy == 0.0f && magnitude > LeftStickDeadzone * 2.0f) {
            dx = sx / magnitude;
            dy = -sy / magnitude;
        } else if (dx != 0.0f && dy != 0.0f) {
            dx *= 0.7071f;
            dy *= 0.7071f;
        }
        // The press that opened the window may still be held.
        if (WaitNeutral) {
            if (dx != 0.0f || dy != 0.0f) {
                dx = dy = 0.0f;
            } else {
                WaitNeutral = false;
            }
        }
        const DWORD tick = GetTickCount();
        const float seconds = PointerTick ? std::min(static_cast<float>(tick - PointerTick) / 1000.0f, 0.1f) : 0.0f;
        PointerTick = tick;
        float px, py;
        ReadStick(pad.sThumbRX, pad.sThumbRY, RightStickDeadzone, px, py);
        if (px != 0.0f || py != 0.0f) {
            if (!Pointing) {
                const POINT start = current ? Centre(current->rect) : POINT{(root->rect.right - root->rect.left) / 2, (root->rect.bottom - root->rect.top) / 2};
                PointerX = static_cast<float>(start.x);
                PointerY = static_cast<float>(start.y);
                Pointing = true;
                PlaceFrame(root, nullptr);
            }
            constexpr float Speed = 1100.0f;
            PointerX = std::clamp(PointerX + px * Speed * seconds, 0.0f, static_cast<float>(root->rect.right - root->rect.left - 1));
            PointerY = std::clamp(PointerY - py * Speed * seconds, 0.0f, static_cast<float>(root->rect.bottom - root->rect.top - 1));
        } else if (Pointing && (dx != 0.0f || dy != 0.0f)) {
            Pointing = false;
            if (current) PlaceFrame(root, &current->rect);
        }
        if (Pointing && (static_cast<LONG>(PointerX) != PointerShown.x || static_cast<LONG>(PointerY) != PointerShown.y)) {
            PointerShown = {static_cast<LONG>(PointerX), static_cast<LONG>(PointerY)};
            MoveCursor({static_cast<int16_t>(PointerX), static_cast<int16_t>(PointerY), static_cast<int16_t>(PointerX + 1),
                        static_cast<int16_t>(PointerY + 1)});
        }
        const Rect pointerRect{static_cast<int16_t>(PointerX), static_cast<int16_t>(PointerY),
                               static_cast<int16_t>(PointerX + 1), static_cast<int16_t>(PointerY + 1)};
        const Rect* aim = Pointing ? &pointerRect : current ? &current->rect : nullptr;
        if (Pointing) dx = dy = 0.0f;

        const bool fresh = (pressed & (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT | XINPUT_GAMEPAD_DPAD_RIGHT)) != 0;
        if ((dx != 0.0f || dy != 0.0f) && current && (fresh || static_cast<int32_t>(GetTickCount() - NextRepeat) >= 0)) {
            if (const Target* next = Step(*current, dx, dy)) {
                Select(root, next);
                current = next;
            }
            NextRepeat = GetTickCount() + (fresh ? 350 : 160);
        } else if (dx == 0.0f && dy == 0.0f) {
            NextRepeat = 0;
        }

        // The game checks the real button between messages, so a tap sends down and up together.
        if (aim && (pressed & XINPUT_GAMEPAD_A)) {
            PressPending = true;
            PressTick = tick;
            PressRect = *aim;
        }
        if (PressPending && (buttons & XINPUT_GAMEPAD_A) && tick - PressTick >= 250) {
            PressPending = false;
            Holding = true;
            MoveCursor(PressRect);
            PostMouse(WM_LBUTTONDOWN, MK_LBUTTON, PressRect);
        }
        if (released & XINPUT_GAMEPAD_A) {
            if (PressPending && Overlay::EditMode && !Pointing && Overlay::PickIcon(Selected)) PressPending = false;
            if (PressPending) {
                const POINT at = Centre(PressRect), last = Centre(LastClickRect);
                const bool twice = LastClickTick && tick - LastClickTick <= GetDoubleClickTime()
                    && std::abs(at.x - last.x) <= 4 && std::abs(at.y - last.y) <= 4;
                HWND window = FindGameWindow();
                const bool doubleClicks = window && (GetClassLongA(window, GCL_STYLE) & CS_DBLCLKS) != 0;
                PostMouse(WM_MOUSEMOVE, 0, PressRect);
                PostMouse(twice && doubleClicks ? WM_LBUTTONDBLCLK : WM_LBUTTONDOWN, MK_LBUTTON, PressRect);
                PostMouse(WM_LBUTTONUP, 0, PressRect);
                LastClickTick = twice ? 0 : tick;
                LastClickRect = PressRect;
                PressPending = false;
            } else if (Holding) {
                PostMouse(WM_LBUTTONUP, 0, aim ? *aim : PressRect);
                Holding = false;
                if (!Pointing) RestoreCursor();
            }
        }
        int slotLayer = 0, slotCell = 0;
        if ((pressed & XINPUT_GAMEPAD_X) && Overlay::EditMode && !Pointing && Overlay::FindSlot(Selected, slotLayer, slotCell)) {
            Overlay::ClearSlot(slotLayer, slotCell);
        } else if (aim && (pressed & XINPUT_GAMEPAD_X)) {
            PostMouse(WM_MOUSEMOVE, 0, *aim);
            PostMouse(WM_RBUTTONDOWN, MK_RBUTTON, *aim);
            PostMouse(WM_RBUTTONUP, 0, *aim);
        }
        if (pressed & XINPUT_GAMEPAD_B) PressKey(VK_ESCAPE);
        if (pressed & XINPUT_GAMEPAD_Y) PressKey(VK_RETURN);
        if (step) {
            if (groups.size() > 1) {
                const ptrdiff_t at = GroupOf(groups, Window);
                const ptrdiff_t index = at < 0 ? 0 : at;
                const ptrdiff_t by = (step & XINPUT_GAMEPAD_RIGHT_SHOULDER) ? 1 : -1;
                const auto count = static_cast<ptrdiff_t>(groups.size());
                Window = groups[(index + by + count) % count].members.front();
                Selected = nullptr;
                Manual = true;
            }
        }
        return true;
    }

    void Close(const bool restoreCursor) {
        if (Holding && Selected) PostMouse(WM_LBUTTONUP, 0, SelectedRect);
        Holding = false;
        Manual = false;
        Pointing = false;
        PointerTick = 0;
        PointerShown = {-1, -1};
        PressPending = false;
        if (Legend && Legend->isVisible) Legend->isVisible = false;
        EndPicking();
        LeftShoulderTick = 0;
        for (const Badge& badge : Badges) {
            if (badge.box && badge.box->isVisible) badge.box->isVisible = false;
        }
        for (TEWCustomPanelWidget* piece : AreaFrame) {
            if (piece && piece->isVisible) piece->isVisible = false;
        }
        AreaAround = {};
        if (restoreCursor) RestoreCursor();
        CursorSaved = false;
        Window = nullptr;
        Selected = nullptr;
        Targets.clear();
        for (TEWCustomPanelWidget* piece : Frame) {
            if (piece && piece->isVisible) piece->isVisible = false;
        }
        FrameAround = {};
    }

    void Destroy() {
        for (TEWCustomPanelWidget*& piece : Frame) {
            if (piece) Overlay::Detach(piece);
            piece = nullptr;
        }
        PointerShown = {-1, -1};
        if (Legend) Overlay::Detach(Legend);
        Legend = nullptr;
        if (Backdrop) Overlay::Detach(Backdrop);
        Backdrop = nullptr;
        for (TEWCustomPanelWidget*& piece : Pointer) {
            if (piece) Overlay::Detach(piece);
            piece = nullptr;
        }
        for (TEWCustomPanelWidget*& piece : AreaFrame) {
            if (piece) Overlay::Detach(piece);
            piece = nullptr;
        }
        AreaAround = {};
        for (const Badge& badge : Badges) {
            if (badge.box) Overlay::Detach(badge.box);
        }
        Badges.clear();
        Picking = false;
        FrameRoot = nullptr;
        FrameAround = {};
    }
}
