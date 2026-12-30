/**
 * @file game_roles.cpp
 * @brief Pre-round PvP class selection and role passives
 *
 * The ROLE SELECT setting turns team modes into class-based matches. Before a
 * round starts a timed overlay lists every class; no two players on the same
 * team may hold the same one. Bots fill the remaining slots as soon as the
 * humans have locked in. The role tables themselves live in game/roles.hpp so
 * the client and the dedicated server agree on every id and effect.
 */

#define GLFW_INCLUDE_NONE
#include "game.hpp"
#include "../game/local_bots.hpp"
#include "../ui/ui_helpers.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

namespace {
constexpr float kClassSelectSeconds = 20.0f;
/// Grace after the player locks in, so the board is readable before it closes.
constexpr float kClassSelectLockGrace = 1.6f;

/// First enabled role not yet taken on the team.
int firstFreeRoleFor(const bool taken[roles::COUNT], uint32_t disabledMask) {
    for (int r = roles::RADIO_OPERATOR; r < roles::COUNT; ++r) {
        if (taken[r]) continue;
        if (disabledMask & (1u << r)) continue;
        return r;
    }
    return roles::NONE;
}
} // namespace

void Game::resetRoleRound() {
    localRole_ = roles::NONE;
    remoteRoles_.clear();
    classSelectLocked_ = false;
    classSelectBotsFilled_ = false;
}

void Game::openClassSelect() {
    if (!roleSelectionEnabled()) return;
    resetRoleRound();
    classSelectSwitch_ = false;
    roleBeforeSwitch_ = roles::NONE;
    classSelectTimer_ = kClassSelectSeconds;
    classSelectIndex_ = roles::RADIO_OPERATOR;
    // Skip classes disabled in SETTINGS > ROLES.
    while (classSelectIndex_ < roles::COUNT &&
           !roleAllowed(classSelectIndex_)) {
        ++classSelectIndex_;
    }
    if (classSelectIndex_ >= roles::COUNT) classSelectIndex_ = roles::RADIO_OPERATOR;
    gameState = CLASS_SELECT;
    inp.resetNavKeys();
    menuJustEntered = true;
    playUiSound("ui_select");
}

bool Game::roleAllowed(int role) const {
    if (!roles::valid(role)) return false;
    return (gameSettings_.disabledRoles & (1u << role)) == 0;
}

bool Game::canChangeRoleNow() const {
    if (!roleSelectionEnabled() || !gameInProgress_ || isDead ||
        spectatorMode || matchOver_) {
        return false;
    }
    if (isPlanting || isDefusing) return false;
    // Round-based modes only allow the switch in the between-rounds buy
    // window; deathmatch / team deathmatch allow it at any time.
    if (currentGameMode == BOMB_DEFUSAL) {
        return roundActive && buyTimeLeft_ > 0.0f && !buyWindowClosed_;
    }
    return true;
}

void Game::openClassSelectForSwitch() {
    if (!canChangeRoleNow()) return;
    // Keep the team's existing picks; only the local class is re-opened.
    roleBeforeSwitch_ = localRole_;
    localRole_ = roles::NONE;
    classSelectSwitch_ = true;
    classSelectLocked_ = false;
    // Bots/humans already hold their roles: do not refill behind the board.
    classSelectBotsFilled_ = true;
    classSelectTimer_ = kClassSelectSeconds;
    bool taken[roles::COUNT] = {};
    for (const auto& entry : remoteRoles_) {
        if (roles::valid(entry.second)) taken[entry.second] = true;
    }
    classSelectIndex_ = roles::valid(roleBeforeSwitch_)
                            ? static_cast<int>(roleBeforeSwitch_)
                            : firstFreeRoleFor(taken, gameSettings_.disabledRoles);
    if (classSelectIndex_ == roles::NONE) classSelectIndex_ = roles::RADIO_OPERATOR;
    gameState = CLASS_SELECT;
    inp.resetNavKeys();
    menuJustEntered = true;
    playUiSound("ui_select");
}

void Game::closeClassSelect() {
    if (gameState != CLASS_SELECT) return;
    if (localRole_ == roles::NONE) {
        if (classSelectSwitch_ && roles::valid(roleBeforeSwitch_) &&
            !teamRoleTaken(playerTeam, roleBeforeSwitch_)) {
            // Cancelled board: keep the class the player already had.
            localRole_ = roleBeforeSwitch_;
        } else {
            // Timer ran out without a pick: take the first free class so the
            // round can start with a valid, unique role.
            bool taken[roles::COUNT] = {};
            for (const auto& entry : remoteRoles_) {
                if (roles::valid(entry.second)) taken[entry.second] = true;
            }
            const int pick = firstFreeRoleFor(taken, gameSettings_.disabledRoles);
            if (pick != roles::NONE) localRole_ = static_cast<roles::Role>(pick);
        }
    }
    if (classSelectSwitch_) applyRoleSwitchLoadout();
    else                    applyRoleLoadout();
    classSelectSwitch_ = false;
    roleBeforeSwitch_ = roles::NONE;
    gameState = PLAYING;
    inp.resetNavKeys();
    menuJustEntered = true;
    capturePlayCursor(true);
}

void Game::updateClassSelect(float deltaTime) {
    if (gameState != CLASS_SELECT) return;

    if (!classSelectLocked_) {
        classSelectTimer_ -= deltaTime;
        if (classSelectTimer_ <= 0.0f) {
            // A mid-match switch board is optional: timing out keeps the
            // class the player already had.
            if (classSelectSwitch_) {
                closeClassSelect();
                return;
            }
            // Auto-lock the highlighted card, else the first free role.
            if (!pickLocalRole(static_cast<roles::Role>(classSelectIndex_))) {
                bool taken[roles::COUNT] = {};
                for (const auto& entry : remoteRoles_) {
                    if (roles::valid(entry.second)) taken[entry.second] = true;
                }
                const int pick = firstFreeRoleFor(taken, gameSettings_.disabledRoles);
                if (pick != roles::NONE) {
                    pickLocalRole(static_cast<roles::Role>(pick));
                } else {
                    // Every class is already taken (an over-full custom team):
                    // close anyway so the round can never hang on the board.
                    classSelectLocked_ = true;
                    classSelectTimer_ = 0.5f;
                }
            }
        }
        return;
    }

    classSelectTimer_ -= deltaTime;
    if (classSelectTimer_ <= 0.0f) closeClassSelect();
}

bool Game::localTeamHumansLocked() const {
    return localRole_ != roles::NONE;
}

bool Game::teamRoleTaken(int team, int role, uint32_t ignoreId) const {
    if (!roles::valid(role)) return true;
    // Free-for-all deathmatch has no teams: every class is open to everyone.
    if (currentGameMode != TEAM_VS_TEAM && currentGameMode != BOMB_DEFUSAL)
        return false;
    if ((playerTeam & 1) == (team & 1) && localRole_ == role && ignoreId != 0u)
        return true;
    for (const RemotePlayer& remote : remotePlayers) {
        if (!remote.active || (remote.team & 1) != (team & 1)) continue;
        if (remote.id == ignoreId) continue;
        auto it = remoteRoles_.find(remote.id);
        if (it != remoteRoles_.end() && it->second == role) return true;
    }
    if (localBots_) {
        for (const LocalBotHost::View& view : localBots_->views()) {
            if ((view.team & 1) != (team & 1) || view.id == ignoreId) continue;
            auto it = remoteRoles_.find(view.id);
            if (it != remoteRoles_.end() && it->second == role) return true;
        }
    }
    // A role held by the local player is also taken from the local team's
    // perspective even if the caller passed a remote actor id.
    if ((playerTeam & 1) == (team & 1) && localRole_ == role && ignoreId == 0u)
        return true;
    return false;
}

bool Game::pickLocalRole(roles::Role role) {
    if (!roleSelectionEnabled() || !roles::valid(role)) return false;
    if (!roleAllowed(role)) return false;
    if (gameState != CLASS_SELECT) return false;
    if (teamRoleTaken(playerTeam, role)) {
        playDryFire();
        return false;
    }
    localRole_ = role;
    classSelectIndex_ = role;
    classSelectLocked_ = true;
    if (networkClient && networkClient->isConnected()) {
        networkClient->sendRolePick(static_cast<uint8_t>(role));
    }
    if (!classSelectBotsFilled_) {
        fillBotRoles();
        classSelectBotsFilled_ = true;
    }
    classSelectTimer_ = kClassSelectLockGrace;
    playUiSound("ui_select");
    return true;
}

void Game::fillBotRoles() {
    bool taken[2][roles::COUNT] = {};
    if (roles::valid(localRole_)) taken[playerTeam & 1][localRole_] = true;
    for (const auto& entry : remoteRoles_) {
        if (roles::valid(entry.second)) taken[entry.second & 1][entry.second] = true;
    }

    struct Candidate {
        uint32_t id;
        int team;
    };
    std::vector<Candidate> candidates;
    auto consider = [&](uint32_t id, int team) {
        team &= 1;
        auto it = remoteRoles_.find(id);
        if (it != remoteRoles_.end() && roles::valid(it->second)) return;
        for (const Candidate& c : candidates) {
            if (c.id == id) return;
        }
        candidates.push_back({id, team});
    };

    if (localBots_) {
        for (const LocalBotHost::View& view : localBots_->views()) {
            consider(view.id, view.team);
        }
    }
    for (const RemotePlayer& remote : remotePlayers) {
        if (remote.active) consider(remote.id, remote.team);
    }

    // Deterministic order: team, then player id. Bots and unresponsive humans
    // all get the first free class on their own team.
    std::sort(candidates.begin(), candidates.end(),
              [](const Candidate& a, const Candidate& b) {
                  if (a.team != b.team) return a.team < b.team;
                  return a.id < b.id;
              });

    for (const Candidate& c : candidates) {
        const int pick = firstFreeRoleFor(taken[c.team], gameSettings_.disabledRoles);
        if (pick == roles::NONE) break;
        remoteRoles_[c.id] = static_cast<roles::Role>(pick);
        taken[c.team][pick] = true;
    }
}

void Game::applyRemoteRolePick(uint32_t playerId, int role) {
    if (!roles::valid(role)) return;
    // The server echoes every pick back, including ours. Keep our own class in
    // localRole_ (not remoteRoles_), otherwise a later switch would see the
    // old class as already taken by a teammate.
    if (networkClient && playerId == networkClient->getClientId()) return;
    remoteRoles_[playerId] = static_cast<roles::Role>(role);
}

int Game::roleGrenadeTypeLimit() const {
    if (!roleSelectionEnabled() || !roles::valid(localRole_))
        return economy::kMaxGrenadeTypes;
    return roles::grenadeTypeLimit(localRole_);
}

float Game::roleMovementScale() const {
    if (!roleSelectionEnabled() || !roles::valid(localRole_)) return 1.0f;
    float scale = roles::def(localRole_).movementScale;
    // Assaulter BREACH RUSH is a short mobility burst.
    if (localRole_ == roles::ASSAULTER && abilityBuffTime_ > 0.0f) {
        scale *= 1.45f;
    }
    return scale;
}

float Game::roleTracerRevealScale() const {
    if (!roleSelectionEnabled() || !roles::valid(localRole_)) return 1.0f;
    return roles::def(localRole_).tracerRevealScale;
}

void Game::applyRoleLoadout() {
    if (!roleSelectionEnabled() || !roles::valid(localRole_)) return;
    const roles::Def& d = roles::def(localRole_);

    // A different class starts with a fresh class-shop inventory; staying on
    // the same class keeps purchased items across rounds.
    if (roleItemsRole_ != static_cast<int>(localRole_)) {
        roleItems_ = 0;
        roleItemsRole_ = static_cast<int>(localRole_);
    }

    // Health: max health bonus and a full bar at the start of the round.
    playerMaxHealth = 100.0f + static_cast<float>(d.maxHealthBonus);
    if (!isDead) playerHealth = playerMaxHealth;

    // Armour: never removes armour the player already owns.
    armor_ = std::max(armor_, d.armorBonus);

    // Economy: the role's per-round stipend.
    if (isEconomyMode() && d.moneyBonus > 0) {
        money_ = std::min(economy::kMaxMoney, money_ + d.moneyBonus);
    }

    // Free gear. `free` bypasses the price and the buy window, but mode
    // restrictions still apply (a sniper stays locked where it is not sold).
    if (d.freeItem != economy::ITEM_NONE) {
        applyBuyItem(static_cast<economy::Item>(d.freeItem), true);
    }

    // Default ammunition for the role (e.g. MARKSMAN's AP rounds).
    if (d.defaultAmmo >= 0) {
        const ammo::Type type = static_cast<ammo::Type>(d.defaultAmmo);
        const WeaponType guns[] = {PISTOL, PRO_PISTOL, PUMP_SHOTGUN, SNIPER,
                                   RPG, GATLING_GUN, GRENADE_LAUNCHER};
        for (WeaponType weapon : guns) {
            if (weaponOwned(weapon)) setWeaponAmmo(weapon, type);
        }
    }

    // Class weapon passives (Assaulter extended mags / extra reserve,
    // Marksman faster reload). A fresh role loadout refills the larger mags.
    applyRolePassiveWeapons(true);
}

void Game::applyRoleSwitchLoadout() {
    if (!roleSelectionEnabled() || !roles::valid(localRole_)) return;
    const roles::Def& d = roles::def(localRole_);

    if (roleItemsRole_ != static_cast<int>(localRole_)) {
        roleItems_ = 0;
        roleItemsRole_ = static_cast<int>(localRole_);
    }

    // Health limits follow the new class, but the switch never heals or grants
    // armour/money/gear: only the round start (applyRoleLoadout) hands those
    // out, so flipping classes mid-round cannot be farmed.
    playerMaxHealth = 100.0f + static_cast<float>(d.maxHealthBonus);
    if (!isDead) playerHealth = std::min(playerHealth, playerMaxHealth);

    // The class's standard ammunition is part of its identity, not a grant:
    // owed guns are simply reloaded with that round type.
    if (d.defaultAmmo >= 0) {
        const ammo::Type type = static_cast<ammo::Type>(d.defaultAmmo);
        const WeaponType guns[] = {PISTOL, PRO_PISTOL, PUMP_SHOTGUN, SNIPER,
                                   RPG, GATLING_GUN, GRENADE_LAUNCHER};
        for (WeaponType weapon : guns) {
            if (weaponOwned(weapon)) setWeaponAmmo(weapon, type);
        }
    }
    applyRolePassiveWeapons(false);
}

void Game::classSelectCardRect(int role, float& x, float& y, float& w,
                               float& h) const {
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);
    const int index = role - roles::RADIO_OPERATOR;
    const int columns = 4;
    const int rows = 3;
    const float margin = 36.0f;
    const float gapX = 12.0f;
    const float gapY = 10.0f;
    const float gridTop = b.top + 118.0f;
    const float gridBottom = b.bottom - 54.0f;
    w = (b.width() - 2.0f * margin - (columns - 1) * gapX) / columns;
    h = ((gridBottom - gridTop) - (rows - 1) * gapY) / rows;
    const int col = index % columns;
    const int row = index / columns;
    x = b.left + margin + static_cast<float>(col) * (w + gapX);
    y = gridTop + static_cast<float>(row) * (h + gapY);
}

void Game::renderClassSelect() {
    if (!window) return;
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);

    renderer.beginUiBlendGroup();
    auto quadAlpha = [&](float cx, float cy, float w, float h,
                         const glm::vec3& color, float alpha) {
        renderer.submitQuad(glm::vec2(cx, cy), glm::vec2(w, h), color, alpha);
    };
    auto centered = [&](const std::string& text, float centreX, float y,
                        float maxWidth, float scale, const glm::vec3& color) {
        float s = scale;
        const float needed = renderer.getTextWidth(text, s);
        if (needed > maxWidth && needed > 0.0f) s *= maxWidth / needed;
        renderer.drawTextColored(text, centreX - renderer.getTextWidth(text, s) * 0.5f,
                                 y, s, color);
    };
    // Split a card description on spaces so it can be drawn over several
    // lines instead of shrinking into an unreadable single line.
    auto wrapText = [&](const std::string& text, float maxWidth, float scale) {
        std::vector<std::string> lines;
        std::string line;
        size_t pos = 0;
        while (pos < text.size()) {
            while (pos < text.size() && text[pos] == ' ') ++pos;
            size_t end = pos;
            while (end < text.size() && text[end] != ' ') ++end;
            if (end <= pos) break;
            const std::string word = text.substr(pos, end - pos);
            const std::string candidate = line.empty() ? word : line + " " + word;
            if (!line.empty() &&
                renderer.getTextWidth(candidate, scale) > maxWidth) {
                lines.push_back(line);
                line = word;
            } else {
                line = candidate;
            }
            pos = end;
        }
        if (!line.empty()) lines.push_back(line);
        return lines;
    };

    const glm::vec3 kBg(0.035f, 0.045f, 0.060f);
    const glm::vec3 kCard(0.10f, 0.13f, 0.17f);
    const glm::vec3 kCardSel(0.32f, 0.25f, 0.06f);
    const glm::vec3 kCardMine(0.10f, 0.26f, 0.16f);
    const glm::vec3 kCardTaken(0.10f, 0.09f, 0.10f);
    const glm::vec3 kGold(1.0f, 0.82f, 0.30f);
    const glm::vec3 kGreen(0.35f, 0.90f, 0.42f);
    const glm::vec3 kRed(0.95f, 0.38f, 0.32f);
    const glm::vec3 kMuted(0.62f, 0.66f, 0.72f);

    quadAlpha(b.centerX(), b.centerY(), b.width(), b.height(), kBg, 0.62f);

    const std::string teamName =
        currentGameMode == DEATHMATCH
            ? std::string("DEATHMATCH")
            : ((playerTeam & 1) == 0 ? "TEAM A (RED)" : "TEAM B (BLUE)");
    renderer.drawTextColored(teamName, b.left + 36.0f, b.top + 58.0f, 0.40f, kMuted);

    const bool locked = localRole_ != roles::NONE;
    const float seconds = std::max(0.0f, classSelectTimer_);
    char timerBuf[64];
    if (locked) {
        std::snprintf(timerBuf, sizeof(timerBuf), "LOCKED: %s",
                      roles::name(localRole_));
    } else {
        std::snprintf(timerBuf, sizeof(timerBuf), "LOCK IN: %dS",
                      static_cast<int>(seconds + 0.999f));
    }
    const glm::vec3 timerColor = locked ? kGreen
                                        : (seconds <= 5.0f ? kRed : kGold);
    const std::string timerText(timerBuf);
    const float timerScale = 0.62f;
    const float timerWidth = renderer.getTextWidth(timerText, timerScale);
    renderer.drawTextColored(timerText, b.right - 36.0f - timerWidth,
                             b.top + 34.0f, timerScale, timerColor);

    // Keep the heading clear of the countdown on narrow windows: shrink it
    // into the space left of the timer instead of letting the two overlap.
    const std::string titleText("SELECT YOUR CLASS");
    const float titleNeeded = renderer.getTextWidth(titleText, 0.78f);
    const float titleMax = std::max(120.0f,
        b.width() - 72.0f - timerWidth - 24.0f);
    const float titleScale = titleNeeded > titleMax && titleNeeded > 0.0f
                                 ? 0.78f * titleMax / titleNeeded
                                 : 0.78f;
    renderer.drawTextColored(titleText, b.left + 36.0f, b.top + 22.0f,
                             titleScale, kGold);

    for (int role = roles::RADIO_OPERATOR; role < roles::COUNT; ++role) {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        classSelectCardRect(role, x, y, w, h);

        const bool mine = localRole_ == role;
        const bool taken = teamRoleTaken(playerTeam, role);
        const bool disabled = !roleAllowed(role);
        const bool selected = role == classSelectIndex_;
        glm::vec3 fill = kCard;
        if (disabled) fill = kCardTaken;
        if (taken && !mine) fill = kCardTaken;
        if (mine) fill = kCardMine;
        if (selected) fill = mine ? kCardMine : kCardSel;

        quadAlpha(x + w * 0.5f, y + h * 0.5f, w, h, fill,
                  selected ? 0.98f : 0.88f);
        if (selected) {
            // Selection bar down the left edge.
            quadAlpha(x + 3.0f, y + h * 0.5f, 5.0f, h - 10.0f, kGold, 1.0f);
        }

        const roles::Def& d = roles::def(static_cast<roles::Role>(role));
        const glm::vec3 titleColor = mine ? kGreen
                                    : (taken || disabled ? kMuted : glm::vec3(1.0f));
        centered(d.name, x + w * 0.5f, y + 12.0f, w - 16.0f,
                 selected ? 0.48f : 0.42f, titleColor);

        // Tagline and the actual passive. Both are wrapped on word
        // boundaries: the card has enough vertical room for a few short
        // lines, which is far easier to read than one shrunken line.
        const float contentWidth = w - 20.0f;
        const float bottomLimit = y + h - 30.0f;
        float textY = y + 32.0f;

        const std::vector<std::string> tagLines =
            wrapText(d.tagline, contentWidth, 0.27f);
        for (const std::string& line : tagLines) {
            if (textY > bottomLimit - 8.0f) break;
            centered(line, x + w * 0.5f, textY, contentWidth, 0.27f,
                     glm::vec3(0.72f, 0.78f, 0.86f));
            textY += 12.0f;
        }
        textY += 4.0f;

        const glm::vec3 bodyColor =
            taken && !mine ? kMuted : glm::vec3(0.82f);
        float passScale = 0.24f;
        float passStep = 11.5f;
        std::vector<std::string> passLines =
            wrapText(d.passive, contentWidth, passScale);
        // Long descriptions shrink a little rather than spilling past the
        // status caption at the bottom of the card.
        while (textY + static_cast<float>(passLines.size()) * passStep >
                   bottomLimit && passScale > 0.16f) {
            passScale *= 0.92f;
            passStep *= 0.92f;
            passLines = wrapText(d.passive, contentWidth, passScale);
        }
        for (const std::string& line : passLines) {
            if (textY > bottomLimit) break;
            centered(line, x + w * 0.5f, textY, contentWidth, passScale,
                     bodyColor);
            textY += passStep;
        }

        if (mine) {
            centered("YOUR CLASS", x + w * 0.5f, y + h - 15.0f, w - 16.0f, 0.22f,
                     kGreen);
        } else if (disabled) {
            centered("DISABLED", x + w * 0.5f, y + h - 15.0f, w - 16.0f, 0.22f, kRed);
        } else if (taken) {
            centered("TAKEN", x + w * 0.5f, y + h - 15.0f, w - 16.0f, 0.22f, kMuted);
        }
    }

    centered(classSelectSwitch_
                 ? "ARROWS / MOUSE  SELECT      ENTER / LMB  SWITCH      ESC  KEEP CURRENT"
                 : "ARROWS / MOUSE  SELECT      ENTER / LMB  LOCK IN      ESC  AUTO-PICK",
             b.centerX(), b.bottom - 30.0f, b.width() - 48.0f, 0.34f,
             glm::vec3(1.0f));
    renderer.endUiBlendGroup();
}

int Game::debugTeamMemberCountForTest(int team) const {
    std::vector<uint32_t> ids;
    auto add = [&ids](uint32_t id) {
        for (uint32_t known : ids) if (known == id) return;
        ids.push_back(id);
    };
    if ((playerTeam & 1) == (team & 1)) add(0u);
    for (const RemotePlayer& remote : remotePlayers) {
        if (remote.active && (remote.team & 1) == (team & 1)) add(remote.id);
    }
    if (localBots_) {
        for (const LocalBotHost::View& view : localBots_->views()) {
            if ((view.team & 1) == (team & 1)) add(view.id);
        }
    }
    return static_cast<int>(ids.size());
}

int Game::debugTeamAssignedRolesForTest(int team) const {
    int count = 0;
    if ((playerTeam & 1) == (team & 1) && roles::valid(localRole_)) ++count;
    std::vector<uint32_t> ids;
    auto add = [&](uint32_t id) {
        if (id == 0u) return;
        for (uint32_t known : ids) if (known == id) return;
        ids.push_back(id);
    };
    for (const RemotePlayer& remote : remotePlayers) {
        if (remote.active && (remote.team & 1) == (team & 1)) add(remote.id);
    }
    if (localBots_) {
        for (const LocalBotHost::View& view : localBots_->views()) {
            if ((view.team & 1) == (team & 1)) add(view.id);
        }
    }
    for (uint32_t id : ids) {
        auto it = remoteRoles_.find(id);
        if (it != remoteRoles_.end() && roles::valid(it->second)) ++count;
    }
    return count;
}

bool Game::debugTeamRolesUniqueForTest(int team) const {
    bool seen[roles::COUNT] = {};
    auto take = [&seen](int role) {
        if (!roles::valid(role)) return true;
        if (seen[role]) return false;
        seen[role] = true;
        return true;
    };
    if ((playerTeam & 1) == (team & 1) && !take(localRole_)) return false;
    std::vector<uint32_t> ids;
    auto add = [&](uint32_t id) {
        for (uint32_t known : ids) if (known == id) return;
        ids.push_back(id);
    };
    for (const RemotePlayer& remote : remotePlayers) {
        if (remote.active && (remote.team & 1) == (team & 1)) add(remote.id);
    }
    if (localBots_) {
        for (const LocalBotHost::View& view : localBots_->views()) {
            if ((view.team & 1) == (team & 1)) add(view.id);
        }
    }
    for (uint32_t id : ids) {
        auto it = remoteRoles_.find(id);
        if (it == remoteRoles_.end()) continue;
        if (!take(it->second)) return false;
    }
    return true;
}

void Game::processClassSelectInput(float deltaTime) {
    (void)deltaTime;
    if (!window) return;
    if (menuJustEntered) {
        menuJustEntered = false;
        return;
    }
    if (classSelectLocked_) return;   // waiting for the grace timer

    auto move = [&](int delta) {
        int role = classSelectIndex_;
        for (int step = 0; step < roles::COUNT; ++step) {
            role += delta;
            if (role <= roles::NONE) role = roles::COUNT - 1;
            if (role >= roles::COUNT) role = roles::RADIO_OPERATOR;
            if (!teamRoleTaken(playerTeam, role) && roleAllowed(role)) {
                classSelectIndex_ = role;
                playUiSound("ui_hover");
                return;
            }
        }
    };

    if (menuKeyPressed(GLFW_KEY_LEFT, window))  move(-1);
    if (menuKeyPressed(GLFW_KEY_RIGHT, window)) move(1);
    if (menuKeyPressed(GLFW_KEY_UP, window))    move(-4);
    if (menuKeyPressed(GLFW_KEY_DOWN, window))  move(4);

    // Mouse hover moves the highlight; a click locks the card in.
    int hovered = -1;
    for (int role = roles::RADIO_OPERATOR; role < roles::COUNT; ++role) {
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
        classSelectCardRect(role, x, y, w, h);
        if (mouseGUIPosX >= x && mouseGUIPosX <= x + w &&
            mouseGUIPosY >= y && mouseGUIPosY <= y + h) {
            hovered = role;
            break;
        }
    }
    if (hovered >= 0 && roleAllowed(hovered)) classSelectIndex_ = hovered;

    const bool enter = menuKeyPressed(GLFW_KEY_ENTER, window) ||
                       menuKeyPressed(GLFW_KEY_KP_ENTER, window);
    if ((enter || (mouseClicked && hovered >= 0))) {
        if (!pickLocalRole(static_cast<roles::Role>(classSelectIndex_)) &&
            mouseClicked && hovered >= 0) {
            playDryFire();
        }
        return;
    }

    // ESC leaves the screen. A mid-match switch keeps the current class; the
    // pre-round board auto-picks a free class so the round can never block.
    if (menuKeyPressed(GLFW_KEY_ESCAPE, window)) {
        if (classSelectSwitch_) {
            closeClassSelect();
            return;
        }
        if (!pickLocalRole(static_cast<roles::Role>(classSelectIndex_))) {
            // Fall back to any free class so the round is never blocked.
            for (int role = roles::RADIO_OPERATOR; role < roles::COUNT; ++role) {
                if (!teamRoleTaken(playerTeam, role) && roleAllowed(role)) {
                    pickLocalRole(static_cast<roles::Role>(role));
                    break;
                }
            }
        }
    }
}
