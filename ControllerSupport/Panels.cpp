#include "Game.h"
#include "Camera.h"
#include "Input.h"
#include "Targeting.h"
#include "Safety.h"
#include "Overlay.h"

namespace ControllerSupport::Overlay {
    Image Load(const char* name) {
        Image image;
        image.id = LoadUiImageResource(name, image.width, image.height);
        return image;
    }

    bool IsBarSkill(const uint8_t action) {
        return action >= PetSkill1 && action <= Linker5;
    }

    void LoadImages() {
        if (ImagesLoaded) return;
        ImagesLoaded = true;
        SlotImage = Load("SLOT");
        for (int i = 0; i < 8; i++) CellGlyphs[i] = Load(Cells[i].glyph);
        LayerGlyphs[RB][0] = Load("XBOX_RB");
        LayerGlyphs[LT][0] = Load("XBOX_LT");
        LayerGlyphs[RT][0] = Load("XBOX_RT");
        LayerGlyphs[LB][0] = Load("XBOX_LB");
        LayerGlyphs[LTRT][0] = LayerGlyphs[LT][0];
        LayerGlyphs[LTRT][1] = LayerGlyphs[RT][0];
        LayerGlyphs[LTRB][0] = LayerGlyphs[LT][0];
        LayerGlyphs[LTRB][1] = LayerGlyphs[RB][0];
        LayerGlyphs[LBRB][0] = LayerGlyphs[LB][0];
        LayerGlyphs[LBRB][1] = LayerGlyphs[RB][0];
        LayerGlyphs[LBRT][0] = LayerGlyphs[LB][0];
        LayerGlyphs[LBRT][1] = LayerGlyphs[RT][0];
        const char* smallGlyphs[LayerCount][2] = {{}, {"XBOX_RB_SMALL"}, {"XBOX_LT_SMALL"}, {"XBOX_RT_SMALL"}, {"XBOX_LB_SMALL"},
                                            {"XBOX_LT_SMALL", "XBOX_RT_SMALL"}, {"XBOX_LT_SMALL", "XBOX_RB_SMALL"},
                                            {"XBOX_LB_SMALL", "XBOX_RB_SMALL"}, {"XBOX_LB_SMALL", "XBOX_RT_SMALL"}};
        for (int layer = 0; layer < LayerCount; layer++) {
            for (int k = 0; k < 2; k++) if (smallGlyphs[layer][k]) GridGlyphs[layer][k] = Load(smallGlyphs[layer][k]);
        }
    }

    void Attach(TLBSWidget* parent, TLBSWidget* child) {
        child->parent = parent;
        parent->childrenList->push_back(child);
    }

    void Detach(TLBSWidget* widget) {
        if (TLBSWidget* parent = widget->parent; parent && parent->childrenList
            && parent->childrenList->index_of(widget) >= 0) {
            parent->childrenList->remove(widget);
        }
    }

    TEWLabel* AddLabel(TLBSWidget* parent, const int16_t x, const int16_t textY, const int16_t width,
                       const uint8_t alignment, const wchar_t* text) {
        TEWLabel* label = Widget::Create<TEWLabel>(CachedHost);
        if (!label) return nullptr;
        label->rect = {x, static_cast<int16_t>(textY + TextNudge), static_cast<int16_t>(x + width),
                       static_cast<int16_t>(textY + TextNudge + 30)};
        label->textAlignment = alignment;
        label->pxPerLine = width;
        label->SetText(text);
        Attach(parent, label);
        return label;
    }

    TEWCustomPanelWidget* AddFrame(TLBSWidget* parent) {
        static Image image;
        if (!image.id) image = Load("FRAME");
        if (!image.id) return nullptr;
        auto* frame = Widget::Create<TEWCustomPanelWidget>(CachedHost);
        if (!frame) return nullptr;
        constexpr int16_t C = 8;
        const auto S = static_cast<int16_t>(image.width);
        const auto M = static_cast<int16_t>(S - 2 * C);
        delete[] frame->imageData.atlasFrames;
        frame->imageData.imageName = image.id;
        frame->imageData.imageWidth = S;
        frame->imageData.imageHeight = static_cast<int16_t>(image.height);
        frame->imageData.frameCount = 9;
        frame->imageData.atlasFrames = new AtlasFrame[9]{
            {C, C, M, M}, {0, 0, C, C}, {C, 0, M, C}, {static_cast<int16_t>(S - C), 0, C, C},
            {static_cast<int16_t>(S - C), C, C, M}, {static_cast<int16_t>(S - C), static_cast<int16_t>(S - C), C, C},
            {C, static_cast<int16_t>(S - C), M, C}, {0, static_cast<int16_t>(S - C), C, C}, {0, C, C, M},
        };
        frame->sliceCount = 1;
        frame->drawMode = 5;
        frame->isMoveable = false;
        frame->isInteractable = false;
        frame->isVisible = false;
        Attach(parent, frame);
        return frame;
    }

    void PlaceFrame(TEWCustomPanelWidget* frame, const Rect& rect) {
        if (!frame) return;
        const auto middleWidth = static_cast<uint16_t>(rect.right - rect.left - 16);
        const auto middleHeight = static_cast<uint16_t>(rect.bottom - rect.top - 16);
        frame->nineSliceInfo = {middleWidth, middleHeight, static_cast<uint16_t>(8 + middleWidth),
                                static_cast<uint16_t>(8 + middleHeight), 8, 8, 8, 8};
        frame->rect = rect;
    }

    // Action names are up to three lines split on '\n', kept centred on where a single line would sit.
    constexpr int16_t LineHeight = 12;

    int LineCount(const wchar_t* text) {
        int count = 1;
        for (const wchar_t* c = text; *c; c++) count += *c == L'\n';
        return std::min(count, 3);
    }

    void SetLines(TEWLabel* const (&lines)[3], const wchar_t* text, const int16_t top) {
        const int count = LineCount(text);
        const wchar_t* start = text;
        for (int i = 0; i < 3; i++) {
            const wchar_t* end = start;
            while (*end && *end != L'\n') end++;
            const std::wstring line = i < count ? std::wstring(start, end) : std::wstring();
            if (*end) start = end + 1;
            else start = end;
            if (!lines[i]) continue;
            lines[i]->SetText(line.c_str());
            const auto y = static_cast<int16_t>(top - (count - 1) * LineHeight / 2 + i * LineHeight + TextNudge);
            lines[i]->rect.bottom = static_cast<int16_t>(y + (lines[i]->rect.bottom - lines[i]->rect.top));
            lines[i]->rect.top = y;
        }
    }

    void AddLines(TLBSWidget* parent, const int16_t x, const int16_t top, const int16_t width, const wchar_t* text) {
        TEWLabel* lines[3]{};
        for (int i = 0; i < LineCount(text); i++) lines[i] = AddLabel(parent, x, top, width, 3, L"");
        SetLines(lines, text, top);
    }

    std::wstring OneLine(const wchar_t* text) {
        std::wstring line(text);
        std::ranges::replace(line, L'\n', L' ');
        return line;
    }

    TEWControlWidget* AddSprite(TLBSWidget* parent, const int image, const AtlasFrame& frame, const int16_t x,
                                const int16_t y, const int16_t imageWidth, const int16_t imageHeight) {
        auto* sprite = Widget::Create<TEWControlWidget>(CachedHost);
        if (!sprite) return nullptr;
        delete[] sprite->imageData.atlasFrames;
        sprite->imageData.imageName = image;
        sprite->imageData.imageWidth = imageWidth;
        sprite->imageData.imageHeight = imageHeight;
        sprite->imageData.frameCount = 1;
        sprite->imageData.atlasFrames = new AtlasFrame[1]{frame};
        sprite->rect = {x, y, static_cast<int16_t>(x + frame.width), static_cast<int16_t>(y + frame.height)};
        Attach(parent, sprite);
        return sprite;
    }

    TEWControlWidget* AddImage(TLBSWidget* parent, const Image& image, const int16_t x, const int16_t y) {
        if (!image.id) return nullptr;
        return AddSprite(parent, image.id, AtlasFrame{0, 0, static_cast<int16_t>(image.width), static_cast<int16_t>(image.height)},
                         x, y, static_cast<int16_t>(image.width), static_cast<int16_t>(image.height));
    }

    void PlacePicture(TEWCustomPanelWidget* picture, const Sprite& sprite, const int16_t left, const int16_t top,
                      const bool captioned, const int16_t box) {
        picture->imageData.imageName = sprite.image;
        picture->imageData.imageWidth = sprite.imageSize;
        picture->imageData.imageHeight = sprite.imageSize;
        picture->imageData.atlasFrames[0] = sprite.frame;
        const int16_t nudge = box == SlotSize ? (captioned ? -4 : 4) : 0;
        const int16_t x = static_cast<int16_t>(left + (box - sprite.width) / 2);
        const int16_t y = static_cast<int16_t>(top + (box - sprite.height) / 2 + nudge);
        picture->rect = {x, y, static_cast<int16_t>(x + sprite.width), static_cast<int16_t>(y + sprite.height)};
    }

    TEWCustomPanelWidget* AddPicture(TLBSWidget* parent, const Sprite& sprite, const int16_t left, const int16_t top,
                                     const bool captioned, const int16_t box) {
        auto* picture = Widget::Create<TEWCustomPanelWidget>(CachedHost);
        if (!picture) return nullptr;
        delete[] picture->imageData.atlasFrames;
        picture->imageData.frameCount = 1;
        picture->imageData.atlasFrames = new AtlasFrame[1]{sprite.frame};
        picture->drawMode = 0;
        picture->isMoveable = false;
        picture->isInteractable = false;
        PlacePicture(picture, sprite, left, top, captioned, box);
        Attach(parent, picture);
        return picture;
    }

    void ApplyBinding(SlotView& slot, const Binding& binding) {
        const ActionLook& look = Actions[binding.set ? binding.action : NoAction];
        SetLines(slot.text, look.text, slot.textTop);
        if (slot.caption) slot.caption->SetText(look.caption);
        if (slot.actionIcon && look.sprite) PlacePicture(slot.actionIcon, *look.sprite, slot.inset, slot.inset, look.caption[0], slot.size);
        slot.motion = 0;
        slot.barRecord = 0;
        slot.recast = 0;
        if (!slot.icon || !binding.set || binding.action) return;
        static_cast<TLBSWidget*>(slot.icon)->isInteractable = true;
        auto* bytes = reinterpret_cast<uint8_t*>(slot.icon);
        // Never copy 0x78..0x97, it's mouse state from the drag and makes hovering start a drag.
        std::memcpy(bytes + 0x70, binding.fields + (0x70 - BindingFirst), 0x78 - 0x70);
        std::memcpy(bytes + 0x98, binding.fields + (0x98 - BindingFirst), 0xBC - 0x98);
        *reinterpret_cast<TNTTimeAniIcon**>(bytes + 0x74) = slot.icon;
        slot.source = nullptr;
        slot.icon->resized = true;
        StopCooldown(slot.icon);
        slot.cooling = false;
    }

    TEWGraphicButtonWidget* AddSquareButton(TLBSWidget* parent, const int16_t x, const int16_t y,
                                            const WidgetKit::ClickFn onClick, void* argument) {
        if (!SlotImage.id) return nullptr;
        auto* button = Widget::Create<TEWGraphicButtonWidget>(CachedHost);
        if (!button) return nullptr;
        const AtlasFrame whole{0, 0, static_cast<int16_t>(SlotImage.width), static_cast<int16_t>(SlotImage.height)};
        delete[] button->imageData.atlasFrames;
        button->imageData.imageName = SlotImage.id;
        button->imageData.imageWidth = static_cast<int16_t>(SlotImage.width);
        button->imageData.imageHeight = static_cast<int16_t>(SlotImage.height);
        button->imageData.frameCount = 3;
        button->imageData.atlasFrames = new AtlasFrame[3]{whole, whole, whole};
        button->drawMode = 0;
        button->rect = {x, y, static_cast<int16_t>(x + SlotSize), static_cast<int16_t>(y + SlotSize)};
        WidgetKit::SetOnClick(button, onClick, argument);
        Attach(parent, button);
        return button;
    }

    void AddClickAbsorber(TLBSWidget* container) {
        const int16_t width = static_cast<int16_t>(container->rect.right - container->rect.left);
        const int16_t height = static_cast<int16_t>(container->rect.bottom - container->rect.top);
        TEWGraphicButtonWidget* backing = AddSquareButton(container, 0, 0, [](void*) {}, nullptr);
        if (!backing) return;
        backing->rect = {0, 0, width, height};
        backing->color = Color(170, 20, 20, 20);
    }

    void Build(Panel& panel, TLBSWidget* root, const Image (&title)[2], const int layer, const int16_t lift,
               const int16_t shift, const Binding (&bindings)[8], const int gridRow) {
        const int16_t centreX = static_cast<int16_t>((root->rect.right - root->rect.left) / 2 + shift);
        const int16_t centreY = static_cast<int16_t>(root->rect.bottom - root->rect.top - BottomMargin - lift);
        const bool grid = gridRow >= 0;
        const int block = gridRow >= GridSplit ? 1 : 0, rowInBlock = gridRow - block * GridSplit;
        const bool firstRow = grid && rowInBlock == 0;
        const int16_t blockWidth = GridLabel + 8 * GridStep;
        const auto gridLeft = static_cast<int16_t>((root->rect.right - root->rect.left) / 2 - blockWidth - GridGap / 2 + block * (blockWidth + GridGap));
        const auto gridTop = static_cast<int16_t>(root->rect.bottom - root->rect.top - GridBottom - GridSplit * GridStep + rowInBlock * GridStep);
        const int16_t size = grid ? GridSlot : SlotSize;
        const int16_t left = grid ? static_cast<int16_t>(gridLeft - PanelSpill)
                                  : static_cast<int16_t>(centreX - CrossGap / 2 - Step - SlotSize / 2 + GlyphOffset - PanelSpill);
        const int16_t top = grid ? static_cast<int16_t>(gridTop - (firstRow ? GridHeader : 0))
                                 : static_cast<int16_t>(centreY - Step - SlotSize / 2 + GlyphOffset - PanelSpill);
        const int16_t right = grid ? static_cast<int16_t>(gridLeft + blockWidth + PanelSpill)
                                   : static_cast<int16_t>(centreX + CrossGap / 2 + Step + SlotSize / 2 + PanelSpill);
        const int16_t bottom = grid ? static_cast<int16_t>(gridTop + GridSlot)
                                    : static_cast<int16_t>(centreY + Step + SlotSize / 2 + PanelSpill);
        auto* container = Widget::Create<TLBSWidget>(CachedHost);
        if (!container) return;
        container->rect = {left, top, right, bottom};
        container->isVisible = false;
        Attach(root, container);
        panel.container = container;

        for (int i = 0; i < 8; i++) {
            const int16_t x = grid ? static_cast<int16_t>(gridLeft + GridLabel + GridColumn[i] * GridStep)
                                   : static_cast<int16_t>(centreX + Cells[i].dx - SlotSize / 2);
            const int16_t y = grid ? gridTop : static_cast<int16_t>(centreY + Cells[i].dy - SlotSize / 2);
            SlotView& slot = panel.slots[i];
            slot = {};
            slot.rect = {x, y, static_cast<int16_t>(x + size), static_cast<int16_t>(y + size)};
            auto* group = Widget::Create<TLBSWidget>(CachedHost);
            if (!group) continue;
            const int16_t In = grid ? 0 : -GlyphOffset;
            const int16_t gx = static_cast<int16_t>(x - In - left);
            const int16_t gy = static_cast<int16_t>(y - In - top);
            group->rect = {gx, gy, static_cast<int16_t>(gx + size + In), static_cast<int16_t>(gy + size + In)};
            Attach(container, group);
            slot.group = group;
            slot.inset = In;
            slot.size = size;
            SlotRefs[layer][i] = {layer, i};
            if (TEWGraphicButtonWidget* button = AddSquareButton(group, In, In, &OnSlotClick, &SlotRefs[layer][i])) {
                button->rect = {In, In, static_cast<int16_t>(In + size), static_cast<int16_t>(In + size)};
                slot.button = button;
            }
            slot.actionIcon = AddPicture(group, PetFollowSprite, In, In, false);
            if (slot.actionIcon) slot.actionIcon->isVisible = false;
            slot.textTop = static_cast<int16_t>(In + size / 2 - 2);
            for (TEWLabel*& line : slot.text) line = AddLabel(group, In - 8, slot.textTop, size + 16, 3, L"");
            if (auto* icon = Widget::Create<TNTTimeAniIcon>(CachedHost)) {
                InitCooldownFields(icon, root);
                const int16_t inset = grid ? 2 : 4;
                icon->rect = {static_cast<int16_t>(In + inset), static_cast<int16_t>(In + inset),
                              static_cast<int16_t>(In + size - inset), static_cast<int16_t>(In + size - inset)};
                static_cast<TLBSWidget*>(icon)->isVisible = false;
                Attach(group, icon);
                slot.icon = icon;
            }
            slot.caption = AddLabel(group, In - 8, In + size - 22, size + 16, 3, L"");
            if (slot.caption) slot.caption->isVisible = false;
            ApplyBinding(slot, bindings[i]);
            if (!grid) slot.glyph = AddImage(group, CellGlyphs[i], 0, 0);
            if (firstRow) {
                AddImage(container, CellGlyphs[i], static_cast<int16_t>(x - left + (size - CellGlyphs[i].width) / 2),
                         static_cast<int16_t>(gridTop - top - GridHeader + (GridHeader - CellGlyphs[i].height) / 2));
            }
        }
        for (SlotView& slot : panel.slots) {
            slot.glowBase = {static_cast<int16_t>(slot.rect.left - left), static_cast<int16_t>(slot.rect.top - top),
                             static_cast<int16_t>(slot.rect.right - left), static_cast<int16_t>(slot.rect.bottom - top)};
            slot.glow = AddFrame(container);
            slot.ripple = AddFrame(container);
        }
        if (grid) {
            auto x = static_cast<int16_t>(gridLeft - left);
            const auto y = static_cast<int16_t>(gridTop - top + GridSlot / 2);
            if (!GridGlyphs[layer][0].id) AddLabel(container, x, static_cast<int16_t>(y - 8), GridLabel - 4, 1, L"Base");
            for (const Image& image : GridGlyphs[layer]) {
                if (!image.id) continue;
                AddImage(container, image, x, static_cast<int16_t>(y - image.height / 2));
                x = static_cast<int16_t>(x + image.width);
            }
        } else if (title[1].id) {
            constexpr int16_t Half = 40;
            panel.titles[0] = AddImage(container, title[0], static_cast<int16_t>(centreX - title[0].width / 2 - left),
                                       static_cast<int16_t>(centreY - Half - title[0].height / 2 - top));
            panel.titles[1] = AddImage(container, title[1], static_cast<int16_t>(centreX - title[1].width / 2 - left),
                                       static_cast<int16_t>(centreY + Half - title[1].height / 2 - top));
            panel.titles[2] = AddLabel(container, static_cast<int16_t>(centreX - 20 - left), static_cast<int16_t>(centreY - 8 - top), 40, 3, L"+");
        } else if (title[0].id) {
            panel.titles[0] = AddImage(container, title[0], static_cast<int16_t>(centreX - title[0].width / 2 - left),
                                       static_cast<int16_t>(centreY - title[0].height / 2 - top));
        }
        if (AppliedPeekMode && !grid && !EditMode) {
            for (int k = 0; k < 2; k++) {
                if (GridGlyphs[layer][k].id) panel.peekTitles[k] = AddImage(container, GridGlyphs[layer][k], 0, 0);
            }
            if (!panel.peekTitles[0]) panel.peekTitles[0] = AddLabel(container, 0, 0, 40, 3, L"Base");
            for (TLBSWidget* badge : panel.peekTitles) {
                if (badge) badge->isVisible = false;
            }
        }
        panel.place = Full;
    }

    void LayOut(Panel& panel, const TLBSWidget* root, const int place) {
        if (!panel.container || panel.place == place) return;
        panel.place = place;
        const bool peek = place != Full;
        const int16_t centreX = static_cast<int16_t>((root->rect.right - root->rect.left) / 2);
        const int16_t centreY = static_cast<int16_t>(root->rect.bottom - root->rect.top - BottomMargin);
        const int16_t diamond = 2 * PeekStep + PeekSlot;
        const int16_t peekX = static_cast<int16_t>(centreX + (place == PeekLeft ? -CrossGap / 2 : CrossGap / 2));
        const int16_t peekY = static_cast<int16_t>(centreY - Step - SlotSize / 2 + GlyphOffset - PeekGap - diamond / 2);
        const int16_t left = peek ? static_cast<int16_t>(peekX - diamond - PeekSep / 2 - 4)
                                  : static_cast<int16_t>(centreX - CrossGap / 2 - Step - SlotSize / 2 + GlyphOffset - PanelSpill);
        const int16_t top = peek ? static_cast<int16_t>(peekY - diamond / 2 - 4)
                                 : static_cast<int16_t>(centreY - Step - SlotSize / 2 + GlyphOffset - PanelSpill);
        const int16_t right = peek ? static_cast<int16_t>(peekX + diamond + PeekSep / 2 + 4)
                                   : static_cast<int16_t>(centreX + CrossGap / 2 + Step + SlotSize / 2 + PanelSpill);
        const int16_t bottom = peek ? static_cast<int16_t>(peekY + diamond / 2 + 4)
                                    : static_cast<int16_t>(centreY + Step + SlotSize / 2 + PanelSpill);
        panel.container->rect = {left, top, right, bottom};
        for (int i = 0; i < 8; i++) {
            SlotView& slot = panel.slots[i];
            const int16_t size = peek ? PeekSlot : SlotSize;
            const int16_t in = peek ? 0 : static_cast<int16_t>(-GlyphOffset);
            int16_t x, y;
            if (peek) {
                const int16_t side = i < 4 ? -CrossGap / 2 : CrossGap / 2;
                const int16_t crossX = static_cast<int16_t>(peekX + (i < 4 ? -1 : 1) * (diamond + PeekSep) / 2);
                x = static_cast<int16_t>(crossX + (Cells[i].dx - side) / Step * PeekStep - PeekSlot / 2);
                y = static_cast<int16_t>(peekY + Cells[i].dy / Step * PeekStep - PeekSlot / 2);
            } else {
                x = static_cast<int16_t>(centreX + Cells[i].dx - SlotSize / 2);
                y = static_cast<int16_t>(centreY + Cells[i].dy - SlotSize / 2);
            }
            slot.peek = peek;
            slot.size = size;
            slot.inset = in;
            slot.rect = {x, y, static_cast<int16_t>(x + size), static_cast<int16_t>(y + size)};
            slot.glowBase = {static_cast<int16_t>(x - left), static_cast<int16_t>(y - top), static_cast<int16_t>(x + size - left),
                             static_cast<int16_t>(y + size - top)};
            slot.glowShown = slot.rippleShown = -1;
            if (slot.group) {
                const auto gx = static_cast<int16_t>(x - in - left), gy = static_cast<int16_t>(y - in - top);
                slot.group->rect = {gx, gy, static_cast<int16_t>(gx + size + in), static_cast<int16_t>(gy + size + in)};
            }
            if (slot.button) slot.button->rect = {in, in, static_cast<int16_t>(in + size), static_cast<int16_t>(in + size)};
            const int16_t inset = peek ? 1 : 4;
            if (slot.icon) {
                slot.icon->rect = {static_cast<int16_t>(in + inset), static_cast<int16_t>(in + inset),
                                   static_cast<int16_t>(in + size - inset), static_cast<int16_t>(in + size - inset)};
            }
            if (slot.actionIcon) {
                const Binding& binding = Bindings[&panel - Panels][i];
                const ActionLook& look = Actions[binding.set ? binding.action : NoAction];
                if (peek) slot.actionIcon->rect = {2, 2, static_cast<int16_t>(size - 2), static_cast<int16_t>(size - 2)};
                else if (look.sprite) PlacePicture(slot.actionIcon, *look.sprite, in, in, look.caption[0], size);
            }
            SetShown(slot.glyph, !peek);
        }
        for (TLBSWidget* title : panel.titles) SetShown(title, !peek);
        const int titles = (panel.peekTitles[0] ? 1 : 0) + (panel.peekTitles[1] ? 1 : 0);
        for (int k = 0; k < 2; k++) {
            TLBSWidget* badge = panel.peekTitles[k];
            if (!badge) continue;
            const int16_t w = static_cast<int16_t>(badge->rect.right - badge->rect.left);
            const int16_t h = static_cast<int16_t>(badge->rect.bottom - badge->rect.top);
            const int16_t shift = titles == 2 ? static_cast<int16_t>(k ? h / 2 + 1 : -h / 2 - 1) : 0;
            const auto tx = static_cast<int16_t>(peekX - left - w / 2);
            const auto ty = static_cast<int16_t>(peekY - top - (h > 20 ? h / 2 : 8) + shift);
            badge->rect = {tx, ty, static_cast<int16_t>(tx + w), static_cast<int16_t>(ty + h)};
            SetShown(badge, peek);
        }
    }

    void SetShown(TLBSWidget* widget, const bool shown) {
        if (widget && widget->isVisible != shown) widget->isVisible = shown;
    }

    void ShowSlot(SlotView& slot, const Binding& binding) {
        SetShown(slot.group, !AppliedGridMode || EditMode || binding.set);
        const bool skill = binding.set && !binding.action && !slot.missing;
        const bool action = binding.set && binding.action;
        const ActionLook& look = Actions[action ? binding.action : NoAction];
        const bool motion = action && ((look.motion && slot.motion == look.motion) || (IsBarSkill(binding.action) && slot.barRecord));
        const bool pictured = action && look.sprite;
        SetShown(slot.icon, skill || motion);
        SetShown(slot.actionIcon, pictured);
        SetShown(slot.caption, action && look.caption[0] && !slot.peek);
        for (TEWLabel* line : slot.text) SetShown(line, action && !pictured && !motion && !slot.peek);
    }

    void Show(Panel& panel, const bool shown, const Binding (&bindings)[8]) {
        if (!shown && !panel.shown && (!panel.container || !panel.container->isVisible)) return;
        for (int i = 0; i < 8; i++) ShowSlot(panel.slots[i], bindings[i]);
        if (panel.shown == shown || !panel.container) return;
        panel.shown = shown;
        panel.container->isVisible = shown;
    }

    void ShowFrame(TEWCustomPanelWidget* frame, const Rect& base, const int out, const int alpha, int16_t& shown) {
        if (!frame) return;
        const auto key = static_cast<int16_t>(alpha <= 0 ? 0 : out << 8 | alpha);
        if (key == shown) return;
        shown = key;
        SetShown(frame, alpha > 0);
        if (alpha <= 0) return;
        PlaceFrame(frame, {static_cast<int16_t>(base.left - out), static_cast<int16_t>(base.top - out),
                           static_cast<int16_t>(base.right + out), static_cast<int16_t>(base.bottom + out)});
        frame->color = Color(static_cast<uint8_t>(alpha), 255, 255, 255);
    }

    void UpdateGlow(const int layer, const XINPUT_GAMEPAD& pad) {
        constexpr float FadeIn = 70.0f, FadeOut = 220.0f;
        constexpr DWORD RippleTime = 320;
        static DWORD last = GetTickCount();
        const DWORD now = GetTickCount();
        const auto elapsed = static_cast<float>(std::min<DWORD>(now - last, 100));
        last = now;
        for (int l = 0; l < LayerCount; l++) {
            for (int i = 0; i < 8; i++) {
                SlotView& slot = Panels[l].slots[i];
                const bool held = l == layer && (pad.wButtons & CellButtons[i]);
                if (held && !slot.held) slot.pressTick = now;
                slot.held = held;
                slot.glowLevel = held ? std::min(1.0f, slot.glowLevel + elapsed / FadeIn) : std::max(0.0f, slot.glowLevel - elapsed / FadeOut);
                if (l != layer) slot.glowLevel = 0.0f;
                ShowFrame(slot.glow, slot.glowBase, 4, static_cast<int>(slot.glowLevel * 15) * 17, slot.glowShown);
                const DWORD age = now - slot.pressTick;
                if (l == layer && slot.pressTick && age < RippleTime) {
                    const float p = static_cast<float>(age) / RippleTime;
                    const float eased = 1.0f - (1.0f - p) * (1.0f - p);
                    ShowFrame(slot.ripple, slot.glowBase, 4 + static_cast<int>(eased * 14), static_cast<int>((1.0f - p) * 15) * 15,
                              slot.rippleShown);
                } else {
                    slot.pressTick = 0;
                    ShowFrame(slot.ripple, slot.glowBase, 0, 0, slot.rippleShown);
                }
            }
        }
    }

    void Destroy(Panel& panel) {
        if (panel.container) Detach(panel.container);
        panel = {};
    }
}
