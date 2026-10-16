#include "PetStay.h"
#include "Keyboard.h"

#include <climits>
#include <vector>

namespace ControllerSupport::PetStay {
    constexpr uint8_t Follow = 0, Stay = 5, Commanded = 8, Arrived = 17;

    struct Live {
        uint8_t* pet;
        int x, y;
        bool alive;
    };

    bool Armed = false;
    uint16_t ArmedLook = 0;
    bool LookKnown = false;
    DWORD FollowSince[8] = {};
    DWORD NextOrder = 0;

    void Arm() {
        if (!Enabled) return;
        Armed = true;
        LookKnown = false;
        for (DWORD& since : FollowSince) since = 0;
    }

    void Disarm() {
        Armed = false;
    }

    std::vector<Live> ReadPets(const uint8_t* navi) {
        std::vector<Live> pets;
        const auto* select = *reinterpret_cast<uint8_t* const*>(navi + 0x40);
        const auto* list = select ? *reinterpret_cast<uint8_t* const*>(select + 0x2C) : nullptr;
        if (!list) return pets;
        auto* const* items = *reinterpret_cast<void* const* const*>(list + 4);
        const int count = *reinterpret_cast<const int*>(list + 8);
        for (int i = 0; items && i < count && i < 8; i++) {
            auto* pet = static_cast<uint8_t*>(items[i]);
            const auto* entity = pet ? *reinterpret_cast<uint8_t* const*>(pet + 0x7C) : nullptr;
            if (!entity) continue;
            pets.push_back({pet, *reinterpret_cast<const int16_t*>(entity + 0x0C), *reinterpret_cast<const int16_t*>(entity + 0x0E),
                            entity[0xA9] != 4 && entity[0xAA] != 0});
        }
        return pets;
    }

    bool Staying(const uint8_t mode) {
        return mode == Stay || mode == Commanded || mode == Arrived;
    }

    void NextTo(const TSceneManager* scene, const Live& anchor, const Live& walker, int& x, int& y) {
        x = anchor.x + (walker.x < anchor.x ? -1 : 1);
        y = anchor.y + (walker.y < anchor.y ? -1 : 1);
        if (!scene->mapGrid) return;
        const int width = scene->mapGrid->width, height = scene->mapGrid->height;
        const auto* cells = reinterpret_cast<const uint8_t*>(scene->mapGrid) + 4;
        int best = INT_MAX;
        for (const int ox : {-1, 1}) {
            for (const int oy : {-1, 1}) {
                const int cx = anchor.x + ox, cy = anchor.y + oy;
                const int d = (cx - walker.x) * (cx - walker.x) + (cy - walker.y) * (cy - walker.y);
                if (cx >= 0 && cy >= 0 && cx < width && cy < height && cells[cy * width + cx] == 0 && d < best) {
                    best = d;
                    x = cx;
                    y = cy;
                }
            }
        }
    }

    void Update(const TLBSWidget* root) {
        if (!Armed || !root) return;
        const TSceneManager* scene = GetSceneManager();
        const auto* player = scene ? reinterpret_cast<const uint8_t*>(scene->mapPlayerObjPtr) : nullptr;
        auto* navi = reinterpret_cast<uint8_t*>(FindNaviWidget(root));
        if (!player || !navi) return;
        const uint16_t look = *reinterpret_cast<const uint16_t*>(player + 0x1B8);
        if (!LookKnown) ArmedLook = look;
        LookKnown = true;
        if ((look & 0xFF) != (ArmedLook & 0xFF)) return Disarm();
        if (GetForegroundWindow() == FindGameWindow() && GetAsyncKeyState('D') & 0x8000
            && !Keyboard::FindEditing(const_cast<TLBSWidget*>(root))) return Disarm();

        const DWORD now = GetTickCount();
        const std::vector<Live> pets = ReadPets(navi);
        const Live* lost = nullptr;
        const Live* anchor = nullptr;
        for (size_t i = 0; i < pets.size(); i++) {
            const uint8_t mode = pets[i].pet[0x30];
            if (!pets[i].alive || mode != Follow) {
                FollowSince[i] = 0;
                if (pets[i].alive && Staying(mode)) anchor = &pets[i];
                continue;
            }
            if (!FollowSince[i]) FollowSince[i] = now;
            if (now - FollowSince[i] >= 500 && !lost) lost = &pets[i];
        }
        if (!lost || static_cast<int>(now - NextOrder) < 0) return;
        NextOrder = now + 1000;
        if (!anchor) {
            if (!Keyboard::FindEditing(const_cast<TLBSWidget*>(root))) PressKey('S');
            return;
        }
        int x, y;
        NextTo(scene, *anchor, *lost, x, y);
        PetReset(lost->pet);
        PetMove(lost->pet, x, y);
        *reinterpret_cast<uint16_t*>(navi + 0x830) = 1;
        lost->pet[0x30] = Commanded;
    }
}
