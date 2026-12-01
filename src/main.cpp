#include <Geode/Geode.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <string>
#include <vector>

using namespace geode::prelude;

namespace {
    struct Slot {
        bool pending = false;
        bool userHolding = false;
        int left = 0;
    };

    struct Release {
        bool active = false;
        int left = 0;
    };

    struct Queued {
        bool down = false;
        bool p1 = true;
        int left = 0;
    };

    Slot g_slot[2];
    Release g_rel[2];
    std::vector<Queued> g_queue;
    bool g_firing = false;

    bool holdMode(PlayerObject* p) {
        return p->m_isShip || p->m_isBird || p->m_isDart || p->m_isSwing;
    }

    int readFrames(const char* id, int lo, int hi) {
        int64_t v = Mod::get()->getSettingValue<int64_t>(id);
        if (v < lo) v = lo;
        if (v > hi) v = hi;
        return static_cast<int>(v);
    }

    bool delayMode() {
        return Mod::get()->getSettingValue<std::string>("mode") == "Delay all clicks";
    }

    void clearState() {
        for (int i = 0; i < 2; i++) {
            g_slot[i] = Slot{};
            g_rel[i] = Release{};
        }
        g_queue.clear();
        g_firing = false;
    }
}

class $modify(CorrGameLayer, GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        if (g_firing || button != 1 || !PlayLayer::get() ||
            !Mod::get()->getSettingValue<bool>("enabled")) {
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }

        int n = readFrames("correction-frames", 0, 30);
        if (n <= 0) {
            GJBaseGameLayer::handleButton(down, button, isPlayer1);
            return;
        }

        if (delayMode()) {
            Queued q;
            q.down = down;
            q.p1 = isPlayer1;
            q.left = n;
            g_queue.push_back(q);
            return;
        }

        int idx = isPlayer1 ? 0 : 1;
        PlayerObject* p = isPlayer1 ? m_player1 : m_player2;

        if (down) {
            if (p && !p->m_isOnGround && !holdMode(p)) {
                g_slot[idx].pending = true;
                g_slot[idx].userHolding = true;
                g_slot[idx].left = n;
            } else {
                g_slot[idx].pending = false;
            }
        } else {
            g_slot[idx].userHolding = false;
        }

        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};

class $modify(CorrPlayLayer, PlayLayer) {
    void setupHasCompleted() {
        clearState();
        PlayLayer::setupHasCompleted();
    }

    void resetLevel() {
        clearState();
        PlayLayer::resetLevel();
    }

    void flushQueue() {
        auto pending = g_queue;
        g_queue.clear();
        for (auto& q : pending) {
            g_firing = true;
            this->handleButton(q.down, 1, q.p1);
            g_firing = false;
        }
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        if (!Mod::get()->getSettingValue<bool>("enabled")) {
            if (!g_queue.empty()) flushQueue();
            return;
        }

        for (size_t i = 0; i < g_queue.size();) {
            g_queue[i].left--;
            if (g_queue[i].left <= 0) {
                Queued q = g_queue[i];
                g_queue.erase(g_queue.begin() + i);
                g_firing = true;
                this->handleButton(q.down, 1, q.p1);
                g_firing = false;
            } else {
                i++;
            }
        }

        int holdFrames = readFrames("hold-frames", 1, 30);
        for (int idx = 0; idx < 2; idx++) {
            PlayerObject* p = idx == 0 ? m_player1 : m_player2;
            if (!p) continue;

            if (g_rel[idx].active) {
                g_rel[idx].left--;
                if (g_rel[idx].left <= 0) {
                    g_rel[idx].active = false;
                    g_firing = true;
                    this->handleButton(false, 1, idx == 0);
                    g_firing = false;
                }
            }

            if (g_slot[idx].pending) {
                g_slot[idx].left--;
                if (p->m_isOnGround && !holdMode(p) && !p->m_isDead) {
                    g_slot[idx].pending = false;
                    if (!g_slot[idx].userHolding) {
                        g_firing = true;
                        this->handleButton(true, 1, idx == 0);
                        g_firing = false;
                        g_rel[idx].active = true;
                        g_rel[idx].left = holdFrames;
                    }
                } else if (g_slot[idx].left <= 0) {
                    g_slot[idx].pending = false;
                }
            }
        }
    }
};
