#include <Geode/Geode.hpp>
#include <Geode/cocos/robtop/keyboard_dispatcher/CCKeyboardDispatcher.h>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/GeodeUI.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <cctype>
#include <memory>
#include <string>
#include <utility>
#include <vector>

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

    struct KeySpec {
        bool valid = false;
        bool isChar = false;
        char ch = 0;
        int code = 0;
    };

    KeySpec parseKey(std::string s) {
        KeySpec k;
        size_t a = s.find_first_not_of(" \t");
        if (a == std::string::npos) return k;
        size_t b = s.find_last_not_of(" \t");
        s = s.substr(a, b - a + 1);
        std::string l;
        for (char c : s) {
            l.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
        k.valid = true;
        if (l == "space") { k.isChar = true; k.ch = ' '; return k; }
        if (l == "comma") { k.isChar = true; k.ch = ','; return k; }
        if (l == "enter") { k.code = 13; return k; }
        if (l == "esc" || l == "escape") { k.code = 27; return k; }
        if (l == "tab") { k.code = 9; return k; }
        if (l == "bksp" || l == "backspace") { k.code = 8; return k; }
        if (l == "left") { k.code = 37; return k; }
        if (l == "up") { k.code = 38; return k; }
        if (l == "right") { k.code = 39; return k; }
        if (l == "down") { k.code = 40; return k; }
        if (l.size() == 1) { k.isChar = true; k.ch = l[0]; return k; }
        return KeySpec{};
    }

    bool matchesKey(const KeySpec& k, char lc) {
        return k.valid && k.isChar && k.ch == lc;
    }

    struct Remap {
        KeySpec from;
        KeySpec to;
    };

    std::vector<Remap> parseRemaps(const std::string& s) {
        std::vector<Remap> out;
        size_t start = 0;
        while (start <= s.size()) {
            size_t end = s.find(',', start);
            if (end == std::string::npos) end = s.size();
            std::string item = s.substr(start, end - start);
            size_t gt = item.find('>');
            if (gt != std::string::npos) {
                Remap r;
                r.from = parseKey(item.substr(0, gt));
                r.to = parseKey(item.substr(gt + 1));
                if (r.from.valid && r.from.isChar && r.to.valid) {
                    out.push_back(r);
                }
            }
            start = end + 1;
        }
        return out;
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

    void outputKey(const KeySpec& k) {
        if (k.isChar) typeChar(k.ch);
        else tapKey(k.code);
    }

    void doJump() {
        if (!m_player1) return;
        m_player1->pushButton(PlayerButton::Jump);
        int64_t ms = Mod::get()->getSettingValue<int64_t>("jump-hold-ms");
        if (ms < 20) ms = 20;
        if (ms > 500) ms = 500;
        this->scheduleOnce(schedule_selector(KbPlayLayer::releaseJump), static_cast<float>(ms) / 1000.f);
    }

    void releaseJump(float) {
        if (m_player1) m_player1->releaseButton(PlayerButton::Jump);
    }

    void doPause() {
        auto scene = CCDirector::sharedDirector()->getRunningScene();
        if (scene && scene->getChildByType<PauseLayer>(0)) return;
        this->pauseGame(true);
    }

    void deferOff(float) {
        turnOff();
    }

    void refocus(float) {
        if (!m_fields->on || !m_fields->input) return;
        if (!Mod::get()->getSettingValue<bool>("keep-open")) return;
        if (!m_fields->input->isFocused()) {
            m_fields->input->focus();
        }
    }

    void handleChar(char c) {
        auto* mod = Mod::get();
        if (mod->getSettingValue<bool>("enable-binds")) {
            char lc = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (matchesKey(parseKey(mod->getSettingValue<std::string>("toggle-key")), lc)) {
                this->scheduleOnce(schedule_selector(KbPlayLayer::deferOff), 0.02f);
                return;
            }
            if (matchesKey(parseKey(mod->getSettingValue<std::string>("jump-key")), lc)) {
                doJump();
                return;
            }
            if (matchesKey(parseKey(mod->getSettingValue<std::string>("pause-key")), lc)) {
                doPause();
                return;
            }
            if (matchesKey(parseKey(mod->getSettingValue<std::string>("restart-key")), lc)) {
                this->resetLevel();
                return;
            }
            for (auto& r : parseRemaps(mod->getSettingValue<std::string>("remaps"))) {
                if (r.from.ch == lc) {
                    outputKey(r.to);
                    return;
                }
            }
        }
        typeChar(c);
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
            handleChar(text[i]);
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

        input->hideBG();
        input->setTextColor(ccColor4B{0, 0, 0, 0});
        input->setPlaceholderColor(ccColor4B{0, 0, 0, 0});
        input->setCaretColor(ccColor4B{0, 0, 0, 0});
        input->setSelectionColor(ccColor4B{0, 0, 0, 0});
        if (auto l = input->getContentLabel()) l->setVisible(false);
        if (auto l = input->getPlaceholderLabel()) l->setVisible(false);
        if (auto l = input->getCaptionLabel()) l->setVisible(false);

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
        this->schedule(schedule_selector(KbPlayLayer::refocus), 0.4f);
    }

    void turnOff() {
        this->unschedule(schedule_selector(KbPlayLayer::refocus));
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

    bool isKeyboardOn() {
        return m_fields->on;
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

        auto spr2 = ButtonSprite::create("Binds");
        spr2->setScale(0.5f);
        auto btn2 = CCMenuItemSpriteExtra::create(spr2, this, menu_selector(KbPauseLayer::onBinds));
        btn2->setPosition(ccp(55.f, win.height - 58.f));
        menu->addChild(btn2);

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
        bool on = pl && pl->isKeyboardOn();
        m_fields->status->setString(on ? "ON" : "OFF");
    }

    void onToggleKb(CCObject*) {
        auto* pl = static_cast<KbPlayLayer*>(PlayLayer::get());
        if (!pl) return;
        pl->toggleKeyboard();
        updateStatus();
    }

    void onBinds(CCObject*) {
        openSettingsPopup(Mod::get());
    }
};
