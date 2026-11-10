#include "Settings.h"
#include "Camera.h"
#include "Input.h"
#include "Overlay.h"
#include "PetStay.h"
#include "GameHint.h"
#include "TEWButtonWidget.h"
#include "TEWEditWidget.h"

namespace ControllerSupport::Settings {
    namespace {
        constexpr uint16_t WindowWidth = 300;
        constexpr uint16_t WindowHeight = 270;
        constexpr int16_t PageX = 16;
        constexpr int16_t PageWidth = 268;
        constexpr int TabCount = 3;
        constexpr const wchar_t* TabNames[TabCount] = {L"General", L"Sticks", L"Chat"};
        const Color HelpColor(255, 150, 200, 255);
        const Color GreyText(255, 160, 160, 160);

        struct Help {
            TEWGraphicButtonWidget* Hit;
            std::vector<std::wstring> Lines;
        };

        struct ToggleRow {
            bool* Value;
            const char* Key;
            TEWGraphicButtonWidget* Box;
            bool Shown;
        };

        TLBSWidget* AttachedRoot = nullptr;
        TEWCustomPanelWidget* Window = nullptr;
        WidgetKit::GameTab Tabs[TabCount];
        TLBSWidget* Pages[TabCount]{};
        std::vector<Help> Helps;
        std::vector<ToggleRow> Toggles;
        WidgetKit::Slider* Sliders[3]{};
        WidgetKit::Dropdown* StyleDropdown = nullptr;
        TEWLabel* NowLabel = nullptr;
        std::wstring NowText;
        WidgetKit::EditBox CommandBoxes[2]{};
        std::wstring CommandTexts[2];
        std::string CommandsShownFor;
        WidgetKit::WindowRaiser Raiser;

        int LeftPercent = DefaultLeftDeadzone;
        int RightPercent = DefaultRightDeadzone;
        int TriggerPercent = DefaultTriggerThreshold;
        int OpenTab = 0;
        int16_t SavedX = 300;
        int16_t SavedY = 120;
        ULONGLONG PlaceChecked = 0;
        ULONGLONG NowChecked = 0;
        ULONGLONG CommandsChecked = 0;
        bool PendingToggle = false;
        bool HiddenForLoad = false;
        bool OpenBeforeLoad = false;
        bool HintShown = false;

        int ReadInt(const char* key, const int fallback) {
            return static_cast<int>(GetPrivateProfileIntA("Settings", key, fallback, Overlay::IniPath().c_str()));
        }

        void WriteInt(const char* key, const int value) {
            WritePrivateProfileStringA("Settings", key, std::to_string(value).c_str(), Overlay::IniPath().c_str());
        }

        void Show(TLBSWidget* widget, const bool visible) {
            if (widget && widget->isVisible != visible) widget->isVisible = visible;
        }

        bool Hovered(const TEWGraphicButtonWidget* area) {
            if (!area || !area->hovered) return false;
            for (const TLBSWidget* at = area; at; at = at->parent) {
                if (!at->isVisible) return false;
            }
            return true;
        }

        TEWLabel* AddLabel(TLBSWidget* parent, const int16_t x, const int16_t y, const int16_t width, const wchar_t* text) {
            TEWLabel* label = Widget::Create<TEWLabel>(CachedHost);
            if (!label) return nullptr;
            label->rect = {x, y, static_cast<int16_t>(x + width), static_cast<int16_t>(y + 30)};
            label->textAlignment = 1;
            label->pxPerLine = width;
            label->SetText(text);
            Overlay::Attach(parent, label);
            return label;
        }

        TEWGraphicButtonWidget* AddHitArea(TLBSWidget* parent, const int16_t x, const int16_t y, const int16_t width, const int16_t height) {
            auto* area = Widget::Create<TEWGraphicButtonWidget>(CachedHost);
            if (!area) return nullptr;
            delete[] area->imageData.atlasFrames;
            area->imageData.imageName = 1593835568;
            area->imageData.frameCount = 3;
            area->imageData.atlasFrames = new AtlasFrame[3]{{279, 1, 1, 1}, {279, 1, 1, 1}, {279, 1, 1, 1}};
            area->drawMode = 0;
            area->color = Color(0, 255, 255, 255);
            area->rect = {x, y, static_cast<int16_t>(x + width), static_cast<int16_t>(y + height)};
            Overlay::Attach(parent, area);
            return area;
        }

        void AddHelp(TLBSWidget* parent, const int16_t x, const int16_t y, std::vector<std::wstring> lines) {
            if (TEWLabel* mark = AddLabel(parent, x, static_cast<int16_t>(y - 1), 22, L"(?)")) mark->textColor = HelpColor;
            Helps.push_back({AddHitArea(parent, x, y, 22, 15), std::move(lines)});
        }

        void AddTitle(TLBSWidget* parent, const int16_t y, const wchar_t* text, std::vector<std::wstring> lines) {
            const auto width = static_cast<int16_t>(WidgetKit::MeasureText(1, text) + 2);
            AddLabel(parent, PageX, y, width, text);
            lines.insert(lines.begin(), text);
            AddHelp(parent, static_cast<int16_t>(PageX + width + 1), y, std::move(lines));
        }

        TEWGraphicButtonWidget* FindBox(const TLBSWidget* group) {
            if (!group || !group->childrenList || !group->childrenList->count) return nullptr;
            return static_cast<TEWGraphicButtonWidget*>(group->childrenList->list[0]);
        }

        void __cdecl OnToggle(void* argument) {
            const ToggleRow& toggle = Toggles[reinterpret_cast<intptr_t>(argument)];
            if (toggle.Key) WriteInt(toggle.Key, *toggle.Value ? 1 : 0);
            if (toggle.Value == &PetStay::Enabled && !PetStay::Enabled) PetStay::Disarm();
        }

        void AddToggle(TLBSWidget* parent, const int16_t y, const wchar_t* text, bool* value, const char* key,
                       std::vector<std::wstring> lines) {
            const auto textWidth = static_cast<int16_t>(WidgetKit::MeasureText(1, text) + 4);
            const auto index = static_cast<intptr_t>(Toggles.size());
            Toggles.push_back({value, key, nullptr, *value});
            TLBSWidget* group = WidgetKit::CreateLabeledCheckbox(CachedHost, PageX, y, text, textWidth, value, &OnToggle,
                                                                 reinterpret_cast<void*>(index));
            if (!group) return;
            Overlay::Attach(parent, group);
            Toggles.back().Box = FindBox(group);
            lines.insert(lines.begin(), text);
            AddHelp(parent, static_cast<int16_t>(PageX + 19 + textWidth), y, std::move(lines));
        }

        void ApplyDeadzones() {
            SetDeadzones(LeftPercent, RightPercent, TriggerPercent);
        }

        void __cdecl OnSlider(void* argument, int) {
            ApplyDeadzones();
            static constexpr const char* Keys[] = {"LeftDeadzone", "RightDeadzone", "TriggerThreshold"};
            const int* values[] = {&LeftPercent, &RightPercent, &TriggerPercent};
            const auto index = reinterpret_cast<intptr_t>(argument);
            WriteInt(Keys[index], *values[index]);
        }

        WidgetKit::Slider* AddSlider(TLBSWidget* parent, const int16_t y, int* value, const int min, const int max, const intptr_t index) {
            WidgetKit::Slider::Desc desc;
            desc.X = PageX;
            desc.Y = y;
            desc.Width = 222;
            desc.Min = min;
            desc.Max = max;
            desc.Step = 1;
            desc.Value = value;
            desc.ValueWidth = 40;
            desc.Suffix = L" %";
            desc.OnChange = &OnSlider;
            desc.Argument = reinterpret_cast<void*>(index);
            WidgetKit::Slider* slider = WidgetKit::Slider::Create(CachedHost, desc);
            if (slider) Overlay::Attach(parent, slider->Widget());
            return slider;
        }

        void __cdecl OnReset(void*) {
            const int defaults[] = {DefaultLeftDeadzone, DefaultRightDeadzone, DefaultTriggerThreshold};
            for (intptr_t i = 0; i < 3; i++) {
                if (Sliders[i]) Sliders[i]->SetValue(defaults[i]);
                OnSlider(reinterpret_cast<void*>(i), defaults[i]);
            }
        }

        void SelectTab(const int tab) {
            OpenTab = tab;
            for (int i = 0; i < TabCount; i++) {
                WidgetKit::SetGameTabOpen(Tabs[i], i == tab);
                Show(Pages[i], i == tab);
            }
        }

        void __cdecl OnTab(void* argument) {
            SelectTab(static_cast<int>(reinterpret_cast<intptr_t>(argument)));
            WriteInt("WindowTab", OpenTab);
        }

        bool LayoutChecks[Overlay::BarSetCount]{};
        TEWGraphicButtonWidget* LayoutBoxes[Overlay::BarSetCount]{};
        int LayoutShown = -1;

        void __cdecl OnLayoutPick(void* argument) {
            Overlay::SwitchBarSet(static_cast<int>(reinterpret_cast<intptr_t>(argument)));
            LayoutShown = -1;
        }

        void SyncLayout() {
            if (LayoutShown == Overlay::BarSet) return;
            LayoutShown = Overlay::BarSet;
            for (int i = 0; i < Overlay::BarSetCount; i++) {
                if (LayoutBoxes[i]) WidgetKit::SetChecked(LayoutBoxes[i], i == Overlay::BarSet);
            }
        }

        int BarStyle() {
            return Overlay::GridMode ? 2 : Overlay::PeekMode ? 1 : 0;
        }

        void SetBarStyle(const int style) {
            Overlay::PeekMode = style == 1;
            Overlay::GridMode = style == 2;
        }

        void __cdecl OnBarStyle(void*, const int index) {
            SetBarStyle(index);
            WriteInt("BarStyle", index);
        }

        TLBSWidget* AddPage() {
            TLBSWidget* page = Widget::Create<TLBSWidget>(CachedHost);
            if (!page) return nullptr;
            page->rect = {0, WidgetKit::GameTabsBottom, static_cast<int16_t>(WindowWidth), static_cast<int16_t>(WindowHeight)};
            Overlay::Attach(Window, page);
            return page;
        }

        void BuildGeneral(TLBSWidget* page) {
            AddToggle(page, 11, L"Edit gamepad bars", &Overlay::EditMode, nullptr,
                      {L"Shows the cross bar slots: drag skills, items", L"and actions from the game windows onto them."});
            AddToggle(page, 35, L"Auto-target on skills", &Overlay::AutoTarget, "AutoTarget",
                      {L"Picks the nearest monster when you cast", L"a skill with nothing targeted."});
            AddToggle(page, 59, L"Stand still after skills", &StandStill, "StandStill",
                      {L"Ignores the left stick after a cast until you", L"let go of it, so walking can't cancel the skill."});
            AddToggle(page, 83, L"Keep pets staying after they die", &PetStay::Enabled, "KeepStay",
                      {L"Pets you told to stay keep staying after", L"they are revived, instead of following you."});
            AddTitle(page, 109, L"Bar style", {L"One layer at a time: only the layer you hold shows.",
                                              L"Main layer + LT/RT preview: LT and RT show small",
                                              L"above the bar, so you see their cooldowns too.",
                                              L"All layers at once: every layer in rows."});
            AddTitle(page, 139, L"Bar layout", {L"Each character and specialist has 4 bar layouts.",
                                                L"A new one starts as a copy of the one you use.",
                                                L"Switch from the View radial too: Next bar layout."});
            for (int i = 0; i < Overlay::BarSetCount; i++) {
                LayoutChecks[i] = i == Overlay::BarSet;
                const std::wstring text = std::to_wstring(i + 1);
                TLBSWidget* group = WidgetKit::CreateLabeledCheckbox(CachedHost, static_cast<int16_t>(96 + i * 44), 139, text.c_str(),
                                                                     static_cast<int16_t>(WidgetKit::MeasureText(1, text.c_str()) + 4),
                                                                     &LayoutChecks[i], &OnLayoutPick, reinterpret_cast<void*>(static_cast<intptr_t>(i)));
                if (!group) continue;
                Overlay::Attach(page, group);
                LayoutBoxes[i] = FindBox(group);
            }
            WidgetKit::Dropdown::Desc desc;
            desc.X = 96;
            desc.Y = 107;
            desc.Width = 188;
            desc.VisibleRows = 3;
            desc.Filterable = false;
            desc.OnPick = &OnBarStyle;
            StyleDropdown = WidgetKit::Dropdown::Create(CachedHost, desc);
            if (StyleDropdown) {
                StyleDropdown->SetItems({L"One layer at a time", L"Main layer + LT/RT preview", L"All layers at once"});
                StyleDropdown->SetSelected(BarStyle());
                Overlay::Attach(page, StyleDropdown->Widget());
            }
        }

        void BuildSticks(TLBSWidget* page) {
            AddTitle(page, 11, L"Left stick deadzone", {L"How far the left stick has to tilt before", L"you walk. Raise it if you walk on your own."});
            Sliders[0] = AddSlider(page, 27, &LeftPercent, 0, 60, 0);
            AddTitle(page, 53, L"Right stick deadzone", {L"How far the right stick has to tilt before", L"the camera turns or the cursor moves."});
            Sliders[1] = AddSlider(page, 69, &RightPercent, 0, 60, 1);
            AddTitle(page, 95, L"Trigger threshold", {L"How far LT and RT have to be pressed", L"to count as held."});
            Sliders[2] = AddSlider(page, 111, &TriggerPercent, 1, 90, 2);
            NowLabel = AddLabel(page, PageX, 139, PageWidth, L"");
            if (NowLabel) NowLabel->textColor = GreyText;
            if (auto* reset = Widget::Create<TEWButtonWidget>(CachedHost)) {
                reset->rect.left = PageX;
                reset->rect.top = 163;
                reset->SetWidth(static_cast<int16_t>(WidgetKit::MeasureText(1, L"Reset to defaults") + 16));
                reset->SetCaption(L"Reset to defaults");
                WidgetKit::SetOnClick(reset, &OnReset, nullptr);
                Overlay::Attach(page, reset);
            }
        }

        void BuildChat(TLBSWidget* page) {
            AddTitle(page, 11, L"Chat command 1", {L"Text the Chat command 1 action says in chat.", L"Put the action on a cross bar slot in edit mode."});
            CommandBoxes[0] = WidgetKit::CreateEditBox(CachedHost, PageX, 27, PageWidth, 20);
            if (CommandBoxes[0].Frame) Overlay::Attach(page, CommandBoxes[0].Frame);
            AddTitle(page, 57, L"Chat command 2", {L"Text the Chat command 2 action says in chat.", L"Put the action on a cross bar slot in edit mode."});
            CommandBoxes[1] = WidgetKit::CreateEditBox(CachedHost, PageX, 73, PageWidth, 20);
            if (CommandBoxes[1].Frame) Overlay::Attach(page, CommandBoxes[1].Frame);
        }

        void Build(TLBSWidget* root) {
            const int screenW = root->rect.right - root->rect.left;
            const int screenH = root->rect.bottom - root->rect.top;
            const auto x = static_cast<int16_t>(std::clamp<int>(SavedX, 0, std::max(0, screenW - WindowWidth)));
            const auto y = static_cast<int16_t>(std::clamp<int>(SavedY, 0, std::max(0, screenH - WindowHeight)));
            Window = WidgetKit::CreateGameWindow(CachedHost, {WidgetKit::WindowStyle::Plain, x, y, WindowWidth, WindowHeight, L"Gamepad", true});
            if (!Window) return;
            Window->isRestrictedToScreen = true;
            WidgetKit::CloseOnEscape(CachedHost, Window);
            Window->isVisible = false;
            for (int i = 0; i < TabCount; i++) {
                Tabs[i] = WidgetKit::CreateGameTab(CachedHost, Window, i, TabCount, TabNames[i], &OnTab,
                                                   reinterpret_cast<void*>(static_cast<intptr_t>(i)), WidgetKit::GameTabEdge::Top);
                Pages[i] = AddPage();
            }
            if (Pages[0]) BuildGeneral(Pages[0]);
            if (Pages[1]) BuildSticks(Pages[1]);
            if (Pages[2]) BuildChat(Pages[2]);
            SelectTab(OpenTab);
            Overlay::Attach(root, Window);
        }

        void Forget() {
            Window = nullptr;
            for (auto& tab : Tabs) tab = {};
            for (auto*& page : Pages) page = nullptr;
            for (auto*& slider : Sliders) slider = nullptr;
            StyleDropdown = nullptr;
            for (auto*& box : LayoutBoxes) box = nullptr;
            LayoutShown = -1;
            Helps.clear();
            Toggles.clear();
            NowLabel = nullptr;
            NowText.clear();
            for (auto& box : CommandBoxes) box = {};
            for (auto& text : CommandTexts) text.clear();
            CommandsShownFor.clear();
            if (HintShown) GameHint::Hide();
            HintShown = false;
            GameHint::Destroy();
        }

        void RememberPlace() {
            const ULONGLONG now = GetTickCount64();
            if (now - PlaceChecked < 500) return;
            PlaceChecked = now;
            if (Window->rect.left == SavedX && Window->rect.top == SavedY) return;
            SavedX = Window->rect.left;
            SavedY = Window->rect.top;
            WriteInt("WindowX", SavedX);
            WriteInt("WindowY", SavedY);
        }

        void SyncToggles() {
            for (ToggleRow& toggle : Toggles) {
                if (toggle.Shown == *toggle.Value) continue;
                toggle.Shown = *toggle.Value;
                if (toggle.Box) WidgetKit::SetChecked(toggle.Box, toggle.Shown);
            }
        }

        int Percent(const SHORT x, const SHORT y) {
            const float length = std::sqrt(static_cast<float>(x) * x + static_cast<float>(y) * y);
            return std::min(100, static_cast<int>(std::lround(length * 100.0f / 32767.0f)));
        }

        void UpdateNow() {
            const ULONGLONG now = GetTickCount64();
            if (!NowLabel || now - NowChecked < 100) return;
            NowChecked = now;
            const XINPUT_GAMEPAD& pad = PadState.Gamepad;
            const std::wstring text = PadResult != ERROR_SUCCESS
                ? std::wstring(L"No gamepad connected")
                : std::format(L"Now: left {} %, right {} %, LT {} %, RT {} %", Percent(pad.sThumbLX, pad.sThumbLY),
                              Percent(pad.sThumbRX, pad.sThumbRY), pad.bLeftTrigger * 100 / 255, pad.bRightTrigger * 100 / 255);
            if (text == NowText) return;
            NowText = text;
            NowLabel->SetText(text.c_str());
        }

        std::wstring Wide(const char* utf8) {
            wchar_t text[128]{};
            MultiByteToWideChar(CP_UTF8, 0, utf8, -1, text, 127);
            return text;
        }

        void UpdateCommands() {
            const ULONGLONG now = GetTickCount64();
            if (now - CommandsChecked < 250) return;
            CommandsChecked = now;
            LoadCommands();
            const bool reload = CommandsShownFor != Overlay::CharacterName;
            CommandsShownFor = Overlay::CharacterName;
            for (int i = 0; i < 2; i++) {
                TEWEditWidget* edit = CommandBoxes[i].Edit;
                if (!edit) continue;
                if (reload) {
                    CommandTexts[i] = Wide(Commands[i]);
                    edit->SetText(CommandTexts[i].c_str());
                    edit->caretIndex = static_cast<int32_t>(CommandTexts[i].size());
                    edit->caretX = std::max(0, WidgetKit::MeasureText(edit->font, CommandTexts[i].c_str()));
                    continue;
                }
                const std::wstring text = edit->GetText();
                if (text == CommandTexts[i]) continue;
                CommandTexts[i] = text;
                WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, Commands[i], sizeof(Commands[i]) - 1, nullptr, nullptr);
                SaveCommand(i);
            }
        }

        void UpdateHint(TLBSWidget* root, const TickContext& context) {
            const std::vector<std::wstring>* lines = nullptr;
            for (const Help& help : Helps) {
                if (Hovered(help.Hit)) lines = &help.Lines;
            }
            if (lines) {
                if (GameHint::Create(CachedHost, root)) GameHint::Show(*lines, context.mouseX, context.mouseY);
                HintShown = true;
                GameHint::KeepOnTop();
            } else if (HintShown) {
                GameHint::Hide();
                HintShown = false;
            }
            Overlay::OtherHintShown = HintShown;
        }
    }

    void Load() {
        LeftPercent = std::clamp(ReadInt("LeftDeadzone", DefaultLeftDeadzone), 0, 60);
        RightPercent = std::clamp(ReadInt("RightDeadzone", DefaultRightDeadzone), 0, 60);
        TriggerPercent = std::clamp(ReadInt("TriggerThreshold", DefaultTriggerThreshold), 1, 90);
        OpenTab = std::clamp(ReadInt("WindowTab", 0), 0, TabCount - 1);
        SavedX = static_cast<int16_t>(ReadInt("WindowX", SavedX));
        SavedY = static_cast<int16_t>(ReadInt("WindowY", SavedY));
        SetBarStyle(std::clamp(ReadInt("BarStyle", Overlay::GridMode ? 2 : 0), 0, 2));
        ApplyDeadzones();
    }

    void Toggle() {
        PendingToggle = true;
    }

    void Tick(TLBSWidget* root, const TickContext& context) {
        Overlay::OtherHintShown = false;
        if (!root || !root->childrenList) return;
        Raiser.Tick(Window, context);
        if (!context.isPlayerLoaded) {
            if (HintShown) GameHint::Hide();
            HintShown = false;
            if (Window && !HiddenForLoad) {
                OpenBeforeLoad = Window->isVisible;
                HiddenForLoad = true;
                Show(Window, false);
            }
            return;
        }
        if (root != AttachedRoot) {
            Forget();
            AttachedRoot = root;
            Build(root);
        }
        if (!Window) return;
        if (HiddenForLoad) {
            HiddenForLoad = false;
            Show(Window, OpenBeforeLoad);
        }
        if (PendingToggle) {
            PendingToggle = false;
            const bool open = !Window->isVisible;
            Show(Window, open);
            if (open) Window->BubbleUp();
        }
        RememberPlace();
        if (!Window->isVisible) {
            if (HintShown) GameHint::Hide();
            HintShown = false;
            return;
        }
        SyncToggles();
        SyncLayout();
        if (OpenTab == 0 && StyleDropdown) StyleDropdown->Tick(context);
        if (OpenTab == 1) {
            for (WidgetKit::Slider* slider : Sliders) {
                if (slider) slider->Tick(context);
            }
            UpdateNow();
        }
        if (OpenTab == 2) UpdateCommands();
        UpdateHint(root, context);
    }

    void Destroy() {
        if (Window) Overlay::Detach(Window);
        Forget();
        AttachedRoot = nullptr;
    }
}
