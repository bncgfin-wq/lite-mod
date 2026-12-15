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

// Ukuran dasar tower (posisi dan skala diatur dari menu pause / pengaturan mod)
static constexpr float TOWER_BASE_W = 58.f;
static constexpr float TOWER_TOP_W = 30.f;
static constexpr float TOWER_H = 150.f;
static constexpr float LOOKAHEAD = 360.f;

// Jendela penilaian (milidetik)
static constexpr float PERFECT_MS = 30.f;
static constexpr float GOOD_MS = 70.f;
static constexpr float MAX_MS = 140.f;
static constexpr float DEFAULT_SPEED = 311.58f;  // unit per detik, kecepatan 1x

// Baris tombol di menu pause
static constexpr float PAUSE_ROW_Y = 16.f;   // baris slot, dari bawah layar
static constexpr float TOWER_ROW_Y = 42.f;   // baris atur tower
static constexpr float END_ROW_Y = -78.f;    // end screen, dari tengah layar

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

// 1 perfect, 2 good, 3 early/late, 4 miss, 5 extra
static ccColor3B kindColor3(int k) {
    switch (k) {
        case 1: return ccColor3B{120, 255, 255};
        case 2: return ccColor3B{90, 255, 120};
        case 3: return ccColor3B{255, 210, 60};
        case 4: return ccColor3B{255, 70, 70};
        default: return ccColor3B{255, 150, 60};
    }
}

static ccColor4F kindColor4(int k, float a) {
    auto c = kindColor3(k);
    return c4f(c.r / 255.f, c.g / 255.f, c.b / 255.f, a);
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
        CCLabelBMFont* judgeLabel = nullptr;
        CCLabelBMFont* comboLabel = nullptr;
        bool down1 = false;
        bool down2 = false;
        int flashKind[2] = {0, 0};
        float flashT[2] = {0.f, 0.f};

        std::vector<Note> guide;
        std::vector<NoteNodes> nodes;
        CCNode* guideLayer = nullptr;
        CCLayerColor* nowLine = nullptr;
        CCLayerColor* nowSq = nullptr;

        std::vector<char> pressed;
        std::vector<char> released;
        int combo = 0;
        float speed = DEFAULT_SPEED;
        float lastPx = 0.f;
        bool haveLast = false;
    };

    // Kunci penyimpanan slot. Global = bisa dipakai di level mana pun.
    std::string levelBase() {
        if (Mod::get()->getSettingValue<bool>("slots-global")) {
            return "global";
        }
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

        auto judge = CCLabelBMFont::create("", "bigFont.fnt");
        judge->setOpacity(0);
        group->addChild(judge, 2);
        m_fields->judgeLabel = judge;

        auto combo = CCLabelBMFont::create("", "bigFont.fnt");
        group->addChild(combo, 2);
        m_fields->comboLabel = combo;
    }

    void setTower(bool second, bool down) {
        if (second) m_fields->down2 = down;
        else m_fields->down1 = down;
    }

    // ---------- Penilaian ----------

    float unitsFor(float ms) {
        float sp = m_fields->speed > 1.f ? m_fields->speed : DEFAULT_SPEED;
        return ms / 1000.f * sp;
    }

    void flash(bool p2, int kind) {
        int s = p2 ? 1 : 0;
        m_fields->flashKind[s] = kind;
        m_fields->flashT[s] = 0.3f;
    }

    void showJudge(std::string const& text, int kind) {
        auto l = m_fields->judgeLabel;
        if (!l) return;
        l->setString(text.c_str());
        l->setColor(kindColor3(kind));
        l->setOpacity(255);
        l->stopAllActions();
        l->runAction(CCSequence::create(
            CCDelayTime::create(0.35f), CCFadeOut::create(0.4f), nullptr
        ));
    }

    void updateCombo() {
        auto l = m_fields->comboLabel;
        if (!l) return;
        if (m_fields->combo >= 2) {
            l->setString(fmt::format("x{}", m_fields->combo).c_str());
        } else {
            l->setString("");
        }
    }

    void resetJudge(float rx) {
        size_t n = m_fields->guide.size();
        m_fields->pressed.assign(n, 0);
        m_fields->released.assign(n, 0);
        for (size_t i = 0; i < n; i++) {
            if (m_fields->guide[i].x1 < rx - 1.f) {
                m_fields->pressed[i] = 1;
                m_fields->released[i] = 1;
            }
        }
        m_fields->combo = 0;
        updateCombo();
        m_fields->haveLast = false;
    }

    // d = posisi pemain - posisi target (negatif = terlalu awal)
    void showResult(float d, bool p2, bool isRelease) {
        float sp = m_fields->speed > 1.f ? m_fields->speed : DEFAULT_SPEED;
        float ms = d / sp * 1000.f;
        float a = std::abs(ms);

        int kind;
        std::string name;
        if (a <= PERFECT_MS) {
            kind = 1;
            name = "PERFECT";
            m_fields->combo++;
        } else if (a <= GOOD_MS) {
            kind = 2;
            name = "GOOD";
            m_fields->combo++;
        } else {
            kind = 3;
            name = ms < 0.f ? "EARLY" : "LATE";
            m_fields->combo = 0;
        }
        std::string text = fmt::format(
            "{}{} {:+d}ms", isRelease ? "REL " : "", name, static_cast<int>(std::lround(ms))
        );
        flash(p2, kind);
        showJudge(text, kind);
        updateCombo();
    }

    void judgePress(PlayerObject* p) {
        if (m_fields->guide.empty()) return;
        if (!Mod::get()->getSettingValue<bool>("judge-enabled")) return;
        if (m_fields->pressed.size() != m_fields->guide.size()) return;

        float px = p->getPositionX();
        bool p2 = p->m_isSecondPlayer;
        float win = unitsFor(MAX_MS);

        int best = -1;
        float bestAbs = 1e9f;
        float bestD = 0.f;
        for (size_t i = 0; i < m_fields->guide.size(); i++) {
            auto const& n = m_fields->guide[i];
            if (n.x1 - px > win) break;
            if (n.p2 != p2 || m_fields->pressed[i]) continue;
            float d = px - n.x1;
            if (std::abs(d) < bestAbs) {
                bestAbs = std::abs(d);
                bestD = d;
                best = static_cast<int>(i);
            }
        }

        if (best < 0 || bestAbs > win) {
            m_fields->combo = 0;
            flash(p2, 5);
            showJudge("EXTRA", 5);
            updateCombo();
            return;
        }
        m_fields->pressed[best] = 1;
        showResult(bestD, p2, false);
    }

    void judgeRelease(PlayerObject* p) {
        if (m_fields->guide.empty()) return;
        if (!Mod::get()->getSettingValue<bool>("judge-enabled")) return;
        if (m_fields->released.size() != m_fields->guide.size()) return;

        float px = p->getPositionX();
        bool p2 = p->m_isSecondPlayer;
        float win = unitsFor(MAX_MS);

        int best = -1;
        float bestAbs = 1e9f;
        float bestD = 0.f;
        for (size_t i = 0; i < m_fields->guide.size(); i++) {
            auto const& n = m_fields->guide[i];
            if (n.p2 != p2 || !m_fields->pressed[i] || m_fields->released[i]) continue;
            float d = px - n.x2;
            if (std::abs(d) < bestAbs) {
                bestAbs = std::abs(d);
                bestD = d;
                best = static_cast<int>(i);
            }
        }
        if (best < 0 || bestAbs > win) return;
        m_fields->released[best] = 1;
        showResult(bestD, p2, true);
    }

    void scanMisses() {
        if (m_fields->guide.empty() || !m_player1) return;
        if (!Mod::get()->getSettingValue<bool>("judge-enabled")) return;
        if (m_fields->pressed.size() != m_fields->guide.size()) return;

        float px = m_player1->getPositionX();
        float win = unitsFor(MAX_MS);
        for (size_t i = 0; i < m_fields->guide.size(); i++) {
            auto const& n = m_fields->guide[i];
            if (n.x1 > px) break;
            if (m_fields->pressed[i]) continue;
            if (px - n.x1 > win) {
                m_fields->pressed[i] = 1;
                m_fields->released[i] = 1;
                m_fields->combo = 0;
                flash(n.p2, 4);
                showJudge("MISS", 4);
                updateCombo();
            }
        }
    }

    // ---------- Gambar tower ----------

    void drawTower() {
        auto d = m_fields->towerDraw;
        if (!d) return;
        d->clear();

        auto mod = Mod::get();
        float tx = static_cast<float>(mod->getSettingValue<int64_t>("tower-x"));
        float ty = static_cast<float>(mod->getSettingValue<int64_t>("tower-y"));
        float S = static_cast<float>(mod->getSettingValue<int64_t>("tower-scale")) / 100.f;
        if (S < 0.2f) S = 0.2f;

        float bw = TOWER_BASE_W * S;
        float tw = TOWER_TOP_W * S;
        float th = TOWER_H * S;
        float cx = tx + bw / 2.f;
        auto widthAt = [&](float f) { return bw - (bw - tw) * f; };
        auto yAt = [&](float f) { return ty + f * th; };

        auto green = c4f(0.3f, 1.f, 0.45f, 1.f);
        auto pink = c4f(1.f, 0.45f, 0.86f, 1.f);

        // latar lajur
        drawQuad(
            d,
            CCPoint(cx - widthAt(0.f) / 2.f, yAt(0.f)),
            CCPoint(cx + widthAt(0.f) / 2.f, yAt(0.f)),
            CCPoint(cx + widthAt(1.f) / 2.f, yAt(1.f)),
            CCPoint(cx - widthAt(1.f) / 2.f, yAt(1.f)),
            c4f(0.02f, 0.12f, 0.06f, 0.55f)
        );

        // zona tekan di alas
        {
            float f = 0.07f;
            drawQuad(
                d,
                CCPoint(cx - widthAt(0.f) / 2.f, yAt(0.f)),
                CCPoint(cx + widthAt(0.f) / 2.f, yAt(0.f)),
                CCPoint(cx + widthAt(f) / 2.f, yAt(f)),
                CCPoint(cx - widthAt(f) / 2.f, yAt(f)),
                c4f(1.f, 1.f, 1.f, 0.12f)
            );
        }

        // garis jarak
        float ticks[3] = {0.25f, 0.5f, 0.75f};
        for (float f : ticks) {
            d->drawSegment(
                CCPoint(cx - widthAt(f) / 2.f, yAt(f)),
                CCPoint(cx + widthAt(f) / 2.f, yAt(f)),
                0.35f, c4f(0.3f, 1.f, 0.45f, 0.22f)
            );
        }

        // tepi miring, tepi atas, garis tengah
        auto edge = c4f(0.3f, 1.f, 0.45f, 0.95f);
        d->drawSegment(
            CCPoint(cx - widthAt(0.f) / 2.f, yAt(0.f)),
            CCPoint(cx - widthAt(1.f) / 2.f, yAt(1.f)), 1.1f * S, edge
        );
        d->drawSegment(
            CCPoint(cx + widthAt(0.f) / 2.f, yAt(0.f)),
            CCPoint(cx + widthAt(1.f) / 2.f, yAt(1.f)), 1.1f * S, edge
        );
        d->drawSegment(
            CCPoint(cx - widthAt(1.f) / 2.f, yAt(1.f)),
            CCPoint(cx + widthAt(1.f) / 2.f, yAt(1.f)), 0.8f * S, c4f(0.3f, 1.f, 0.45f, 0.5f)
        );
        d->drawSegment(
            CCPoint(cx, yAt(0.f)), CCPoint(cx, yAt(1.f)), 0.4f,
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

            float y1 = yAt(f1);
            float y2 = yAt(f2);
            float w1 = widthAt(f1) / 2.f;
            float w2 = widthAt(f2) / 2.f;
            float inset = 1.5f * S;

            float xl1, xr1, xl2, xr2;
            ccColor4F col = n.p2 ? pink : green;
            if (!n.p2) {
                xl1 = cx - w1 + inset; xr1 = cx - 1.f;
                xl2 = cx - w2 + inset; xr2 = cx - 1.f;
            } else {
                xl1 = cx + 1.f; xr1 = cx + w1 - inset;
                xl2 = cx + 1.f; xr2 = cx + w2 - inset;
            }
            col.a = 0.95f - 0.4f * f1;
            drawQuad(
                d,
                CCPoint(xl1, y1), CCPoint(xr1, y1),
                CCPoint(xr2, y2), CCPoint(xl2, y2), col
            );
            // garis terang di titik tekan
            d->drawSegment(
                CCPoint(xl1, y1), CCPoint(xr1, y1), 0.7f * S,
                c4f(1.f, 1.f, 1.f, col.a)
            );
        }

        // cahaya saat tombol ditekan dan kedipan hasil penilaian
        for (int s = 0; s < 2; s++) {
            bool down = s == 0 ? m_fields->down1 : m_fields->down2;
            float xa, xb, xa2, xb2;
            float f = 0.2f;
            if (s == 0) {
                xa = cx - widthAt(0.f) / 2.f; xb = cx - 0.5f;
                xa2 = cx - widthAt(f) / 2.f; xb2 = cx - 0.5f;
            } else {
                xa = cx + 0.5f; xb = cx + widthAt(0.f) / 2.f;
                xa2 = cx + 0.5f; xb2 = cx + widthAt(f) / 2.f;
            }
            if (down) {
                auto pc = s == 0 ? green : pink;
                pc.a = 0.28f;
                drawQuad(
                    d, CCPoint(xa, yAt(0.f)), CCPoint(xb, yAt(0.f)),
                    CCPoint(xb2, yAt(f)), CCPoint(xa2, yAt(f)), pc
                );
            }
            if (m_fields->flashT[s] > 0.f) {
                float a = m_fields->flashT[s] / 0.3f;
                drawQuad(
                    d, CCPoint(xa, yAt(0.f)), CCPoint(xb, yAt(0.f)),
                    CCPoint(xb2, yAt(f)), CCPoint(xa2, yAt(f)),
                    kindColor4(m_fields->flashKind[s], 0.55f * a)
                );
            }
        }

        // alas: menyala saat tombol ditekan
        float half = bw / 2.f;
        float bh = 5.f * S;
        auto idle = c4f(0.85f, 0.85f, 0.85f, 0.9f);
        auto base1 = m_fields->down1 ? green : idle;
        auto base2 = m_fields->down2 ? pink : idle;
        drawQuad(
            d,
            CCPoint(tx, ty - bh), CCPoint(tx + half - 0.5f, ty - bh),
            CCPoint(tx + half - 0.5f, ty), CCPoint(tx, ty), base1
        );
        drawQuad(
            d,
            CCPoint(tx + half + 0.5f, ty - bh), CCPoint(tx + bw, ty - bh),
            CCPoint(tx + bw, ty), CCPoint(tx + half + 0.5f, ty), base2
        );

        // tanda > dan < merah di ujung alas
        auto red = c4f(1.f, 0.25f, 0.25f, 0.95f);
        float ly = ty - bh / 2.f;
        float lx = tx - 4.f * S;
        float a7 = 7.f * S;
        d->drawSegment(CCPoint(lx - a7, ly + a7), CCPoint(lx, ly), 1.3f * S, red);
        d->drawSegment(CCPoint(lx, ly), CCPoint(lx - a7, ly - a7), 1.3f * S, red);
        float rx = tx + bw + 4.f * S;
        d->drawSegment(CCPoint(rx + a7, ly + a7), CCPoint(rx, ly), 1.3f * S, red);
        d->drawSegment(CCPoint(rx, ly), CCPoint(rx + a7, ly - a7), 1.3f * S, red);

        // teks penilaian dan combo
        if (m_fields->judgeLabel) {
            m_fields->judgeLabel->setPosition({cx, ty - 22.f * S});
            m_fields->judgeLabel->setScale(0.32f * S);
        }
        if (m_fields->comboLabel) {
            m_fields->comboLabel->setPosition({cx, ty + th + 10.f * S});
            m_fields->comboLabel->setScale(0.32f * S);
        }
    }

    // ---------- Garis klik di level ----------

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
        m_fields->pressed.clear();
        m_fields->released.clear();
        m_fields->combo = 0;
        updateCombo();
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

        resetJudge(m_player1 ? m_player1->getPositionX() : 0.f);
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

    // ---------- Simpan / muat / buat / hapus ----------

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

    // Buat slot kosong. false = nama sudah ada.
    bool createSlot(std::string const& name) {
        auto base = levelBase();
        auto mod = Mod::get();
        auto list = splitSlots(mod->getSavedValue<std::string>("slots-" + base, ""));
        if (std::find(list.begin(), list.end(), name) != list.end()) return false;

        list.push_back(name);
        mod->setSavedValue<std::string>("slots-" + base, joinSlots(list));
        mod->setSavedValue<std::string>("slot-" + base + "-" + name, "");
        auto r = mod->saveData();
        (void)r;
        return true;
    }

    // Hapus slot. false = slot tidak ditemukan.
    bool deleteSlot(std::string const& name) {
        auto base = levelBase();
        auto mod = Mod::get();
        auto list = splitSlots(mod->getSavedValue<std::string>("slots-" + base, ""));
        auto it = std::find(list.begin(), list.end(), name);
        if (it == list.end()) return false;

        list.erase(it);
        mod->setSavedValue<std::string>("slots-" + base, joinSlots(list));
        mod->setSavedValue<std::string>("slot-" + base + "-" + name, "");
        auto r = mod->saveData();
        (void)r;
        return true;
    }

    // ---------- Siklus level ----------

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

        resetJudge(rx);
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);

        auto mod = Mod::get();

        // perkiraan kecepatan pemain (unit per detik)
        if (m_player1) {
            float px = m_player1->getPositionX();
            if (m_fields->haveLast && dt > 0.f) {
                float v = (px - m_fields->lastPx) / dt;
                if (v > 50.f && v < 1500.f) {
                    m_fields->speed = m_fields->speed * 0.8f + v * 0.2f;
                }
            }
            m_fields->lastPx = px;
            m_fields->haveLast = true;
        }

        for (int s = 0; s < 2; s++) {
            if (m_fields->flashT[s] > 0.f) m_fields->flashT[s] -= dt;
        }

        scanMisses();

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

        judgePress(p);
    }

    void onClickUp(PlayerObject* p) {
        for (auto it = m_fields->marks.rbegin(); it != m_fields->marks.rend(); ++it) {
            if (it->open && it->player == p) {
                float x = p->getPositionX();
                it->endX = x < it->startX ? it->startX : x;
                it->open = false;
                judgeRelease(p);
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

// Baris tombol: < nama > New Save Load Off Del
class SlotRow : public CCNode {
public:
    TextInput* m_input = nullptr;
    std::vector<std::string> m_slots;
    int m_idx = -1;
    std::string m_delPending;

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
        add("New", menu_selector(SlotRow::onNew), 4.f);
        add("Save", menu_selector(SlotRow::onSave), 38.f);
        add("Load", menu_selector(SlotRow::onLoad), 72.f);
        add("Off", menu_selector(SlotRow::onOff), 104.f);
        add("Del", menu_selector(SlotRow::onDel), 136.f);

        m_input = TextInput::create(80.f, "Name", "bigFont.fnt");
        m_input->setPosition({center.x - 92.f, center.y});
        std::string first = m_slots.empty() ? std::string("Run 1") : m_slots[0];
        m_input->setString(first, false);
        m_idx = m_slots.empty() ? -1 : 0;
        menu->addChild(m_input);

        return true;
    }

    void stepSlot(int dir) {
        m_delPending.clear();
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

    // Buat slot kosong baru dan langsung pilih
    void onNew(CCObject*) {
        m_delPending.clear();
        auto l = getIndLayer();
        if (!l || !m_input) return;
        refreshSlots();

        std::string name = cleanName(m_input->getString());
        if (name.empty() || std::find(m_slots.begin(), m_slots.end(), name) != m_slots.end()) {
            name = nextName();
        }
        if (!l->createSlot(name)) {
            notify(fmt::format("'{}' already exists", name), false);
            return;
        }
        refreshSlots();
        m_input->setString(name, false);
        auto it = std::find(m_slots.begin(), m_slots.end(), name);
        m_idx = it == m_slots.end() ? -1 : static_cast<int>(it - m_slots.begin());
        notify(fmt::format("Created '{}'. Tap Save to fill it", name), true);
    }

    void onSave(CCObject*) {
        m_delPending.clear();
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
        m_delPending.clear();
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
        m_delPending.clear();
        auto l = getIndLayer();
        if (!l) return;
        l->unloadGuide();
        notify("Guide off", true);
    }

    // Hapus slot: ketuk dua kali untuk konfirmasi
    void onDel(CCObject*) {
        auto l = getIndLayer();
        if (!l || !m_input) return;
        refreshSlots();

        std::string name = cleanName(m_input->getString());
        if (name.empty() ||
            std::find(m_slots.begin(), m_slots.end(), name) == m_slots.end()) {
            m_delPending.clear();
            notify("Pick a saved slot to delete", false);
            return;
        }
        if (m_delPending != name) {
            m_delPending = name;
            notify(fmt::format("Tap Del again to delete '{}'", name), false);
            return;
        }

        m_delPending.clear();
        int oldIdx = m_idx;
        l->deleteSlot(name);
        refreshSlots();

        if (m_slots.empty()) {
            m_idx = -1;
            m_input->setString(nextName(), false);
        } else {
            if (oldIdx < 0) oldIdx = 0;
            if (oldIdx >= static_cast<int>(m_slots.size())) {
                oldIdx = static_cast<int>(m_slots.size()) - 1;
            }
            m_idx = oldIdx;
            m_input->setString(m_slots[m_idx], false);
        }
        notify(fmt::format("Deleted '{}'", name), true);
    }
};

// Baris atur tower: geser, ukuran, reset
class TowerRow : public CCNode {
public:
    static TowerRow* create(CCMenu* menu, CCPoint center) {
        auto ret = new TowerRow();
        if (ret->init(menu, center)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }

    CCSprite* arrow(float rot, bool flip) {
        auto s = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        s->setScale(0.45f);
        s->setRotation(rot);
        s->setFlipX(flip);
        return s;
    }

    bool init(CCMenu* menu, CCPoint center) {
        if (!CCNode::init()) return false;

        auto add = [&](CCNode* spr, int tag, float dx) {
            auto btn = CCMenuItemSpriteExtra::create(
                spr, this, menu_selector(TowerRow::onBtn)
            );
            btn->setTag(tag);
            btn->setPosition({center.x + dx, center.y});
            menu->addChild(btn);
        };

        auto label = CCLabelBMFont::create("Tower", "bigFont.fnt");
        label->setScale(0.35f);
        label->setPosition({center.x - 115.f, center.y});
        menu->addChild(label);

        add(arrow(0.f, false), 1, -70.f);   // kiri
        add(arrow(0.f, true), 2, -42.f);    // kanan
        add(arrow(90.f, false), 3, -14.f);  // atas
        add(arrow(-90.f, false), 4, 14.f);  // bawah

        auto minus = ButtonSprite::create("-");
        minus->setScale(0.38f);
        add(minus, 5, 48.f);
        auto plus = ButtonSprite::create("+");
        plus->setScale(0.38f);
        add(plus, 6, 76.f);
        auto reset = ButtonSprite::create("Reset");
        reset->setScale(0.38f);
        add(reset, 7, 118.f);

        return true;
    }

    void onBtn(CCObject* sender) {
        auto mod = Mod::get();
        int64_t x = mod->getSettingValue<int64_t>("tower-x");
        int64_t y = mod->getSettingValue<int64_t>("tower-y");
        int64_t sc = mod->getSettingValue<int64_t>("tower-scale");

        int tag = static_cast<CCNode*>(sender)->getTag();
        switch (tag) {
            case 1: x -= 8; break;
            case 2: x += 8; break;
            case 3: y += 8; break;
            case 4: y -= 8; break;
            case 5: sc -= 10; break;
            case 6: sc += 10; break;
            default: x = 18; y = 42; sc = 100; break;
        }
        if (x < 0) x = 0;
        if (x > 600) x = 600;
        if (y < 0) y = 0;
        if (y > 320) y = 320;
        if (sc < 40) sc = 40;
        if (sc > 250) sc = 250;

        (void)mod->setSettingValue<int64_t>("tower-x", x);
        (void)mod->setSettingValue<int64_t>("tower-y", y);
        (void)mod->setSettingValue<int64_t>("tower-scale", sc);

        if (auto l = getIndLayer()) l->drawTower();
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

        float cx = winSize.width / 2.f;
        auto row = SlotRow::create(menu, CCPoint{cx, PAUSE_ROW_Y});
        if (row) menu->addChild(row);

        auto trow = TowerRow::create(menu, CCPoint{cx, TOWER_ROW_Y});
        if (trow) menu->addChild(trow);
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
