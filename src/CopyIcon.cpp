#include <Geode/Geode.hpp>
#include <Geode/modify/ProfilePage.hpp>

using namespace geode::prelude;

// Ubah angka ini kalau posisi tombol kurang pas
static constexpr float BTN_OFFSET_X = 55.f;  // makin besar = makin ke kanan
static constexpr float BTN_OFFSET_Y = 0.f;   // makin besar = makin ke atas
static constexpr float BTN_SCALE = 0.5f;

class $modify(CopyIconsProfilePage, ProfilePage) {
    void loadPageFromUserInfo(GJUserScore* score) {
        ProfilePage::loadPageFromUserInfo(score);

        if (m_ownProfile) return;
        if (!m_buttonMenu || !m_usernameLabel) return;

        if (auto old = m_buttonMenu->getChildByID("copy-icons-btn"_spr)) {
            old->removeFromParent();
        }

        auto spr = ButtonSprite::create("Copy Icons");
        spr->setScale(BTN_SCALE);
        auto btn = CCMenuItemSpriteExtra::create(
            spr, this, menu_selector(CopyIconsProfilePage::onCopyIcons)
        );
        btn->setID("copy-icons-btn"_spr);

        auto lbl = m_usernameLabel;
        CCPoint pos = lbl->getPosition();
        if (lbl->getParent()) {
            auto world = lbl->getParent()->convertToWorldSpace(lbl->getPosition());
            pos = m_buttonMenu->convertToNodeSpace(world);
        }
        pos.x += lbl->getScaledContentSize().width / 2.f
               + spr->getScaledContentSize().width / 2.f
               + BTN_OFFSET_X;
        pos.y += BTN_OFFSET_Y;
        btn->setPosition(pos);

        m_buttonMenu->addChild(btn);
    }

    void onCopyIcons(CCObject*) {
        auto s = m_score;
        if (!s) return;
        auto gm = GameManager::get();

        if (s->m_playerCube > 0) gm->setPlayerFrame(s->m_playerCube);
        if (s->m_playerShip > 0) gm->setPlayerShip(s->m_playerShip);
        if (s->m_playerBall > 0) gm->setPlayerBall(s->m_playerBall);
        if (s->m_playerUfo > 0) gm->setPlayerBird(s->m_playerUfo);
        if (s->m_playerWave > 0) gm->setPlayerDart(s->m_playerWave);
        if (s->m_playerRobot > 0) gm->setPlayerRobot(s->m_playerRobot);
        if (s->m_playerSpider > 0) gm->setPlayerSpider(s->m_playerSpider);
        if (s->m_playerSwing > 0) gm->setPlayerSwing(s->m_playerSwing);
        if (s->m_playerJetpack > 0) gm->setPlayerJetpack(s->m_playerJetpack);

        gm->setPlayerColor(s->m_color1);
        gm->setPlayerColor2(s->m_color2);
        gm->setPlayerColor3(s->m_color3);
        gm->setPlayerGlow(s->m_glowEnabled);

        if (s->m_playerStreak > 0) gm->setPlayerStreak(s->m_playerStreak);
        if (s->m_playerExplosion > 0) gm->setPlayerDeathEffect(s->m_playerExplosion);

        Notification::create("Icon disalin!", NotificationIcon::Success)->show();
    }
};
