#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PlayerObject.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/EndLevelLayer.hpp>

using namespace geode::prelude;

static constexpr float BAR_Y = -1000.f;
static constexpr float BAR_H = 6000.f;
static constexpr size_t MAX_MARKS = 3000;

// Urutan tumpukan penanda di level. Makin besar = makin di atas objek.
static constexpr int Z_BASE = 100000;

// Tower (0,0 = kiri bawah layar). Ubah kalau kurang pas.
static constexpr float TOWER_X = 20.f;
static constexpr float TOWER_Y = 60.f;
static constexpr float TOWER_W = 20.f;
static constexpr float TOWER_H = 140.f;
static constexpr float LOOKAHEAD = 360.f;

// Baris tombol slot. Ubah kalau menimpa tombol lain.
static constexpr float PAUSE_ROW_Y = 16.f;   // dari bawah layar
static constexpr float END_ROW_Y = -78.f;    // dari tengah layar (minus = ke bawah)

struct Note {
    float x1;
    float x2;
    bool p2;
};

struct ClickMark {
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

static void notify(std::string const& msg, bool ok) {
    Notification::create(msg, ok ? NotificationIcon::Success : NotificationIcon::Error)->show();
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
        std::vector<CCLayerColor*> guideNodes;  // balok di tower
        CCNode* guideLayer = nullptr;           // garis di level
    };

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
        if (m_fields->guideLayer) {
            m_fields->guideLayer->removeFromParent();
            m_fields->guideLayer = nullptr;
        }
    }

    void unloadGuide() {
        clearGuideNodes();
        m_fields->guide.clear();
    }

    void buildGuideNodes() {
        buildTower();
        clearGuideNodes();

        auto op = static_cast<GLubyte>(Mod::get()->getSettingValue<int64_t>("bar-opacity"));

        CCNode* layer = nullptr;
        if (m_objectLayer) {
            layer = CCNode::create();
            m_objectLayer->addChild(layer, Z_BASE);
            m_fields->guideLayer = layer;
        }

        for (auto const& n : m_fields->guide) {
            ccColor3B c = n.p2 ? ccColor3B{255, 90, 200} : ccColor3B{0, 230, 255};
            ccColor3B tc = n.p2 ? ccColor3B{255, 160, 230} : ccColor3B{150, 255, 255};

            auto tnode = CCLayerColor::create(ccColor4B{tc.r, tc.g, tc.b, 220}, TOWER_W, 3.f);
            tnode->setVisible(false);
            m_fields->tower->addChild(tnode, 2);
            m_fields->guideNodes.push_back(tnode);

            if (layer) {
                float w = n.x2 - n.x1;
                if (w < 1.f) w = 1.f;
                auto span = makeBar(ccColor4B{c.r, c.g, c.b, static_cast<GLubyte>(op * 0.6f)}, n.x1, w);
                auto press = makeBar(ccColor4B{255, 255, 255, op}, n.x1 - 1.f, 2.f);
                auto rel = makeBar(ccColor4B{c.r, c.g, c.b, op}, n.x2, 2.f);
                layer->addChild(span, 0);
                layer->addChild(press, 1);
                layer->addChild(rel, 1);
            }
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
        for (auto const& m : m_fields->marks) {
            float x2 = m.endX < m.startX ? m.startX : m.endX;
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

        // Posisi respawn (checkpoint atau awal level)
        float rx = m_player1 ? m_player1->getPositionX() : 0.f;

        auto& v = m_fields->marks;
        for (auto it = v.begin(); it != v.end();) {
            if (it->startX >= rx - 1.f) {
                // klik setelah checkpoint = belum lolos, hapus
                it = v.erase(it);
            } else {
                it->open = false;
                ++it;
            }
        }
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        auto mod = Mod::get();
        if (m_fields->tower) {
            m_fields->tower->setVisible(mod->getSettingValue<bool>("tower-enabled"));
        }
        if (m_fields->guideLayer) {
            m_fields->guideLayer->setVisible(mod->getSettingValue<bool>("indicator-enabled"));
        }
        updateGuide();

        for (auto& m : m_fields->marks) {
            if (m.open && m.player) {
                float x = m.player->getPositionX();
                if (x > m.startX) m.endX = x;
            }
        }
    }

    void onClickDown(PlayerObject* p) {
        for (auto& m : m_fields->marks) {
            if (m.open && m.player == p) return;
        }
        ClickMark m;
        m.player = p;
        m.startX = p->getPositionX();
        m.endX = m.startX;
        m_fields->marks.push_back(m);

        if (m_fields->marks.size() > MAX_MARKS) {
            m_fields->marks.erase(m_fields->marks.begin());
        }
    }

    void onClickUp(PlayerObject* p) {
        for (auto it = m_fields->marks.rbegin(); it != m_fields->marks.rend(); ++it) {
            if (it->open && it->player == p) {
                float x = p->getPositionX();
                it->endX = x < it->startX ? it->startX : x;
                it->open = false;
                return;
            }
        }
    }
};

static IndicatorLayer* getIndLayer() {
    auto pl = PlayLayer::get();
    if (!pl) return nullptr;
    return static_cast<IndicatorLayer*>(pl);
}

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

// Baris tombol: < nama > New Save Load Off
class SlotRow : public CCNode {
public:
    TextInput* m_input = nullptr;
    std::vector<std::string> m_slots;
    int m_idx = -1;

    static SlotRow* create(CCMenu* menu, CCPoint center) {
        auto ret = new SlotRow();
        if (ret->init(menu, center)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    void refreshSlots() {
        auto l = getIndLayer();
        if (!l) return;
        m_slots = splitSlots(
            Mod::get()->getSavedValue<std::string>("slots-" + l->levelBase(), "")
        );
    }

    std::string nextName() {
        int n = static_cast<int>(m_slots.size()) + 1;
        while (true) {
            auto name = fmt::format("Run {}", n);
            if (std::find(m_slots.begin(), m_slots.end(), name) == m_slots.end()) return name;
            n++;
        }
    }

    bool init(CCMenu* menu, CCPoint center) {
        if (!CCNode::init()) return false;
        refreshSlots();

        auto add = [&](char const* text, SEL_MenuHandler sel, float dx) {
            auto spr = ButtonSprite::create(text);
            spr->setScale(0.38f);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, sel);
            btn->setPosition({center.x + dx, center.y});
            menu->addChild(btn);
        };
        add("<", menu_selector(SlotRow::onPrev), -150.f);
        add(">", menu_selector(SlotRow::onNext), -34.f);
        add("New", menu_selector(SlotRow::onNew), 6.f);
        add("Save", menu_selector(SlotRow::onSave), 46.f);
        add("Load", menu_selector(SlotRow::onLoad), 86.f);
        add("Off", menu_selector(SlotRow::onOff), 121.f);

        m_input = TextInput::create(80.f, "Name", "bigFont.fnt");
        m_input->setPosition({center.x - 92.f, center.y});
        std::string first = m_slots.empty() ? std::string("Run 1") : m_slots[0];
        m_input->setString(first, false);
        m_idx = m_slots.empty() ? -1 : 0;
        menu->addChild(m_input);

        return true;
    }

    void stepSlot(int dir) {
        refreshSlots();
        if (m_slots.empty()) {
            notify("No saved slots yet", false);
            return;
        }
        int n = static_cast<int>(m_slots.size());
        int cur = m_idx < 0 ? (dir > 0 ? -1 : 0) : m_idx;
        m_idx = ((cur + dir) % n + n) % n;
        if (m_input) m_input->setString(m_slots[m_idx], false);
    }

    void onPrev(CCObject*) { stepSlot(-1); }
    void onNext(CCObject*) { stepSlot(1); }

    void onNew(CCObject*) {
        refreshSlots();
        if (m_input) m_input->setString(nextName(), false);
        m_idx = -1;
    }

    void onSave(CCObject*) {
        auto l = getIndLayer();
        if (!l || !m_input) return;
        std::string name = cleanName(m_input->getString());
        if (name.empty()) name = nextName();
        int n = l->saveSlot(name);
        refreshSlots();
        m_input->setString(name, false);
        auto it = std::find(m_slots.begin(), m_slots.end(), name);
        m_idx = it == m_slots.end() ? -1 : static_cast<int>(it - m_slots.begin());
        if (n <= 0) {
            notify(fmt::format("Saved '{}' but no clicks were recorded", name), false);
        } else {
            notify(fmt::format("Saved '{}': {} clicks", name, n), true);
        }
    }

    void onLoad(CCObject*) {
        auto l = getIndLayer();
        if (!l || !m_input) return;
        std::string name = cleanName(m_input->getString());
        int n = l->loadSlot(name);
        if (n < 0) {
            notify(fmt::format("'{}' not found", name), false);
        } else {
            notify(fmt::format("Loaded '{}': {} clicks", name, n), true);
        }
    }

    void onOff(CCObject*) {
        auto l = getIndLayer();
        if (!l) return;
        l->unloadGuide();
        notify("Guide off", true);
    }
};

struct $modify(IndicatorPause, PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        if (!PlayLayer::get()) return;

        auto winSize = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        menu->setTouchPriority(-600);
        this->addChild(menu, 50);

        auto row = SlotRow::create(menu, CCPoint{winSize.width / 2.f, PAUSE_ROW_Y});
        if (row) menu->addChild(row);
    }
};

struct $modify(IndicatorEnd, EndLevelLayer) {
    void customSetup() {
        EndLevelLayer::customSetup();
        if (!PlayLayer::get() || !m_mainLayer) return;

        auto winSize = CCDirector::get()->getWinSize();
        auto menu = CCMenu::create();
        menu->setPosition({0.f, 0.f});
        menu->setTouchPriority(-600);
        m_mainLayer->addChild(menu, 50);

        auto row = SlotRow::create(
            menu, CCPoint{winSize.width / 2.f, winSize.height / 2.f + END_ROW_Y}
        );
        if (row) menu->addChild(row);
    }
};
