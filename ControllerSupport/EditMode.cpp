#include "ChatClient.h"
#include "Game.h"
#include "Camera.h"
#include "Input.h"
#include "Targeting.h"
#include "Safety.h"
#include "Overlay.h"
#include "GameHint.h"

namespace ControllerSupport::Overlay {
    bool Contains(const Rect& rect, const int32_t x, const int32_t y) {
        return x >= rect.left && x < rect.right && y >= rect.top && y < rect.bottom;
    }

    void WatchDrag(const TLBSWidget* root, const int32_t mouseX, const int32_t mouseY) {
        TLBSWidget* drag = FindWidgetOfClass(root, "TNTDragIconWidget", 1);
        const bool dragging = drag && drag->isVisible;
        if (dragging) {
            std::memcpy(DragFields, reinterpret_cast<uint8_t*>(drag) + BindingFirst, BindingSize);
            const auto* source = reinterpret_cast<const uint8_t*>(reinterpret_cast<TNTDragIconWidget*>(drag)->source);
            if (source && IsClass(reinterpret_cast<const TLBSWidget*>(source), "TNTTimeAniIcon")) {
                std::memcpy(DragFields, source + BindingFirst, HandlersEnd - BindingFirst);
            }
        } else if (WasDragging) {
            for (int layer = 0; layer < LayerCount; layer++) {
                for (int i = 0; i < 8; i++) {
                    if (Contains(Panels[layer].slots[i].rect, mouseX, mouseY)) PlaceIcon(layer, i, DragFields);
                }
            }
        }
        WasDragging = dragging;
    }

    void PlaceIcon(const int layer, const int cell, const uint8_t (&fields)[BindingSize]) {
        const uint8_t kind = fields[KindAt - BindingFirst];
        if (Fixed(layer)) return Chat::Post(CachedHost, "Controller Support", "That bar is fixed; put skills and items on the other bars.");
        if (kind != SkillKind && kind != ItemKind) {
            const std::string text = "Only skills and items go on the gamepad bars (this one is kind " + std::to_string(kind) + ").";
            return Chat::Post(CachedHost, "Controller Support", text.c_str());
        }
        Binding& binding = Bindings[layer][cell];
        binding = {};
        binding.set = true;
        std::memcpy(binding.fields, fields, BindingSize);
        binding.kind = kind;
        binding.tab = *reinterpret_cast<const int16_t*>(fields + (TabAt - BindingFirst));
        binding.index = *reinterpret_cast<const int16_t*>(fields + (SlotAt - BindingFirst));
        if (kind == ItemKind && !InventoryItem(AttachedRoot, binding.tab, binding.index)) {
            const uintptr_t entry = *reinterpret_cast<const uintptr_t*>(fields + (RecordFirst - BindingFirst));
            if (!FindInventoryEntry(AttachedRoot, entry, binding.tab, binding.index)) {
                binding = {};
                return Chat::Post(CachedHost, "Controller Support", "That item wasn't found in the inventory; open the inventory and drag it again.");
            }
        }
        ApplyBinding(Panels[layer].slots[cell], binding);
        SaveBindings();
    }

    bool FindSlot(const TLBSWidget* widget, int& layer, int& cell) {
        for (layer = 0; widget && layer < LayerCount; layer++) {
            for (cell = 0; cell < 8; cell++) {
                const SlotView& slot = Panels[layer].slots[cell];
                if (widget == slot.button || widget == slot.icon) return true;
            }
        }
        return false;
    }

    void ClearSlot(const int layer, const int cell) {
        if (Fixed(layer)) return;
        Bindings[layer][cell] = {};
        Panels[layer].slots[cell].source = nullptr;
        Panels[layer].slots[cell].cooling = false;
        ApplyBinding(Panels[layer].slots[cell], Bindings[layer][cell]);
        SaveBindings();
    }

    bool PickIcon(const TLBSWidget* widget) {
        int layer, cell;
        if (!widget || !IsClass(widget, "TNTTimeAniIcon") || FindSlot(widget, layer, cell)) return false;
        const auto* bytes = reinterpret_cast<const uint8_t*>(widget);
        const auto* icon = reinterpret_cast<const TNTIconWidget*>(widget);
        const uint8_t kind = icon->kind;
        if ((kind != SkillKind && kind != ItemKind) || !icon->image) return false;
        std::memcpy(PickFields, bytes + BindingFirst, BindingSize);
        IconPicked = true;
        SelectedAction = NoAction;
        HighlightSelection();
        UpdatePaletteTitle();
        return true;
    }

    bool EditHintShown = false;

    bool HoveredButton(const TEWGraphicButtonWidget* button) {
        if (!button || !button->hovered) return false;
        for (const TLBSWidget* at = button; at; at = at->parent) {
            if (!at->isVisible) return false;
        }
        return true;
    }

    void HideEditHint() {
        if (EditHintShown) GameHint::Hide();
        EditHintShown = false;
    }

    void UpdateEditHint(TLBSWidget* root, const int32_t mouseX, const int32_t mouseY) {
        if (!EditMode) {
            HideEditHint();
            return;
        }
        int action = NoAction;
        for (int id = 1; id < ActionCount && !action; id++) {
            if (HoveredButton(PaletteTiles[id])) action = id;
        }
        for (int layer = 0; layer < LayerCount && !action; layer++) {
            for (int cell = 0; cell < 8 && !action; cell++) {
                const Binding& binding = Bindings[layer][cell];
                if (binding.set && binding.action && HoveredButton(Panels[layer].slots[cell].button)) action = binding.action;
            }
        }
        if (!EditMode || !action || OtherHintShown) {
            HideEditHint();
            return;
        }
        std::vector<std::wstring> lines;
        for (const wchar_t* line : ActionHelp[action]) {
            if (line) lines.emplace_back(line);
        }
        if (lines.empty() || !GameHint::Create(CachedHost, root)) return;
        GameHint::Show(lines, mouseX, mouseY);
        GameHint::KeepOnTop();
        EditHintShown = true;
    }

    void UpdatePaletteTitle() {
        const std::wstring text = IconPicked ? L"Picked: A on a slot" : SelectedAction ? L"A on a slot to place" : L"Actions";
        if (!PaletteTitle || text == PaletteTitleShown) return;
        PaletteTitleShown = text;
        PaletteTitle->SetText(text.c_str());
    }

    void HighlightSelection() {
        for (int id = 1; id < ActionCount; id++) {
            if (!InPalette(id)) continue;
            if (!PaletteTiles[id]) continue;
            const bool selected = id == SelectedAction;
            PaletteTiles[id]->color = selected ? Color(255, 255, 220, 120) : Color(255, 255, 255, 255);
        }
    }

    void __cdecl OnPaletteClick(void* argument) {
        const uint8_t id = *static_cast<uint8_t*>(argument);
        SelectedAction = SelectedAction == id ? NoAction : id;
        IconPicked = false;
        HighlightSelection();
        UpdatePaletteTitle();
    }

    void __cdecl OnSlotClick(void* argument) {
        if (!EditMode) return;
        const auto* ref = static_cast<SlotRef*>(argument);
        if (IconPicked) {
            PlaceIcon(ref->layer, ref->cell, PickFields);
            IconPicked = false;
        } else if (SelectedAction) {
            PlaceAction(ref->layer, ref->cell, SelectedAction);
        }
        UpdatePaletteTitle();
    }

    void BuildPalette(TLBSWidget* root, const int16_t panelsRight) {
        const bool grid = AppliedGridMode;
        const int16_t tile = grid ? GridSlot : SlotSize, step = grid ? GridStep : Step, header = grid ? GridHeader : 24;
        const int rows = grid ? GridSplit : (PaletteCount + 1) / 2;
        const int columns = (PaletteCount + rows - 1) / rows;
        const auto flow = [&](const int n) { return grid ? std::pair{n / rows, n % rows} : std::pair{n % 2, n / 2}; };
        const int16_t height = static_cast<int16_t>(header + rows * step + 6);
        const int16_t width = static_cast<int16_t>((grid ? columns : 2) * step);
        const int16_t left = static_cast<int16_t>(panelsRight + (grid ? 16 : 30));
        const int16_t screen = static_cast<int16_t>(root->rect.bottom - root->rect.top);
        const int16_t top = grid ? static_cast<int16_t>(screen - GridBottom - GridSplit * GridStep - GridHeader)
                                 : static_cast<int16_t>(screen - BottomMargin - Step - SlotSize / 2 - height + SlotSize + 2 * Step - EditRaise);
        auto* container = Widget::Create<TLBSWidget>(CachedHost);
        if (!container) return;
        container->rect = {left, top, static_cast<int16_t>(left + width), static_cast<int16_t>(top + height)};
        Attach(root, container);
        PaletteContainer = container;
        PaletteTitle = AddLabel(container, -40, grid ? 6 : 0, static_cast<int16_t>(width + 80), 3, L"Actions");
        PaletteTitleShown = L"Actions";
        int placed = 0;
        for (int id = 1; id < ActionCount; id++) {
            if (!InPalette(id)) continue;
            const auto [column, row] = flow(placed);
            const int16_t x = static_cast<int16_t>(column * step);
            const int16_t y = static_cast<int16_t>(header + row * step);
            placed++;
            PaletteRefs[id] = static_cast<uint8_t>(id);
            PaletteTiles[id] = AddSquareButton(container, x, y, &OnPaletteClick, &PaletteRefs[id]);
            if (PaletteTiles[id]) PaletteTiles[id]->rect = {x, y, static_cast<int16_t>(x + tile), static_cast<int16_t>(y + tile)};
            PaletteRects[id] = {static_cast<int16_t>(left + x), static_cast<int16_t>(top + y),
                                static_cast<int16_t>(left + x + tile), static_cast<int16_t>(top + y + tile)};
            const ActionLook& look = Actions[id];
            PaletteMotions[id] = nullptr;
            PaletteMotionShown[id] = false;
            if (look.sprite) {
                AddPicture(container, *look.sprite, x, y, look.caption[0], tile);
            } else if (look.motion || IsBarSkill(static_cast<uint8_t>(id))) {
                PaletteBarRecords[id] = 0;
                if (IsBarSkill(static_cast<uint8_t>(id))) {
                    PaletteTexts[id] = AddLabel(container, static_cast<int16_t>(x - 8), static_cast<int16_t>(y + tile / 2 - 6),
                                                static_cast<int16_t>(tile + 16), 3, look.text);
                }
                if (auto* icon = Widget::Create<TNTTimeAniIcon>(CachedHost)) {
                    InitCooldownFields(icon, root);
                    const int16_t inset = grid ? 2 : 4;
                    icon->rect = {static_cast<int16_t>(x + inset), static_cast<int16_t>(y + inset),
                                  static_cast<int16_t>(x + tile - inset), static_cast<int16_t>(y + tile - inset)};
                    static_cast<TLBSWidget*>(icon)->isVisible = false;
                    Attach(container, icon);
                    PaletteMotions[id] = icon;
                }
            } else {
                AddLines(container, static_cast<int16_t>(x - 8), static_cast<int16_t>(y + tile / 2 - 6), static_cast<int16_t>(tile + 16), look.text);
            }
            if (look.caption[0]) {
                AddLabel(container, static_cast<int16_t>(x - 8), static_cast<int16_t>(y + tile - 22), static_cast<int16_t>(tile + 16), 3, look.caption);
            }
        }
        HighlightSelection();
    }

    void BuildEditBoard(TLBSWidget* root) {
        Rect area = Panels[Base].container ? Panels[Base].container->rect : Rect{};
        auto grow = [&area](const TLBSWidget* widget) {
            if (!widget) return;
            area.left = std::min(area.left, widget->rect.left);
            area.top = std::min(area.top, widget->rect.top);
            area.right = std::max(area.right, widget->rect.right);
            area.bottom = std::max(area.bottom, widget->rect.bottom);
        };
        for (const Panel& panel : Panels) grow(panel.container);
        grow(PaletteContainer);
        constexpr int16_t Margin = 12;
        auto* board = Widget::Create<TEWCustomPanelWidget>(CachedHost);
        if (!board || !SlotImage.id) return;
        const int16_t width = static_cast<int16_t>(area.right - area.left + 2 * Margin);
        const int16_t height = static_cast<int16_t>(area.bottom - area.top + 2 * Margin);
        board->rect = {static_cast<int16_t>(area.left - Margin), static_cast<int16_t>(area.top - Margin),
                       static_cast<int16_t>(area.left - Margin + width), static_cast<int16_t>(area.top - Margin + height)};
        constexpr int16_t C = 10;
        const int16_t S = static_cast<int16_t>(SlotImage.width);
        const int16_t M = static_cast<int16_t>(S - 2 * C);
        delete[] board->imageData.atlasFrames;
        board->imageData.imageName = SlotImage.id;
        board->imageData.imageWidth = S;
        board->imageData.imageHeight = static_cast<int16_t>(SlotImage.height);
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
        board->color = Color(220, 255, 255, 255);
        Attach(root, board);
        EditBoard = board;
        TLBSWidgetList* children = root->childrenList;
        const int32_t navi = children->index_of(FindNaviWidget(root));
        auto wanted = static_cast<uint32_t>(navi < 0 ? 0 : navi + 1);
        const auto lower = [&](TLBSWidget* widget) {
            if (!widget || children->index_of(widget) < 0) return;
            children->move_to_index(widget, wanted++);
        };
        lower(board);
        for (Panel& panel : Panels) lower(panel.container);
        lower(PaletteContainer);
    }

    void DestroyPalette() {
        if (EditBoard) Detach(EditBoard);
        EditBoard = nullptr;
        if (PaletteContainer) Detach(PaletteContainer);
        PaletteContainer = nullptr;
        for (auto& tile : PaletteTiles) tile = nullptr;
        for (auto& icon : PaletteMotions) icon = nullptr;
        for (auto& text : PaletteTexts) text = nullptr;
        PaletteTitle = nullptr;
        PaletteTitleShown.clear();
        SelectedAction = NoAction;
        IconPicked = false;
    }

    void PlaceAction(const int layer, const int cell, const uint8_t action) {
        if (Fixed(layer)) return;
        Binding& binding = Bindings[layer][cell];
        binding = {};
        binding.set = true;
        binding.action = action;
        Panels[layer].slots[cell].source = nullptr;
        Panels[layer].slots[cell].cooling = false;
        ApplyBinding(Panels[layer].slots[cell], binding);
        SaveBindings();
    }

    void WatchPaletteDrag(TLBSWidget* root, const int32_t mouseX, const int32_t mouseY) {
        const bool down = (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0;
        if (down && !LeftWasDown) {
            for (int id = 1; id < ActionCount; id++) {
            if (!InPalette(id)) continue;
                if (PaletteTiles[id] && Contains(PaletteRects[id], mouseX, mouseY)) {
                    DraggedAction = static_cast<uint8_t>(id);
                    DragStartX = mouseX;
                    DragStartY = mouseY;
                }
            }
        }
        const bool moved = DraggedAction && (std::abs(mouseX - DragStartX) > 4 || std::abs(mouseY - DragStartY) > 4);
        if (down && moved) {
            if (!DragLabel && (DragLabel = AddLabel(root, 0, 0, 80, 3, OneLine(Actions[DraggedAction].text).c_str()))) {
                DragLabel->textColor = Color(255, 255, 220, 120);
            }
            if (DragLabel) {
                const int16_t x = static_cast<int16_t>(mouseX - 40), y = static_cast<int16_t>(mouseY - 20);
                if (DragLabel->rect.left != x || DragLabel->rect.top != y) DragLabel->rect = {x, y, static_cast<int16_t>(x + 80), static_cast<int16_t>(y + 30)};
            }
        }
        if (!down && LeftWasDown && DraggedAction) {
            if (moved) {
                for (int layer = 0; layer < LayerCount; layer++) {
                    for (int cell = 0; cell < 8; cell++) {
                        if (Contains(Panels[layer].slots[cell].rect, mouseX, mouseY)) PlaceAction(layer, cell, DraggedAction);
                    }
                }
            }
            DraggedAction = NoAction;
            if (DragLabel) {
                Detach(DragLabel);
                DragLabel = nullptr;
            }
        }
        LeftWasDown = down;
    }

    void WatchRightClick(const int32_t mouseX, const int32_t mouseY) {
        const bool down = (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0;
        if (down && !RightWasDown) {
            for (int layer = 0; layer < LayerCount; layer++) {
                for (int cell = 0; cell < 8; cell++) {
                    if (Contains(Panels[layer].slots[cell].rect, mouseX, mouseY)) ClearSlot(layer, cell);
                }
            }
        }
        RightWasDown = down;
    }
}
