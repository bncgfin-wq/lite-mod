#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>

using namespace geode::prelude;

static constexpr float BAR_Y = -1000.f;
static constexpr float BAR_H = 6000.f;
static constexpr size_t MAX_MARKS = 400;

// Posisi tower di layar (0,0 = kiri bawah). Ubah kalau kurang pas.
static constexpr float TOWER_X = 20.f;
static constexpr float TOWER_Y = 40.f;
static constexpr float TOWER_W = 16.f;
static constexpr float TOWER_H = 60.f;

struct ClickMark {
    CCLayerColor* press = nullptr;
    CCLayerColor* span = nullptr;
    CCLayerColor* release = nullptr;
    PlayerObject* player = nullptr;
    float startX = 0.f;
    bool open = true;
};

static CCLayerColor* makeBar(ccColor4B color, float x, float w) {
    auto bar = CCLayerColor::create(color, w, BAR_H);
    bar->setPosition({x, BAR_Y});
    return bar;
}

static void removeMarkNodes(ClickMark& m) {
    if (m.press) m.press->removeFromParent();
    if (m.span) m.span->removeFromParent();
    if (m.release) m.release->removeFromParent();
}

class $modify(IndicatorLayer, PlayLayer) {
    struct Fields {
        std::vector<ClickMark> marks;
        CCNode* tower = nullptr;
        CCLayerColor* fill1 = nullptr;
        CCLayerColor* fill2 = nullptr;
    };

    bool practiceOk() {
        if (Mod::get()->getSettingValue<bool>("practice-only") && !m_isPracticeMode) {
            return false;
        }
        return true;
    }

    bool shouldShow() {
        if (!Mod::get()->getSettingValue<bool>("indicator-enabled")) return false;
        return practiceOk();
    }

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        buildTower();
    }

    void buildTower() {
        if (m_fields->tower) return;

        auto group = CCNode::create();
        this->addChild(group, 500);
        m_fields->tower = group;

        for (int i = 0; i < 2; i++) {
            float x = TOWER_X + i * (TOWER_W + 8.f);
            ccColor3B c = (i == 0) ? ccColor3B{0, 230, 255} : ccColor3B{255, 90, 200};

            auto bg = CCLayerColor::create(ccColor4B{40, 40, 40, 110}, TOWER_W, TOWER_H);
            bg->setPosition({x, TOWER_Y});
            group->addChild(bg, 0);

            auto fill = CCLayerColor::create(ccColor4B{c.r, c.g, c.b, 255}, TOWER_W, TOWER_H);
            fill->setPosition({x, TOWER_Y});
            fill->setOpacity(0);
            group->addChild(fill, 1);

            auto base = CCLayerColor::create(ccColor4B{255, 60, 60, 200}, TOWER_W + 6.f, 4.f);
            base->setPosition({x - 3.f, TOWER_Y - 5.f});
            group->addChild(base, 1);

            if (i == 0) m_fields->fill1 = fill;
            else m_fields->fill2 = fill;
        }
    }

    void setTower(bool second, bool down) {
        auto fill = second ? m_fields->fill2 : m_fields->fill1;
        if (fill) fill->setOpacity(down ? 230 : 0);
    }

    void resetLevel() {
        PlayLayer::resetLevel();

        setTower(false, false);
        setTower(true, false);

        // Posisi respawn (checkpoint atau awal level)
        float rx = m_player1 ? m_player1->getPositionX() : 0.f;

        auto& v = m_fields->marks;
        for (auto it = v.begin(); it != v.end();) {
            if (it->startX >= rx - 1.f) {
                // klik setelah checkpoint = belum lolos, hapus
                removeMarkNodes(*it);
                it = v.erase(it);
            } else {
                it->open = false;
                ++it;
            }
        }
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        if (m_fields->tower) {
            bool on = Mod::get()->getSettingValue<bool>("tower-enabled") && practiceOk();
            m_fields->tower->setVisible(on);
        }

        for (auto& m : m_fields->marks) {
            if (m.open && m.span && m.player) {
                float w = m.player->getPositionX() - m.startX;
                if (w < 1.f) w = 1.f;
                m.span->setContentSize({w, BAR_H});
            }
        }
    }

    void onClickDown(PlayerObject* p) {
        if (!shouldShow()) return;
        if (!m_objectLayer) return;

        for (auto& m : m_fields->marks) {
            if (m.open && m.player == p) return;
        }

        auto op = static_cast<GLubyte>(Mod::get()->getSettingValue<int64_t>("bar-opacity"));
        ccColor3B c = p->m_isSecondPlayer ? ccColor3B{255, 90, 200} : ccColor3B{0, 230, 255};
        float x = p->getPositionX();

        ClickMark m;
        m.player = p;
        m.startX = x;
        m.press = makeBar(ccColor4B{255, 255, 255, op}, x - 1.f, 2.f);
        m.span = makeBar(ccColor4B{c.r, c.g, c.b, static_cast<GLubyte>(op * 0.6f)}, x, 1.f);
        m_objectLayer->addChild(m.span, 99);
        m_objectLayer->addChild(m.press, 100);
        m_fields->marks.push_back(m);

        while (m_fields->marks.size() > MAX_MARKS) {
            removeMarkNodes(m_fields->marks.front());
            m_fields->marks.erase(m_fields->marks.begin());
        }
    }

    void onClickUp(PlayerObject* p) {
        if (!m_objectLayer) return;
        for (auto it = m_fields->marks.rbegin(); it != m_fields->marks.rend(); ++it) {
            if (it->open && it->player == p) {
                float x = p->getPositionX();
                float w = x - it->startX;
                if (w < 1.f) w = 1.f;
                if (it->span) it->span->setContentSize({w, BAR_H});

                auto op = static_cast<GLubyte>(Mod::get()->getSettingValue<int64_t>("bar-opacity"));
                ccColor3B c = p->m_isSecondPlayer ? ccColor3B{255, 90, 200} : ccColor3B{0, 230, 255};
                it->release = makeBar(ccColor4B{c.r, c.g, c.b, op}, x, 2.f);
                m_objectLayer->addChild(it->release, 100);
                it->open = false;
                return;
            }
        }
    }
};

class $modify(IndicatorPlayer, PlayerObject) {
    bool pushButton(PlayerButton button) {
        bool ret = PlayerObject::pushButton(button);
        if (button == PlayerButton::Jump) {
            if (auto pl = PlayLayer::get()) {
                if (this == pl->m_player1 || this == pl->m_player2) {
                    auto layer = static_cast<IndicatorLayer*>(pl);
                    layer->setTower(this == pl->m_player2, true);
                    layer->onClickDown(this);
                }
            }
        }
        return ret;
    }

    bool releaseButton(PlayerButton button) {
        bool ret = PlayerObject::releaseButton(button);
        if (button == PlayerButton::Jump) {
            if (auto pl = PlayLayer::get()) {
                if (this == pl->m_player1 || this == pl->m_player2) {
                    auto layer = static_cast<IndicatorLayer*>(pl);
                    layer->setTower(this == pl->m_player2, false);
                    layer->onClickUp(this);
                }
            }
        }
        return ret;
    }
};
