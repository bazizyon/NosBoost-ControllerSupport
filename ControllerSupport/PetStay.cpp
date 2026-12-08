#include "PetStay.h"
#include "Keyboard.h"

#include <climits>
#include <vector>

namespace ControllerSupport::PetStay {
    constexpr uint8_t Follow = 0, Stay = 5, Commanded = 8, Arrived = 17;

    struct Live {
        TSvrCtlObjManager* pet;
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

    std::vector<Live> ReadPets(const TNaviWidget* navi) {
        std::vector<Live> pets;
        const TNaviMultiSelect* select = navi->select;
        const TList<TSvrCtlObjManager*>* list = select ? select->pets : nullptr;
        if (!list) return pets;
        for (uint32_t i = 0; list->list && i < list->count && i < 8; i++) {
            TSvrCtlObjManager* pet = list->list[i];
            const auto* entity = pet ? static_cast<const TMapMoveObjBase*>(pet->entity) : nullptr;
            if (!entity) continue;
            pets.push_back({pet, entity->xPosition, entity->yPosition, entity->state != 4 && entity->alive != 0});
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
        const TMapPlayerObj* player = scene ? scene->mapPlayerObjPtr : nullptr;
        auto* navi = reinterpret_cast<TNaviWidget*>(FindNaviWidget(root));
        if (!player || !navi) return;
        const uint16_t look = player->look;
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
            const uint8_t mode = pets[i].pet->mode;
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
        navi->petCommandSent = 1;
        lost->pet->mode = Commanded;
    }
}
