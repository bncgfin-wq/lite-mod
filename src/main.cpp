#include <Geode/Geode.hpp>
#include <Geode/cocos/robtop/keyboard_dispatcher/CCKeyboardDispatcher.h>
#include <Geode/modify/PauseLayer.hpp>
#include <string>
#include <vector>

using namespace geode::prelude;

namespace {
    template <class D>
    bool sendKeyImpl(D* d, enumKeyCodes key, bool down) {
        if constexpr (requires { d->dispatchKeyboardMSG(key, down, false, 0.0); }) {
            return d->dispatchKeyboardMSG(key, down, false, 0.0);
        } else {
            return d->dispatchKeyboardMSG(key, down, false);
        }
    }

    void sendKey(int code, bool down) {
        sendKeyImpl(CCKeyboardDispatcher::get(), static_cast<enumKeyCodes>(code), down);
    }
}

class $modify(KbPauseLayer, PauseLayer) {
    struct Fields {
        CCNode* panel = nullptr;
        CCNode* toggleMenu = nullptr;
        CCLabelBMFont* info = nullptr;
        bool shift = false;
        bool ctrl = false;
        std::vector<Ref<CCNode>> hidden;
    };

    void customSetup() {
        PauseLayer::customSetup();
        auto win = CCDirector::sharedDirector()->getWinSize();

        auto menu = CCMenu::create();
        menu->setPosition(ccp(0.f, 0.f));
        auto spr = ButtonSprite::create("Keyboard");
        spr->setScale(0.5f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(KbPauseLayer::onToggleKb));
        btn->setPosition(ccp(55.f, win.height - 30.f));
        menu->addChild(btn);
        this->addChild(menu, 100);
        m_fields->toggleMenu = menu;
    }

    void buildPanel() {
        auto win = CCDirector::sharedDirector()->getWinSize();

        auto panel = CCNode::create();
        panel->setVisible(false);
        this->addChild(panel, 200);
        m_fields->panel = panel;

        float panelW = 400.f;
        float panelH = 190.f;
        auto bg = CCLayerColor::create(ccColor4B{0, 0, 0, 200}, panelW, panelH);
        bg->setPosition(ccp((win.width - panelW) / 2.f, 4.f));
        panel->addChild(bg);

        auto menu = CCMenu::create();
        menu->setPosition(ccp(0.f, 0.f));
        panel->addChild(menu);

        float cx = win.width / 2.f;
        float top = 4.f + panelH - 28.f;
        float dy = 28.f;
        float dx = 36.f;

        auto addBtn = [&](const std::string& text, SEL_MenuHandler sel, int tag, float x, float y, float scale) {
            auto spr = ButtonSprite::create(text.c_str());
            spr->setScale(scale);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, sel);
            btn->setTag(tag);
            btn->setPosition(ccp(x, y));
            menu->addChild(btn);
        };

        const char* rows[4] = {"1234567890", "QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
        for (int r = 0; r < 4; r++) {
            std::string row = rows[r];
            int n = static_cast<int>(row.size());
            float startX = cx - (n - 1) * dx / 2.f;
            for (int i = 0; i < n; i++) {
                addBtn(std::string(1, row[i]), menu_selector(KbPauseLayer::onKey),
                    static_cast<int>(row[i]), startX + i * dx, top - r * dy, 0.5f);
            }
        }

        float y4 = top - 4 * dy;
        float sx = cx - 5 * 56.f / 2.f;
        addBtn("Esc", menu_selector(KbPauseLayer::onKey), 27, sx, y4, 0.5f);
        addBtn("Tab", menu_selector(KbPauseLayer::onKey), 9, sx + 56.f, y4, 0.5f);
        addBtn("Shift", menu_selector(KbPauseLayer::onShift), 0, sx + 112.f, y4, 0.5f);
        addBtn("Ctrl", menu_selector(KbPauseLayer::onCtrl), 0, sx + 168.f, y4, 0.5f);
        addBtn("Bksp", menu_selector(KbPauseLayer::onKey), 8, sx + 224.f, y4, 0.5f);
        addBtn("Enter", menu_selector(KbPauseLayer::onKey), 13, sx + 280.f, y4, 0.5f);

        float y5 = top - 5 * dy;
        addBtn("Space", menu_selector(KbPauseLayer::onKey), 32, cx - 90.f, y5, 0.5f);
        addBtn("<", menu_selector(KbPauseLayer::onKey), 37, cx + 40.f, y5, 0.5f);
        addBtn("^", menu_selector(KbPauseLayer::onKey), 38, cx + 76.f, y5, 0.5f);
        addBtn("v", menu_selector(KbPauseLayer::onKey), 40, cx + 112.f, y5, 0.5f);
        addBtn(">", menu_selector(KbPauseLayer::onKey), 39, cx + 148.f, y5, 0.5f);

        m_fields->info = CCLabelBMFont::create("Keyboard", "bigFont.fnt");
        m_fields->info->setScale(0.3f);
        m_fields->info->setPosition(ccp(cx, 4.f + panelH - 8.f));
        panel->addChild(m_fields->info);

        updateInfo();
    }

    void updateInfo() {
        if (!m_fields->info) return;
        std::string s = "Keyboard   Shift: ";
        s += m_fields->shift ? "ON" : "OFF";
        s += "   Ctrl: ";
        s += m_fields->ctrl ? "ON" : "OFF";
        m_fields->info->setString(s.c_str());
    }

    void applyModifiers() {
        CCKeyboardDispatcher::get()->updateModifierKeys(m_fields->shift, m_fields->ctrl, false, false);
        updateInfo();
    }

    void onToggleKb(CCObject*) {
        if (!m_fields->panel) buildPanel();
        bool show = !m_fields->panel->isVisible();
        if (show) {
            m_fields->hidden.clear();
            for (CCNode* child : this->getChildrenExt()) {
                if (child == m_fields->panel || child == m_fields->toggleMenu) continue;
                if (child->isVisible()) {
                    m_fields->hidden.emplace_back(child);
                    child->setVisible(false);
                }
            }
            m_fields->panel->setVisible(true);
        } else {
            m_fields->panel->setVisible(false);
            for (auto& n : m_fields->hidden) {
                n->setVisible(true);
            }
            m_fields->hidden.clear();
            m_fields->shift = false;
            m_fields->ctrl = false;
            applyModifiers();
        }
    }

    void onShift(CCObject*) {
        m_fields->shift = !m_fields->shift;
        applyModifiers();
    }

    void onCtrl(CCObject*) {
        m_fields->ctrl = !m_fields->ctrl;
        applyModifiers();
    }

    void onKey(CCObject* sender) {
        int code = static_cast<CCNode*>(sender)->getTag();
        sendKey(code, true);
        sendKey(code, false);
    }
};
