#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <algorithm>
#include <cctype>
#include <random>
#include <string>
#include <vector>

using namespace geode::prelude;

namespace {
    constexpr int kSegLen = 60;
    constexpr int kFailLimit = 6;
}

class $modify(PathBotLayer, PlayLayer) {
    struct Fields {
        bool enabled = false;
        bool holding = false;
        bool finished = false;
        int segFrame = 0;
        int holdLeft = 0;
        int fails = 0;
        int deaths = 0;
        int backups = 0;
        int bestSurvive = 0;
        std::vector<char> macro;
        std::vector<char> seg;
        std::vector<char> plan;
        std::vector<char> bestSeg;
        std::vector<int> cpLens;
        std::mt19937 rng{std::random_device{}()};
        CCLabelBMFont* label = nullptr;
    };

    int randInt(int lo, int hi) {
        std::uniform_int_distribution<int> dist(lo, hi);
        return dist(m_fields->rng);
    }

    void notify(const std::string& text, bool ok) {
        Notification::create(text, ok ? NotificationIcon::Success : NotificationIcon::Error, 2.f)->show();
    }

    std::string levelKey() {
        int id = m_level->m_levelID.value();
        std::string key;
        if (id > 0) {
            key = std::to_string(id);
        } else {
            std::string name = m_level->m_levelName;
            for (char c : name) {
                if (std::isalnum(static_cast<unsigned char>(c))) key.push_back(c);
            }
            if (key.empty()) key = "local";
        }
        return key;
    }

    void updateLabel() {
        if (!m_fields->label) return;
        std::string s = m_fields->finished ? "Path: DONE!" : (m_fields->enabled ? "Path: ON" : "Path: OFF");
        int cps = std::max(0, static_cast<int>(m_fields->cpLens.size()) - 1);
        int frames = static_cast<int>(m_fields->macro.size()) + m_fields->segFrame;
        s += "  CP " + std::to_string(cps);
        s += "  Frames " + std::to_string(frames);
        s += "  Deaths " + std::to_string(m_fields->deaths);
        s += "  Backups " + std::to_string(m_fields->backups);
        m_fields->label->setString(s.c_str());
    }

    void stopHold() {
        if (m_fields->holding) {
            m_player1->releaseButton(PlayerButton::Jump);
            m_fields->holding = false;
        }
    }

    bool sampleWant() {
        auto* p = m_player1;
        if (p->m_isShip || p->m_isDart || p->m_isSwing) {
            int roll = randInt(1, 100);
            return m_fields->holding ? roll > 10 : roll <= 10;
        }
        if (m_fields->holdLeft > 0) {
            m_fields->holdLeft--;
            return true;
        }
        int chance;
        int maxHold;
        if (p->m_isBird) {
            chance = 8;
            maxHold = 1;
        } else if (p->m_isOnGround) {
            chance = 6;
            maxHold = 14;
        } else {
            chance = 1;
            maxHold = 6;
        }
        if (randInt(1, 100) <= chance) {
            m_fields->holdLeft = randInt(0, maxHold);
            return true;
        }
        return false;
    }

    void preparePlan() {
        m_fields->seg.clear();
        m_fields->plan.clear();
        m_fields->segFrame = 0;
        m_fields->holdLeft = 0;
        if (m_fields->bestSurvive > 0) {
            int back = randInt(6, 40 + m_fields->fails * 3);
            int cut = std::max(0, m_fields->bestSurvive - back);
            cut = std::min(cut, static_cast<int>(m_fields->bestSeg.size()));
            m_fields->plan.assign(m_fields->bestSeg.begin(), m_fields->bestSeg.begin() + cut);
        }
    }

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        auto win = CCDirector::sharedDirector()->getWinSize();

        auto menu = CCMenu::create();
        menu->setPosition(ccp(0.f, 0.f));
        auto spr = ButtonSprite::create("Path");
        spr->setScale(0.6f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(PathBotLayer::onTogglePath));
        btn->setPosition(ccp(40.f, 75.f));
        menu->addChild(btn);
        this->addChild(menu, 1000);

        m_fields->label = CCLabelBMFont::create("Path: OFF", "bigFont.fnt");
        m_fields->label->setScale(0.3f);
        m_fields->label->setAnchorPoint(ccp(0.f, 0.5f));
        m_fields->label->setPosition(ccp(75.f, 75.f));
        this->addChild(m_fields->label, 1000);
        updateLabel();
    }

    void onTogglePath(CCObject*) {
        if (m_fields->enabled) {
            m_fields->enabled = false;
            stopHold();
            updateLabel();
            return;
        }
        if (!m_isPracticeMode) {
            this->togglePracticeMode(true);
        }
        m_fields->enabled = true;
        m_fields->finished = false;
        m_fields->macro.clear();
        m_fields->cpLens.assign(1, 0);
        m_fields->deaths = 0;
        m_fields->backups = 0;
        m_fields->fails = 0;
        m_fields->bestSurvive = 0;
        m_fields->bestSeg.clear();
        this->resetLevel();
    }

    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        if (!m_fields->enabled || m_fields->finished) return;

        if (!m_isPracticeMode) {
            m_fields->enabled = false;
            stopHold();
            updateLabel();
            return;
        }
        if (m_player1->m_isDead) return;

        bool want = false;
        if (m_fields->segFrame < static_cast<int>(m_fields->plan.size())) {
            want = m_fields->plan[m_fields->segFrame] != 0;
        } else {
            want = sampleWant();
        }
        m_fields->seg.push_back(want ? 1 : 0);

        if (want && !m_fields->holding) {
            m_player1->pushButton(PlayerButton::Jump);
            m_fields->holding = true;
        } else if (!want && m_fields->holding) {
            m_player1->releaseButton(PlayerButton::Jump);
            m_fields->holding = false;
        }
        m_fields->segFrame++;

        if (m_fields->segFrame >= kSegLen) {
            m_fields->macro.insert(m_fields->macro.end(), m_fields->seg.begin(), m_fields->seg.end());
            m_fields->cpLens.push_back(static_cast<int>(m_fields->macro.size()));
            this->markCheckpoint();
            m_fields->seg.clear();
            m_fields->plan.clear();
            m_fields->segFrame = 0;
            m_fields->fails = 0;
            m_fields->bestSurvive = 0;
            m_fields->bestSeg.clear();
            m_fields->holdLeft = 0;
            updateLabel();
        }
    }

    void resetLevel() {
        if (m_fields->enabled && !m_fields->finished && m_fields->segFrame > 0) {
            m_fields->deaths++;
            m_fields->fails++;
            int reached = m_fields->segFrame;
            if (reached > m_fields->bestSurvive) {
                m_fields->bestSurvive = reached;
                m_fields->bestSeg = m_fields->seg;
            }
            if (m_fields->fails >= kFailLimit && m_fields->cpLens.size() > 1) {
                this->removeLastCheckpoint();
                m_fields->cpLens.pop_back();
                m_fields->macro.resize(m_fields->cpLens.back());
                m_fields->backups++;
                m_fields->fails = 0;
                m_fields->bestSurvive = 0;
                m_fields->bestSeg.clear();
            }
        }
        PlayLayer::resetLevel();
        m_fields->holding = false;
        if (m_fields->enabled && !m_fields->finished) {
            preparePlan();
        }
        updateLabel();
    }

    void levelComplete() {
        if (m_fields->enabled && !m_fields->finished) {
            m_fields->finished = true;
            stopHold();
            m_fields->macro.insert(m_fields->macro.end(), m_fields->seg.begin(), m_fields->seg.end());
            std::string bits;
            bits.reserve(m_fields->macro.size());
            for (char c : m_fields->macro) bits.push_back(c ? '1' : '0');
            Mod::get()->setSavedValue<std::string>("pathmacro_" + levelKey(), bits);
            Mod::get()->saveData();
            notify("Level complete! Macro saved (" + std::to_string(bits.size()) + " frames)", true);
            updateLabel();
        }
        PlayLayer::levelComplete();
    }
};
