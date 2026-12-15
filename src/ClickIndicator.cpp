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

// Tower trapesium (0,0 = kiri bawah layar). Ubah kalau kurang pas.
static constexpr float TOWER_X = 18.f;       // sisi kiri alas
static constexpr float TOWER_Y = 42.f;       // tinggi alas dari bawah layar
static constexpr float TOWER_BASE_W = 58.f;  // lebar alas
static constexpr float TOWER_TOP_W = 30.f;   // lebar atas
static constexpr float TOWER_H = 150.f;
static constexpr float LOOKAHEAD = 360.f;    // jarak level yang terlihat di tower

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

struct NoteNodes {
    CCLayerColor* span = nullptr;
    CCLayerColor* pressLine = nullptr;
    CCLayerColor* relLine = nullptr;
    CCLayerColor* pressSq = nullptr;
    CCLayerColor* relSq = nullptr;
    int state = -1;
    bool vis = true;
};

static CCLayerColor* makeBar(ccColor4B color, float x, float w) {
    auto bar = CCLayerColor::create(color, w, BAR_H);
    bar->setPosition({x, BAR_Y});
    return bar;
}

static ccColor4F c4f(float r, float g, float b, float a) {
    ccColor4F c;
    c.r = r;
    c.g = g;
    c.b = b;
    c.a = a;
    return c;
}

static void drawQuad(CCDrawNode* d, CCPoint a, CCPoint b, CCPoint c, CCPoint e, ccColor4F col) {
    CCPoint v[4] = {a, b, c, e};
    d->drawPolygon(v, 4, col, 0.f, col);
}

static void setNoteVisible(NoteNodes& nn, bool v) {
    if (nn.span) nn.span->setVisible(v);
    if (nn.pressLine) nn.pressLine->setVisible(v);
    if (nn.relLine) nn.relLine->setVisible(v);
    if (nn.pressSq) nn.pressSq->setVisible(v);
    if (nn.relSq) nn.relSq->setVisible(v);
}

// state: 0 = sudah lewat, 1 = sedang ditahan, 2 = klik berikutnya, 3 = klik nanti
static void applyNoteOpacity(NoteNodes& nn, int state, GLubyte op) {
    float mult = 1.f;
    if (state == 0) mult = 0.18f;
    else if (state == 3) mult = 0.65f;
    float fillBoost = (state == 1 || state == 2) ? 1.3f : 1.f;

    auto line = static_cast<GLubyte>(op * mult);
    auto fill = static_cast<GLubyte>(op * 0.35f * mult * fillBoost);
    if (nn.span) nn.span->setOpacity(fill);
    if (nn.pressLine) nn.pressLine->setOpacity(line);
    if (nn.relLine) nn.relLine->setOpacity(static_cast<GLubyte>(line * 0.7f));
    if (nn.pressSq) nn.pressSq->setOpacity(line);
    if (nn.relSq) nn.relSq->setOpacity(line);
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
        CCDrawNode* towerDraw = nullptr;
        bool down1 = false;
        bool down2 = false;
        std::vector<Note> guide;
        std::vector<NoteNodes> nodes;
        CCNode* guideLayer = nullptr;
        CCLayerColor* nowLine = nullptr;
        CCLayerColor* nowSq = nullptr;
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

        auto draw = CCDrawNode::create();
        group->addChild(draw);
        m_fields->towerDraw = draw;
    }

    void setTower(bool second, bool down) {
        if (second) m_fields->down2 = down;
        else m_fields->down1 = down;
    }

    void drawTower() {
        auto d = m_fields->towerDraw;
        if (!d) return;
        d->clear();

        float cx = TOWER_X + TOWER_BASE_W / 2.f;
        auto widthAt = [](float f) {
            return TOWER_BASE_W - (TOWER_BASE_W - TOWER_TOP_W) * f;
        };

        // latar lajur
        drawQuad(
            d,
            CCPoint(cx - widthAt(0.f) / 2.f, TOWER_Y),
            CCPoint(cx + widthAt(0.f) / 2.f, TOWER_Y),
            CCPoint(cx + widthAt(1.f) / 2.f, TOWER_Y + TOWER_H),
            CCPoint(cx - widthAt(1.f) / 2.f, TOWER_Y + TOWER_H),
            c4f(0.05f, 0.25f, 0.1f, 0.35f)
        );

        // tepi miring dan garis tengah
        auto edge = c4f(0.3f, 1.f, 0.45f, 0.95f);
        d->drawSegment(
            CCPoint(cx - widthAt(0.f) / 2.f, TOWER_Y),
            CCPoint(cx - widthAt(1.f) / 2.f, TOWER_Y + TOWER_H), 1.1f, edge
        );
        d->drawSegment(
            CCPoint(cx + widthAt(0.f) / 2.f, TOWER_Y),
            CCPoint(cx + widthAt(1.f) / 2.f, TOWER_Y + TOWER_H), 1.1f, edge
        );
        d->drawSegment(
            CCPoint(cx, TOWER_Y), CCPoint(cx, TOWER_Y + TOWER_H), 0.4f,
            c4f(0.3f, 1.f, 0.45f, 0.35f)
        );

        // blok klik yang akan datang
        float px = m_player1 ? m_player1->getPositionX() : 0.f;
        for (auto const& n : m_fields->guide) {
            float d1 = n.x1 - px;
            float d2 = n.x2 - px;
            if (d2 < 0.f || d1 > LOOKAHEAD) continue;

            float f1 = (d1 < 0.f ? 0.f : d1) / LOOKAHEAD;
            float f2 = (d2 > LOOKAHEAD ? LOOKAHEAD : d2) / LOOKAHEAD;
            if (f2 - f1 < 0.015f) f2 = f1 + 0.015f;

            float y1 = TOWER_Y + f1 * TOWER_H;
            float y2 = TOWER_Y + f2 * TOWER_H;
            float w1 = widthAt(f1) / 2.f;
            float w2 = widthAt(f2) / 2.f;

            float xl1, xr1, xl2, xr2;
            ccColor4F col;
            if (!n.p2) {
                xl1 = cx - w1 + 1.5f; xr1 = cx - 1.f;
                xl2 = cx - w2 + 1.5f; xr2 = cx - 1.f;
                col = c4f(0.3f, 1.f, 0.45f, 0.92f);
            } else {
                xl1 = cx + 1.f; xr1 = cx + w1 - 1.5f;
                xl2 = cx + 1.f; xr2 = cx + w2 - 1.5f;
                col = c4f(1.f, 0.45f, 0.86f, 0.92f);
            }
            drawQuad(
                d,
                CCPoint(xl1, y1), CCPoint(xr1, y1),
                CCPoint(xr2, y2), CCPoint(xl2, y2), col
            );
        }

        // alas: menyala saat tombol ditekan
        float bw = TOWER_BASE_W / 2.f;
        auto base1 = m_fields->down1 ? c4f(0.3f, 1.f, 0.45f, 1.f) : c4f(0.85f, 0.85f, 0.85f, 0.9f);
        auto base2 = m_fields->down2 ? c4f(1.f, 0.45f, 0.86f, 1.f) : c4f(0.85f, 0.85f, 0.85f, 0.9f);
        drawQuad(
            d,
            CCPoint(TOWER_X, TOWER_Y - 5.f), CCPoint(TOWER_X + bw - 0.5f, TOWER_Y - 5.f),
            CCPoint(TOWER_X + bw - 0.5f, TOWER_Y), CCPoint(TOWER_X, TOWER_Y), base1
        );
        drawQuad(
            d,
            CCPoint(TOWER_X + bw + 0.5f, TOWER_Y - 5.f), CCPoint(TOWER_X + TOWER_BASE_W, TOWER_Y - 5.f),
            CCPoint(TOWER_X + TOWER_BASE_W, TOWER_Y), CCPoint(TOWER_X + bw + 0.5f, TOWER_Y), base2
        );

        // tanda > dan < merah di ujung alas
        auto red = c4f(1.f, 0.25f, 0.25f, 0.95f);
        float ly = TOWER_Y - 2.5f;
        float lx = TOWER_X - 4.f;
        d->drawSegment(CCPoint(lx - 7.f, ly + 7.f), CCPoint(lx, ly), 1.3f, red);
        d->drawSegment(CCPoint(lx, ly), CCPoint(lx - 7.f, ly - 7.f), 1.3f, red);
        float rx = TOWER_X + TOWER_BASE_W + 4.f;
        d->drawSegment(CCPoint(rx + 7.f, ly + 7.f), CCPoint(rx, ly), 1.3f, red);
        d->drawSegment(CCPoint(rx, ly), CCPoint(rx + 7.f, ly - 7.f), 1.3f, red);
    }

    void clearGuideNodes() {
        if (m_fields->guideLayer) {
            m_fields->guideLayer->removeFromParent();
            m_fields->guideLayer = nullptr;
        }
        m_fields->nodes.clear();
        m_fields->nowLine = nullptr;
        m_fields->nowSq = nullptr;
    }

    void unloadGuide() {
        clearGuideNodes();
        m_fields->guide.clear();
    }

    void buildGuideNodes() {
        buildTower();
        clearGuideNodes();
        if (!m_objectLayer) return;

        auto op = static_cast<GLubyte>(Mod::get()->getSettingValue<int64_t>("bar-opacity"));

        auto layer = CCNode::create();
        m_objectLayer->addChild(layer, Z_BASE);
        m_fields->guideLayer = layer;

        for (auto const& n : m_fields->guide) {
            ccColor3B c = n.p2 ? ccColor3B{255, 110, 220} : ccColor3B{70, 255, 120};
            float w = n.x2 - n.x1;
            if (w < 1.f) w = 1.f;

            NoteNodes nn;
            nn.span = makeBar(ccColor4B{c.r, c.g, c.b, 255}, n.x1, w);
            nn.pressLine = makeBar(ccColor4B{c.r, c.g, c.b, 255}, n.x1 - 1.f, 2.f);
            nn.relLine = makeBar(ccColor4B{c.r, c.g, c.b, 255}, n.x2, 2.f);
            nn.pressSq = CCLayerColor::create(ccColor4B{255, 255, 255, 255}, 8.f, 8.f);
            nn.relSq = CCLayerColor::create(ccColor4B{c.r, c.g, c.b, 255}, 8.f, 8.f);

            layer->addChild(nn.span, 0);
            layer->addChild(nn.pressLine, 1);
            layer->addChild(nn.relLine, 1);
            layer->addChild(nn.pressSq, 2);
            layer->addChild(nn.relSq, 2);

            applyNoteOpacity(nn, 3, op);
            nn.state = 3;
            setNoteVisible(nn, false);
            nn.vis = false;
            m_fields->nodes.push_back(nn);
        }

        auto nowLine = makeBar(ccColor4B{210, 210, 210, 150}, 0.f, 2.f);
        layer->addChild(nowLine, 5);
        m_fields->nowLine = nowLine;

        auto nowSq = CCLayerColor::create(ccColor4B{255, 255, 255, 230}, 8.f, 8.f);
        layer->addChild(nowSq, 6);
        m_fields->nowSq = nowSq;
    }

    void updateGuideView() {
        if (!m_fields->guideLayer || !m_player1) return;

        float px = m_player1->getPositionX();
        float py = m_player1->getPositionY();
        auto op = static_cast<GLubyte>(Mod::get()->getSettingValue<int64_t>("bar-opacity"));

        if (m_fields->nowLine) m_fields->nowLine->setPositionX(px - 1.f);
        if (m_fields->nowSq) m_fields->nowSq->setPosition({px - 4.f, py - 4.f});

        int next = -1;
        for (size_t i = 0; i < m_fields->guide.size(); i++) {
            if (m_fields->guide[i].x1 > px + 0.5f) {
                next = static_cast<int>(i);
                break;
            }
        }

        for (size_t i = 0; i < m_fields->guide.size() && i < m_fields->nodes.size(); i++) {
            auto const& n = m_fields->guide[i];
            auto& nn = m_fields->nodes[i];

            bool vis = (n.x2 - px > -300.f) && (n.x1 - px < 700.f);
            if (vis != nn.vis) {
                setNoteVisible(nn, vis);
                nn.vis = vis;
            }
            if (!vis) continue;

            int st;
            if (n.x2 < px) st = 0;
            else if (n.x1 <= px) st = 1;
            else if (static_cast<int>(i) == next) st = 2;
            else st = 3;

            if (st != nn.state) {
                nn.state = st;
                applyNoteOpacity(nn, st, op);
            }

            if (nn.pressSq) nn.pressSq->setPosition({n.x1 - 4.f, py - 4.f});
            if (nn.relSq) nn.relSq->setPosition({n.x2 - 4.f, py - 4.f});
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
        std::sort(notes.begin(), notes.end(), [](Note const& a, Note const& b) {
            return a.x1 < b.x1;
        });
        m_fields->guide = notes;
        buildGuideNodes();
        return static_cast<int>(notes.size());
    }

    void resetLevel() {
        PlayLayer::resetLevel();

        m_fields->down1 = false;
        m_fields->down2 = false;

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
        bool towerOn = mod->getSettingValue<bool>("tower-enabled");
        if (m_fields->tower) {
            m_fields->tower->setVisible(towerOn);
            if (towerOn) drawTower();
        }
        if (m_fields->guideLayer) {
            m_fields->guideLayer->setVisible(mod->getSettingValue<bool>("indicator-enabled"));
        }
        updateGuideView();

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
