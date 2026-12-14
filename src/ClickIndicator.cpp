#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/PauseLayer.hpp>

using namespace geode::prelude;

static constexpr float BAR_Y = -1000.f;
static constexpr float BAR_H = 6000.f;
static constexpr size_t MAX_MARKS = 400;

// Tower (0,0 = kiri bawah layar). Ubah kalau kurang pas.
static constexpr float TOWER_X = 20.f;
static constexpr float TOWER_Y = 60.f;
static constexpr float TOWER_W = 20.f;
static constexpr float TOWER_H = 140.f;
static constexpr float LOOKAHEAD = 360.f;  // jarak level yang terlihat di tower

// Baris kontrol di menu pause. Naikkan angkanya kalau menimpa slider.
static constexpr float UI_Y = 16.f;

struct Note {
    float x1;
    float x2;
    bool p2;
};

struct ClickMark {
    CCLayerColor* press = nullptr;
    CCLayerColor* span = nullptr;
    CCLayerColor* release = nullptr;
    PlayerObject* player = nullptr;
    float startX = 0.f;
    float endX = 0.f;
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

static std::string cleanName(std::string const& s) {
    std::string out;
    for (char c : s) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == ' ' || c == '_' || c == '-') {
            out.push_back(c);
        }
    }
    while (!out.empty() && out.front() == ' ') out.erase(out.begin());
    while (!out.empty() && out.back() == ' ') out.pop_back();
    if (out.size() > 16) out.resize(16);
    return out;
}

static std::vector<std::string> splitSlots(std::string const& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (c == '|') {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

static std::string joinSlots(std::vector<std::string> const& v) {
    std::string out;
    for (size_t i = 0; i < v.size(); i++) {
        if (i) out += "|";
        out += v[i];
    }
    return out;
}

static std::string encodeNotes(std::vector<Note> const& v) {
    std::string out;
    for (auto const& n : v) {
        out += fmt::format("{:.1f},{:.1f},{};", n.x1, n.x2, n.p2 ? 1 : 0);
    }
    return out;
}

static std::vector<Note> decodeNotes(std::string const& s) {
    std::vector<Note> v;
    size_t pos = 0;
    while (pos < s.size()) {
        auto end = s.find(';', pos);
        if (end == std::string::npos) break;
        auto part = s.substr(pos, end - pos);
        pos = end + 1;
        float a = 0.f, b = 0.f;
        int p = 0;
        if (std::sscanf(part.c_str(), "%f,%f,%d", &a, &b, &p) == 3) {
            v.push_back(Note{a, b, p != 0});
        }
    }
    return v;
}

struct $modify(IndicatorLayer, PlayLayer) {
    struct Fields {
        std::vector<ClickMark> marks;
        CCNode* tower = nullptr;
        CCLayerColor* fill1 = nullptr;
        CCLayerColor* fill2 = nullptr;
        std::vector<Note> guide;
        std::vector<CCLayerColor*> guideNodes;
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

    std::string levelBase() {
        int id = m_level ? m_level->m_levelID.value() : 0;
        std::string name = m_level ? std::string(m_level->m_levelName) : std::string();
        return fmt::format("{}_{}", id, name);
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

            auto base = CCLayerColor::create(ccColor4B{255, 60, 60, 220}, TOWER_W + 6.f, 4.f);
            base->setPosition({x - 3.f, TOWER_Y - 5.f});
            group->addChild(base, 3);

            if (i == 0) m_fields->fill1 = fill;
            else m_fields->fill2 = fill;
        }
    }

    void setTower(bool second, bool down) {
        auto fill = second ? m_fields->fill2 : m_fields->fill1;
        if (fill) fill->setOpacity(down ? 140 : 0);
    }

    void clearGuideNodes() {
        for (auto n : m_fields->guideNodes) {
            if (n) n->removeFromParent();
        }
        m_fields->guideNodes.clear();
    }

    void unloadGuide() {
        clearGuideNodes();
        m_fields->guide.clear();
    }

    void buildGuideNodes() {
        buildTower();
        clearGuideNodes();
        for (auto const& n : m_fields->guide) {
            ccColor3B c = n.p2 ? ccColor3B{255, 160, 230} : ccColor3B{150, 255, 255};
            auto node = CCLayerColor::create(ccColor4B{c.r, c.g, c.b, 220}, TOWER_W, 3.f);
            node->setVisible(false);
            m_fields->tower->addChild(node, 2);
            m_fields->guideNodes.push_back(node);
        }
    }

    void updateGuide() {
        if (m_fields->guide.empty() || !m_fields->tower || !m_fields->tower->isVisible()) return;
        float px = m_player1 ? m_player1->getPositionX() : 0.f;
        for (size_t i = 0; i < m_fields->guide.size() && i < m_fields->guideNodes.size(); i++) {
            auto const& n = m_fields->guide[i];
            auto node = m_fields->guideNodes[i];
            if (!node) continue;
            float d1 = n.x1 - px;
            float d2 = n.x2 - px;
            if (d2 < -4.f || d1 > LOOKAHEAD) {
                node->setVisible(false);
                continue;
            }
            float b = d1 < 0.f ? 0.f : d1;
            float t = d2 > LOOKAHEAD ? LOOKAHEAD : d2;
            float h = ((t - b) / LOOKAHEAD) * TOWER_H;
            if (h < 3.f) h = 3.f;
            float y = TOWER_Y + (b / LOOKAHEAD) * TOWER_H;
            float x = TOWER_X + (n.p2 ? (TOWER_W + 8.f) : 0.f);
            node->setPosition({x, y});
            node->setContentSize({TOWER_W, h});
            node->setVisible(true);
        }
    }

    int saveSlot(std::string const& name) {
        std::vector<Note> notes;
        float px = m_player1 ? m_player1->getPositionX() : 0.f;
        for (auto const& m : m_fields->marks) {
            float x2 = m.open ? px : m.endX;
            if (x2 < m.startX) x2 = m.startX;
            bool p2 = m.player && m.player->m_isSecondPlayer;
            notes.push_back(Note{m.startX, x2, p2});
        }

        auto base = levelBase();
        auto mod = Mod::get();
        mod->setSavedValue<std::string>("slot-" + base + "-" + name, encodeNotes(notes));

        auto list = splitSlots(mod->getSavedValue<std::string>("slots-" + base, ""));
        if (std::find(list.begin(), list.end(), name) == list.end()) {
            list.push_back(name);
            mod->setSavedValue<std::string>("slots-" + base, joinSlots(list));
        }
        auto r = mod->saveData();
        (void)r;
        return static_cast<int>(notes.size());
    }

    int loadSlot(std::string const& name) {
        auto base = levelBase();
        auto mod = Mod::get();
        auto list = splitSlots(mod->getSavedValue<std::string>("slots-" + base, ""));
        if (std::find(list.begin(), list.end(), name) == list.end()) return -1;

        auto notes = decodeNotes(mod->getSavedValue<std::string>("slot-" + base + "-" + name, ""));
        m_fields->guide = notes;
        buildGuideNodes();
        return static_cast<int>(notes.size());
    }

    void resetLevel() {
        PlayLayer::resetLevel();

        setTower(false, false);
        setTower(true, false);

        float rx = m_player1 ? m_player1->getPositionX() : 0.f;

        auto& v = m_fields->marks;
        for (auto it = v.begin(); it != v.end();) {
            if (it->startX >= rx - 1.f) {
                removeMarkNodes(*it);
                it = v.erase(it);
            } else {
                if (it->open) {
                    float w = it->span ? it->span->getContentSize().width : 1.f;
                    it->endX = it->startX + w;
                }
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
        updateGuide();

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
        m.endX = x;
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
                it->endX = x;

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

struct $modify(IndicatorPlayer, PlayerObject) {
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

struct $modify(IndicatorPause, PauseLayer) {
    struct Fields {
        TextInput* input = nullptr;
        CCLabelBMFont* status = nullptr;
        std::vector<std::string> slots;
        int idx = -1;
    };

    IndicatorLayer* getIndLayer() {
        auto pl = PlayLayer::get();
        if (!pl) return nullptr;
        return static_cast<IndicatorLayer*>(pl);
    }

    void refreshSlots() {
        auto l = getIndLayer();
        if (!l) return;
        m_fields->slots = splitSlots(
            Mod::get()->getSavedValue<std::string>("slots-" + l->levelBase(), "")
        );
    }

    void setStatus(std::string const& s) {
        if (m_fields->status) m_fields->status->setString(s.c_str());
    }

    void customSetup() {
        PauseLayer::customSetup();
        auto l = getIndLayer();
        if (!l) return;
        if (!l->practiceOk()) return;

        refreshSlots();
        auto winSize = CCDirector::get()->getWinSize();
        float cx = winSize.width / 2.f;

        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        this->addChild(menu, 50);

        auto addBtn = [&](char const* text, SEL_MenuHandler sel, float x) {
            auto spr = ButtonSprite::create(text);
            spr->setScale(0.45f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, sel);
            btn->setPosition({x, UI_Y});
            menu->addChild(btn);
        };
        addBtn("<", menu_selector(IndicatorPause::onSlotPrev), cx - 175.f);
        addBtn(">", menu_selector(IndicatorPause::onSlotNext), cx - 35.f);
        addBtn("Save", menu_selector(IndicatorPause::onSlotSave), cx + 15.f);
        addBtn("Load", menu_selector(IndicatorPause::onSlotLoad), cx + 65.f);
        addBtn("Off", menu_selector(IndicatorPause::onSlotOff), cx + 115.f);

        auto input = TextInput::create(100.f, "Slot name", "bigFont.fnt");
        input->setPosition({cx - 105.f, UI_Y});
        std::string first = m_fields->slots.empty() ? std::string("Slot 1") : m_fields->slots[0];
        input->setString(first, false);
        this->addChild(input, 50);
        m_fields->input = input;
        m_fields->idx = m_fields->slots.empty() ? -1 : 0;

        auto status = CCLabelBMFont::create("Practice slots", "bigFont.fnt");
        status->setScale(0.3f);
        status->setPosition({cx, UI_Y + 22.f});
        this->addChild(status, 50);
        m_fields->status = status;
    }

    void stepSlot(int dir) {
        refreshSlots();
        auto& s = m_fields->slots;
        if (s.empty()) {
            setStatus("No saved slots");
            return;
        }
        int n = static_cast<int>(s.size());
        int cur = m_fields->idx < 0 ? (dir > 0 ? -1 : 0) : m_fields->idx;
        m_fields->idx = ((cur + dir) % n + n) % n;
        if (m_fields->input) m_fields->input->setString(s[m_fields->idx], false);
        setStatus(fmt::format("Slot {}/{}: {}", m_fields->idx + 1, n, s[m_fields->idx]));
    }

    void onSlotPrev(CCObject*) { stepSlot(-1); }
    void onSlotNext(CCObject*) { stepSlot(1); }

    void onSlotSave(CCObject*) {
        auto l = getIndLayer();
        if (!l || !m_fields->input) return;
        std::string name = cleanName(m_fields->input->getString());
        if (name.empty()) name = "Slot 1";
        int n = l->saveSlot(name);
        refreshSlots();
        setStatus(fmt::format("Saved '{}': {} clicks", name, n));
    }

    void onSlotLoad(CCObject*) {
        auto l = getIndLayer();
        if (!l || !m_fields->input) return;
        std::string name = cleanName(m_fields->input->getString());
        int n = l->loadSlot(name);
        if (n < 0) {
            setStatus(fmt::format("'{}' not found", name));
        } else {
            setStatus(fmt::format("Loaded '{}': {} clicks", name, n));
        }
    }

    void onSlotOff(CCObject*) {
        auto l = getIndLayer();
        if (!l) return;
        l->unloadGuide();
        setStatus("Guide off");
    }
};
