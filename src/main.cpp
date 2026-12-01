#include <Geode/Geode.hpp>
#include <Geode/cocos/robtop/keyboard_dispatcher/CCKeyboardDispatcher.h>
#include <Geode/ui/TextInput.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <cctype>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace geode::prelude;

namespace {
    bool g_editorOpen = false;
    std::function<void(int)> g_capture;
    std::vector<std::pair<int, float>> g_pendingUp;
    std::vector<std::pair<int, float>> g_pendingBoundUp;
    std::vector<int> g_pendingActions;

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

    template <class L>
    void clickJump(L* layer, bool down) {
        if constexpr (requires { layer->handleButton(down, 1, true); }) {
            layer->handleButton(down, 1, true);
        } else {
            if (!layer->m_player1) return;
            if (down) layer->m_player1->pushButton(PlayerButton::Jump);
            else layer->m_player1->releaseButton(PlayerButton::Jump);
        }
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

    const char* kActionNames[4] = {"Jump", "Pause", "Restart", "Keyboard OFF"};
    const char* kActionIds[4] = {"jump", "pause", "restart", "toggle"};
    const int kActionDefaults[4] = {87, 80, 82, 192};

    int loadBind(int i) {
        return Mod::get()->getSavedValue<int>(std::string("bind_") + kActionIds[i], kActionDefaults[i]);
    }

    void saveBind(int i, int code) {
        Mod::get()->setSavedValue<int>(std::string("bind_") + kActionIds[i], code);
    }

    bool sameKey(int bound, int code) {
        if (bound == 0) return false;
        if (bound == code) return true;
        if ((bound == 8 && code == 46) || (bound == 46 && code == 8)) return true;
        return false;
    }

    bool isBoundCode(int code) {
        for (int i = 0; i < 4; i++) {
            if (sameKey(loadBind(i), code)) return true;
        }
        return false;
    }

    std::string keyName(int c) {
        if (c == 0) return "None";
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) {
            return std::string(1, static_cast<char>(c));
        }
        if (c >= 112 && c <= 123) return "F" + std::to_string(c - 111);
        switch (c) {
            case 8: return "Backspace";
            case 9: return "Tab";
            case 13: return "Enter";
            case 16: return "Shift";
            case 17: return "Ctrl";
            case 27: return "Esc";
            case 32: return "Space";
            case 33: return "PageUp";
            case 34: return "PageDown";
            case 35: return "End";
            case 36: return "Home";
            case 37: return "Left";
            case 38: return "Up";
            case 39: return "Right";
            case 40: return "Down";
            case 45: return "Insert";
            case 46: return "Delete";
            case 186: return ";";
            case 187: return "=";
            case 188: return ",";
            case 189: return "-";
            case 190: return ".";
            case 191: return "/";
            case 192: return "`";
            case 219: return "[";
            case 220: return "\\";
            case 221: return "]";
            case 222: return "'";
            default: break;
        }
        return "Key " + std::to_string(c);
    }
}

class KeyListener : public CCLayer {
protected:
    bool init() override {
        if (!CCLayer::init()) return false;
        this->setKeyboardEnabled(true);
        this->schedule(schedule_selector(KeyListener::tick));
        return true;
    }

    void tick(float dt);
    void keyDown(enumKeyCodes key, double timestamp) override;
    void keyUp(enumKeyCodes key, double timestamp) override;

public:
    static KeyListener* create() {
        auto ret = new KeyListener();
        if (ret && ret->init()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
    }
};

class $modify(KbPlayLayer, PlayLayer) {
    struct Fields {
        bool on = false;
        bool ignore = false;
        bool jumpHeld = false;
        std::string prev;
        TextInput* input = nullptr;
        std::shared_ptr<AliveToken> token = std::make_shared<AliveToken>();

        ~Fields() {
            token->alive = false;
        }
    };

    void setupHasCompleted() {
        PlayLayer::setupHasCompleted();
        auto kl = KeyListener::create();
        if (kl) this->addChild(kl);
    }

    bool isPauseOpen() {
        auto scene = CCDirector::sharedDirector()->getRunningScene();
        return scene && scene->getChildByType<PauseLayer>(0) != nullptr;
    }

    void resetInput() {
        if (!m_fields->input) return;
        m_fields->ignore = true;
        m_fields->input->setString(sentinel(), false);
        m_fields->prev = sentinel();
        m_fields->ignore = false;
    }

    void tapKey(int code) {
        if (g_editorOpen) {
            if (g_capture) g_capture(code);
            return;
        }
        int64_t ms = Mod::get()->getSettingValue<int64_t>("key-hold-ms");
        if (ms < 20) ms = 20;
        if (ms > 500) ms = 500;
        float hold = static_cast<float>(ms) / 1000.f;

        if (Mod::get()->getSettingValue<bool>("enable-binds") && isBoundCode(code)) {
            onBoundKey(code, true);
            g_pendingBoundUp.emplace_back(code, hold);
            return;
        }
        sendKey(code, true);
        g_pendingUp.emplace_back(code, hold);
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

    void onBoundKey(int code, bool down) {
        if (code == 0) return;
        if (sameKey(loadBind(0), code)) {
            if (down) {
                if (!m_fields->jumpHeld && !isPauseOpen()) {
                    m_fields->jumpHeld = true;
                    clickJump(this, true);
                }
            } else if (m_fields->jumpHeld) {
                m_fields->jumpHeld = false;
                clickJump(this, false);
            }
        }
        if (!down) return;
        if (sameKey(loadBind(1), code)) g_pendingActions.push_back(1);
        if (sameKey(loadBind(2), code)) g_pendingActions.push_back(2);
        if (sameKey(loadBind(3), code)) g_pendingActions.push_back(3);
    }

    void runBoundAction(int action) {
        if (action == 1) {
            if (!isPauseOpen()) this->pauseGame(true);
        } else if (action == 2) {
            if (!isPauseOpen()) this->resetLevel();
        } else if (action == 3) {
            turnOff();
        }
    }

    void refocus(float) {
        if (!m_fields->on || !m_fields->input) return;
        if (!Mod::get()->getSettingValue<bool>("keep-open")) return;
        if (!m_fields->input->isFocused()) {
            m_fields->input->focus();
        }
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

    void pollInput(float) {
        if (!m_fields->input || m_fields->ignore) return;
        std::string cur = m_fields->input->getString();
        if (cur != m_fields->prev) {
            onInputChanged(cur);
        }
    }

    void turnOn() {
        if (m_fields->input) return;
        auto input = TextInput::create(180.f, "Typing...", "bigFont.fnt");
        input->setPosition(ccp(-1000.f, -1000.f));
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
        this->schedule(schedule_selector(KbPlayLayer::pollInput));
    }

    void turnOff() {
        this->unschedule(schedule_selector(KbPlayLayer::refocus));
        this->unschedule(schedule_selector(KbPlayLayer::pollInput));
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

void KeyListener::tick(float dt) {
    auto* pl = static_cast<KbPlayLayer*>(PlayLayer::get());

    for (size_t i = 0; i < g_pendingUp.size();) {
        g_pendingUp[i].second -= dt;
        if (g_pendingUp[i].second <= 0.f) {
            int code = g_pendingUp[i].first;
            g_pendingUp.erase(g_pendingUp.begin() + i);
            sendKey(code, false);
        } else {
            i++;
        }
    }

    for (size_t i = 0; i < g_pendingBoundUp.size();) {
        g_pendingBoundUp[i].second -= dt;
        if (g_pendingBoundUp[i].second <= 0.f) {
            int code = g_pendingBoundUp[i].first;
            g_pendingBoundUp.erase(g_pendingBoundUp.begin() + i);
            if (pl) pl->onBoundKey(code, false);
        } else {
            i++;
        }
    }

    if (!g_pendingActions.empty()) {
        auto actions = g_pendingActions;
        g_pendingActions.clear();
        if (pl) {
            for (int a : actions) {
                pl->runBoundAction(a);
            }
        }
    }
}

void KeyListener::keyDown(enumKeyCodes key, double) {
    if (g_editorOpen) return;
    if (!Mod::get()->getSettingValue<bool>("enable-binds")) return;
    auto* pl = static_cast<KbPlayLayer*>(PlayLayer::get());
    if (pl) pl->onBoundKey(static_cast<int>(key), true);
}

void KeyListener::keyUp(enumKeyCodes key, double) {
    if (g_editorOpen) return;
    if (!Mod::get()->getSettingValue<bool>("enable-binds")) return;
    auto* pl = static_cast<KbPlayLayer*>(PlayLayer::get());
    if (pl) pl->onBoundKey(static_cast<int>(key), false);
}

class BindEditor : public CCLayer {
protected:
    int m_waiting = -1;
    CCLabelBMFont* m_labels[4] = {nullptr, nullptr, nullptr, nullptr};
    CCLabelBMFont* m_status = nullptr;
    std::vector<Ref<CCNode>> m_hidden;

    bool init() override {
        if (!CCLayer::init()) return false;
        g_editorOpen = true;
        g_capture = nullptr;
        auto win = CCDirector::sharedDirector()->getWinSize();
        float cx = win.width / 2.f;

        auto bg = CCLayerColor::create(ccColor4B{0, 0, 0, 225});
        this->addChild(bg);

        auto title = CCLabelBMFont::create("Keybinds", "bigFont.fnt");
        title->setScale(0.6f);
        title->setPosition(ccp(cx, win.height - 22.f));
        this->addChild(title, 2);

        auto menu = CCMenu::create();
        menu->setPosition(ccp(0.f, 0.f));
        this->addChild(menu, 5);

        auto addBtn = [&](const char* text, SEL_MenuHandler sel, int tag, float x, float y, float scale) {
            auto spr = ButtonSprite::create(text);
            spr->setScale(scale);
            auto btn = CCMenuItemSpriteExtra::create(spr, this, sel);
            btn->setTag(tag);
            btn->setPosition(ccp(x, y));
            menu->addChild(btn);
        };

        for (int i = 0; i < 4; i++) {
            float y = win.height - 60.f - i * 30.f;
            m_labels[i] = CCLabelBMFont::create("", "bigFont.fnt");
            m_labels[i]->setScale(0.45f);
            m_labels[i]->setAnchorPoint(ccp(0.f, 0.5f));
            m_labels[i]->setPosition(ccp(50.f, y));
            this->addChild(m_labels[i], 2);
            addBtn("Set", menu_selector(BindEditor::onSet), i, win.width - 120.f, y, 0.45f);
            addBtn("X", menu_selector(BindEditor::onUnbind), i, win.width - 60.f, y, 0.45f);
        }

        m_status = CCLabelBMFont::create("", "bigFont.fnt");
        m_status->setScale(0.35f);
        m_status->setPosition(ccp(cx, win.height - 185.f));
        this->addChild(m_status, 2);

        struct SK {
            const char* name;
            int code;
        };
        const SK row1[] = {{"Delete", 46}, {"Bksp", 8}, {"Enter", 13}, {"Esc", 27}, {"Tab", 9}, {"Space", 32}};
        const SK row2[] = {{"Left", 37}, {"Up", 38}, {"Right", 39}, {"Down", 40}, {"Home", 36}, {"End", 35}};
        float sx = cx - 2.5f * 70.f;
        for (int i = 0; i < 6; i++) {
            addBtn(row1[i].name, menu_selector(BindEditor::onSpecial), row1[i].code, sx + i * 70.f, 95.f, 0.4f);
            addBtn(row2[i].name, menu_selector(BindEditor::onSpecial), row2[i].code, sx + i * 70.f, 65.f, 0.4f);
        }

        addBtn("Reset", menu_selector(BindEditor::onReset), 0, cx - 60.f, 28.f, 0.5f);
        addBtn("Done", menu_selector(BindEditor::onDone), 0, cx + 60.f, 28.f, 0.5f);

        this->setKeyboardEnabled(true);
        this->setKeypadEnabled(true);
        refresh();
        return true;
    }

    void keyDown(enumKeyCodes key, double) override {
        assign(static_cast<int>(key));
    }

    void keyBackClicked() override {
        closeEditor();
    }

    void refresh() {
        for (int i = 0; i < 4; i++) {
            std::string s = std::string(kActionNames[i]) + ": " + keyName(loadBind(i));
            m_labels[i]->setString(s.c_str());
            m_labels[i]->setColor(i == m_waiting ? ccColor3B{255, 220, 0} : ccColor3B{255, 255, 255});
        }
        if (m_waiting >= 0) {
            m_status->setString((std::string("Press a key for: ") + kActionNames[m_waiting]).c_str());
        } else {
            m_status->setString("Tap Set, then press a key or tap a special key");
        }
    }

    void assign(int code) {
        if (m_waiting < 0) return;
        saveBind(m_waiting, code);
        auto r = Mod::get()->saveData();
        (void)r;
        m_waiting = -1;
        g_capture = nullptr;
        refresh();
    }

    void onSet(CCObject* sender) {
        m_waiting = static_cast<CCNode*>(sender)->getTag();
        g_capture = [this](int code) {
            this->assign(code);
        };
        auto* pl = static_cast<KbPlayLayer*>(PlayLayer::get());
        if (pl && !pl->isKeyboardOn()) pl->turnOn();
        refresh();
    }

    void onUnbind(CCObject* sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        saveBind(i, 0);
        auto r = Mod::get()->saveData();
        (void)r;
        if (m_waiting == i) {
            m_waiting = -1;
            g_capture = nullptr;
        }
        refresh();
    }

    void onSpecial(CCObject* sender) {
        assign(static_cast<CCNode*>(sender)->getTag());
    }

    void onReset(CCObject*) {
        for (int i = 0; i < 4; i++) {
            saveBind(i, kActionDefaults[i]);
        }
        auto r = Mod::get()->saveData();
        (void)r;
        m_waiting = -1;
        g_capture = nullptr;
        refresh();
    }

    void onDone(CCObject*) {
        closeEditor();
    }

    void closeEditor() {
        g_editorOpen = false;
        g_capture = nullptr;
        for (auto& n : m_hidden) {
            n->setVisible(true);
        }
        m_hidden.clear();
        this->removeFromParent();
    }

public:
    ~BindEditor() override {
        g_editorOpen = false;
        g_capture = nullptr;
    }

    void rememberHidden(CCNode* node) {
        m_hidden.emplace_back(node);
    }

    static BindEditor* create() {
        auto ret = new BindEditor();
        if (ret && ret->init()) {
            ret->autorelease();
            return ret;
        }
        CC_SAFE_DELETE(ret);
        return nullptr;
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
        auto editor = BindEditor::create();
        if (!editor) return;
        for (CCNode* child : this->getChildrenExt()) {
            if (child->isVisible()) {
                editor->rememberHidden(child);
                child->setVisible(false);
            }
        }
        this->addChild(editor, 500);
    }
};
