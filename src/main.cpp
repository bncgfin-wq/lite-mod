#include <Geode/Geode.hpp>
#include <Geode/cocos/robtop/keyboard_dispatcher/CCKeyboardDispatcher.h>
#include <Geode/ui/TextInput.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <memory>
#include <string>

using namespace geode::prelude;

namespace {
    struct AliveToken {
        bool alive = true;
    };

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

    bool charToKey(char c, int& code, bool& shift) {
        shift = false;
        if (c >= 'a' && c <= 'z') {
            code = c - 'a' + 'A';
            return true;
        }
        if (c >= 'A' && c <= 'Z') {
            code = c;
            shift = true;
            return true;
        }
        if (c >= '0' && c <= '9') {
            code = c;
            return true;
        }
        if (c == ' ') {
            code = 32;
            return true;
        }
        const std::string plain = "-=;,./'[]\\`";
        const int plainCodes[] = {189, 187, 186, 188, 190, 191, 222, 219, 221, 220, 192};
        for (size_t i = 0; i < plain.size(); i++) {
            if (c == plain[i]) {
                code = plainCodes[i];
                return true;
            }
        }
        const std::string shifted = "!@#$%^&*()_+:<>?\"{}|~";
        const int shiftedCodes[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9', '0',
                                    189, 187, 186, 188, 190, 191, 222, 219, 221, 220, 192};
        for (size_t i = 0; i < shifted.size(); i++) {
            if (c == shifted[i]) {
                code = shiftedCodes[i];
                shift = true;
                return true;
            }
        }
        return false;
    }

    std::string sentinel() {
        return std::string(24, '.');
    }
}

class $modify(KbPlayLayer, PlayLayer) {
    struct Fields {
        bool on = false;
        bool ignore = false;
        std::string prev;
        TextInput* input = nullptr;
        std::shared_ptr<AliveToken> token = std::make_shared<AliveToken>();

        ~Fields() {
            token->alive = false;
        }
    };

    void resetInput() {
        if (!m_fields->input) return;
        m_fields->ignore = true;
        m_fields->input->setString(sentinel(), false);
        m_fields->prev = sentinel();
        m_fields->ignore = false;
    }

    void tapKey(int code) {
        sendKey(code, true);
        sendKey(code, false);
    }

    void typeChar(char c) {
        int code = 0;
        bool shift = false;
        if (!charToKey(c, code, shift)) return;
        auto* d = CCKeyboardDispatcher::get();
        if (shift) d->updateModifierKeys(true, false, false, false);
        tapKey(code);
        if (shift) d->updateModifierKeys(false, false, false, false);
    }

    void onInputChanged(const std::string& text) {
        if (m_fields->ignore) return;
        const std::string old = m_fields->prev;
        size_t common = 0;
        while (common < old.size() && common < text.size() && old[common] == text[common]) {
            common++;
        }
        size_t removed = old.size() - common;
        for (size_t i = 0; i < removed; i++) {
            tapKey(8);
        }
        for (size_t i = common; i < text.size(); i++) {
            typeChar(text[i]);
        }
        m_fields->prev = text;
        if (text.size() < 6 || text.size() > 60) {
            resetInput();
        }
    }

    void turnOn() {
        if (m_fields->input) return;
        auto win = CCDirector::sharedDirector()->getWinSize();
        auto input = TextInput::create(180.f, "Typing...", "bigFont.fnt");
        input->setPosition(ccp(110.f, win.height - 25.f));
        auto token = m_fields->token;
        input->setCallback([this, token](const std::string& text) {
            if (!token->alive) return;
            this->onInputChanged(text);
        });
        this->addChild(input, 1000);
        m_fields->input = input;
        m_fields->on = true;
        resetInput();
        input->focus();
    }

    void turnOff() {
        m_fields->ignore = true;
        if (m_fields->input) {
            m_fields->input->unfocus();
            m_fields->input->removeFromParent();
            m_fields->input = nullptr;
        }
        m_fields->on = false;
        m_fields->prev.clear();
        m_fields->ignore = false;
    }

    void toggleKeyboard() {
        if (m_fields->on) {
            turnOff();
        } else {
            turnOn();
        }
    }
};

class $modify(KbPauseLayer, PauseLayer) {
    struct Fields {
        CCLabelBMFont* status = nullptr;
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

        m_fields->status = CCLabelBMFont::create("OFF", "bigFont.fnt");
        m_fields->status->setScale(0.4f);
        m_fields->status->setAnchorPoint(ccp(0.f, 0.5f));
        m_fields->status->setPosition(ccp(100.f, win.height - 30.f));
        this->addChild(m_fields->status, 100);
        updateStatus();
    }

    void updateStatus() {
        if (!m_fields->status) return;
        auto* pl = static_cast<KbPlayLayer*>(PlayLayer::get());
        bool on = pl && pl->m_fields->on;
        m_fields->status->setString(on ? "ON" : "OFF");
    }

    void onToggleKb(CCObject*) {
        auto* pl = static_cast<KbPlayLayer*>(PlayLayer::get());
        if (!pl) return;
        pl->toggleKeyboard();
        updateStatus();
    }
};
