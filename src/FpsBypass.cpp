#include <Geode/Geode.hpp>
#include <Geode/modify/CCDisplayLinkDirector.hpp>
#include <Geode/modify/MoreVideoOptionsLayer.hpp>

using namespace geode::prelude;

// Posisi baris tombol di menu Video (0,0 = tengah layar)
static constexpr float BAR_X = 0.f;
static constexpr float BAR_Y = -120.f;

static constexpr int PRESETS[] = {30, 60, 75, 80, 90, 120, 144, 165, 240, 360, 480, 720, 1000};
static constexpr int PRESET_COUNT = sizeof(PRESETS) / sizeof(PRESETS[0]);

static double g_lastInterval = 1.0 / 60.0;

static void applyFps() {
    CCDirector::get()->setAnimationInterval(g_lastInterval);
}

static int nearestIndex(int fps) {
    int best = 0;
    for (int i = 1; i < PRESET_COUNT; i++) {
        if (std::abs(PRESETS[i] - fps) < std::abs(PRESETS[best] - fps)) best = i;
    }
    return best;
}

class $modify(FpsBypassDirector, CCDisplayLinkDirector) {
    void setAnimationInterval(double interval) {
        double use = interval;
        bool on = Mod::get()->getSettingValue<bool>("fps-enabled");
        if (on) {
            auto fps = Mod::get()->getSettingValue<int64_t>("fps-target");
            if (fps >= 1) use = 1.0 / static_cast<double>(fps);
        }
        if (!on || std::abs(interval - use) > 1e-9) {
            g_lastInterval = interval;
        }
        CCDisplayLinkDirector::setAnimationInterval(use);
    }
};

class $modify(FpsBypassVideo, MoreVideoOptionsLayer) {
    struct Fields {
        CCLabelBMFont* m_fpsLabel = nullptr;
        ButtonSprite* m_toggleSpr = nullptr;
    };

    bool init() {
        if (!MoreVideoOptionsLayer::init()) return false;
        if (!m_buttonMenu) return true;

        int fps = static_cast<int>(Mod::get()->getSettingValue<int64_t>("fps-target"));
        bool on = Mod::get()->getSettingValue<bool>("fps-enabled");

        auto toggleSpr = ButtonSprite::create(on ? "Bypass ON" : "Bypass OFF");
        toggleSpr->setScale(0.5f);
        auto toggleBtn = CCMenuItemSpriteExtra::create(
            toggleSpr, this, menu_selector(FpsBypassVideo::onFpsToggle)
        );
        toggleBtn->setPosition({BAR_X - 95.f, BAR_Y});
        m_buttonMenu->addChild(toggleBtn);
        m_fields->m_toggleSpr = toggleSpr;

        auto leftSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        leftSpr->setScale(0.5f);
        auto leftBtn = CCMenuItemSpriteExtra::create(
            leftSpr, this, menu_selector(FpsBypassVideo::onFpsPrev)
        );
        leftBtn->setPosition({BAR_X + 10.f, BAR_Y});
        m_buttonMenu->addChild(leftBtn);

        auto label = CCLabelBMFont::create(fmt::format("{} FPS", fps).c_str(), "bigFont.fnt");
        label->setScale(0.45f);
        label->setPosition({BAR_X + 60.f, BAR_Y});
        m_buttonMenu->addChild(label);
        m_fields->m_fpsLabel = label;

        auto rightSpr = CCSprite::createWithSpriteFrameName("GJ_arrow_01_001.png");
        rightSpr->setFlipX(true);
        rightSpr->setScale(0.5f);
        auto rightBtn = CCMenuItemSpriteExtra::create(
            rightSpr, this, menu_selector(FpsBypassVideo::onFpsNext)
        );
        rightBtn->setPosition({BAR_X + 110.f, BAR_Y});
        m_buttonMenu->addChild(rightBtn);

        return true;
    }

    void stepFps(int dir) {
        int cur = static_cast<int>(Mod::get()->getSettingValue<int64_t>("fps-target"));
        int idx = nearestIndex(cur) + dir;
        if (idx < 0) idx = 0;
        if (idx > PRESET_COUNT - 1) idx = PRESET_COUNT - 1;
        int fps = PRESETS[idx];
        (void)Mod::get()->setSettingValue<int64_t>("fps-target", static_cast<int64_t>(fps));
        if (m_fields->m_fpsLabel) {
            m_fields->m_fpsLabel->setString(fmt::format("{} FPS", fps).c_str());
        }
        applyFps();
    }

    void onFpsPrev(CCObject*) { stepFps(-1); }
    void onFpsNext(CCObject*) { stepFps(1); }

    void onFpsToggle(CCObject*) {
        bool now = !Mod::get()->getSettingValue<bool>("fps-enabled");
        (void)Mod::get()->setSettingValue<bool>("fps-enabled", now);
        if (m_fields->m_toggleSpr) {
            m_fields->m_toggleSpr->setString(now ? "Bypass ON" : "Bypass OFF");
        }
        applyFps();
    }
};
