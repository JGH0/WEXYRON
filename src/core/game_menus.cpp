/**
 * @file game_menus.cpp
 * @brief Menu screens: main menu, settings, controls, map selection
 *
 * Every screen is built with the menu framework (ui/menu.hpp + ui/menu_pages.hpp):
 * a screen is a menu::Page (title + rows) shown in a menu::MenuView, and the
 * framework handles drawing, selection, scrolling, mouse handling and key
 * capture. This file only describes the screens and wires their rows to game
 * actions.
 *
 *   openMainMenu()    – (re)build the main menu for the current game state
 *   openSettings()    – settings overview; one sub-page per group, controls
 *                       (rebinding) and frame generation (inside VIDEO)
 *   openMapSelection()– map list + game mode
 *   menu()            – draw the active menu
 *   processMenuInput() (game_input.cpp) – route input to the active menu
 *
 * The connect-to-server screen lives in game_server_menu.cpp, the settings
 * file and value model in core/settings.cpp.
 */

#define GLFW_INCLUDE_NONE
#include "game.hpp"
#include "brand.hpp"
#include "discord_presence.hpp"
#include "engine/graphics_capabilities.hpp"
#include "../ui/ui_helpers.hpp"
#include <iostream>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <set>

namespace {
/// "0", "1", ... "max" for bot-count cycle rows.
std::vector<std::string> buildCountOptions(int max) {
    if (max < 0) max = 0;
    std::vector<std::string> options;
    options.reserve(static_cast<size_t>(max + 1));
    for (int i = 0; i <= max; ++i) options.push_back(std::to_string(i));
    return options;
}

/// "10%" ... "max%" in 10% steps (used by the bot-strength rows).
std::vector<std::string> buildAccuracyOptions(int max) {
    if (max < 10) max = 10;
    std::vector<std::string> options;
    for (int value = 10; value <= max; value += 10) {
        options.push_back(std::to_string(value) + "%");
    }
    if (options.empty()) options.push_back("10%");
    return options;
}

/// One-line flavour / purpose text shown in the Undead supply-shop detail card.
const char* undeadShopItemDescription(economy::Item item) {
    switch (item) {
        case economy::ITEM_KEVLAR:              return "FULL BODY ARMOUR - ABSORBS PART OF EVERY HIT";
        case economy::ITEM_DEFUSE_KIT:          return "FIELD TOOLKIT - USEFUL WHEN THINGS GET LOUD";
        case economy::ITEM_PRIMARY_SHOTGUN:     return "CLOSE-RANGE STOPPING POWER - 8 SHELLS";
        case economy::ITEM_PRIMARY_SNIPER:      return "LONG-RANGE PRECISION RIFLE - 5 ROUNDS";
        case economy::ITEM_PRIMARY_RPG:         return "ROCKET LAUNCHER - SPLASH DAMAGE VS HORDES";
        case economy::ITEM_PRIMARY_GATLING:     return "RAPID-FIRE MINIGUN - SPIN UP THE BARREL";
        case economy::ITEM_PRIMARY_FLAMETHROWER:return "FUEL JET - BURNS GROUPS AND LEAVES FIRE POOLS";
        case economy::ITEM_PRIMARY_GRENADE_LAUNCHER:return "GRENADE LAUNCHER - TIME-FUSED RICOCHET GRENADES";
        case economy::ITEM_HE_GRENADE:          return "HIGH-EXPLOSIVE - CLEARS A CROWD IN ONE BLAST";
        case economy::ITEM_FLASHBANG:           return "DISORIENTS AND EXPOSES NEARBY UNDEAD";
        case economy::ITEM_GRENADE_AP_MINE:     return "PROXIMITY MINE - GUARDS A CORRIDOR WHILE YOU LOOT";
        case economy::ITEM_SMOKE_GRENADE:       return "SMOKE SCREEN - BREAKS LINE OF SIGHT";
        case economy::ITEM_SIDEARM_PRO_PISTOL:  return "SEMI-AUTO SIDEARM - ONE SHOT PER CLICK";
        case economy::ITEM_MELEE_AXE:           return "HEAVY SWING - SLOW BUT DEVASTATING";
        case economy::ITEM_MELEE_MACE:          return "BLUNT FORCE - STAGGERS TOUGH TARGETS";
        case economy::ITEM_MELEE_LUNGE:         return "ONE-USE SHAPED CHARGE ON A STICK";
        case economy::ITEM_MELEE_SHIELD:        return "RIOT SHIELD - FRONT COVER, KICK AND UPGRADES";
        case economy::ITEM_AMMO_AP:             return "ARMOUR-PIERCING ROUNDS - PUNCH THROUGH PLATING";
        case economy::ITEM_AMMO_JHP:            return "HOLLOW-POINT - DEVASTATING AGAINST UNARMOURED FLESH";
        case economy::ITEM_AMMO_APHE:           return "ARMOUR-PIERCING HIGH-EXPLOSIVE - PREMIUM ROUND";
        case economy::ITEM_AMMO_HE:             return "HIGH-EXPLOSIVE WARHEAD - DEFAULT RPG LOAD";
        case economy::ITEM_AMMO_HEAT:           return "SHAPED-CHARGE WARHEAD - STRONG VS ARMOUR";
        case economy::ITEM_AMMO_TANDEM:         return "TANDEM WARHEAD - BEST ARMOUR PENETRATION";
        case economy::ITEM_AMMO_SHRAPNEL:       return "FRAGMENTATION CONE ON BODY / COVER IMPACT";
        case economy::ITEM_AMMO_FRANGIBLE:      return "SHATTERS ON ARMOUR - ANTI-PERSONNEL";
        case economy::ITEM_AMMO_RUBBER:         return "NON-LETHAL - HEAVY STAGGER AND SUPPRESSION";
        case economy::ITEM_AMMO_APCR:           return "TUNGSTEN CORE - VERY HIGH ARMOUR PENETRATION";
        case economy::ITEM_AMMO_SABOT:          return "HIGH-VELOCITY FLECHETTE - ARMOUR FOCUSED";
        case economy::ITEM_AMMO_SUBSONIC:       return "QUIETER ROUND - LOWER VELOCITY AND RANGE";
        case economy::ITEM_AMMO_INCENDIARY:     return "BURNING DOT ROUND - TRACER REVEALS SHOOTER";
        case economy::ITEM_AMMO_FMJ:            return "BALANCED BASELINE AMMUNITION";
        case economy::ITEM_AMMO_GL_STANDARD:    return "STANDARD GRENADE - TIME-FUSED HIGH EXPLOSIVE";
        case economy::ITEM_AMMO_GL_EMP:         return "EMP GRENADE - DISABLES AND STUNS IN A PULSE";
        case economy::ITEM_AMMO_GL_IMPACT:      return "IMPACT GRENADE - DETONATES ON CONTACT";
        case economy::ITEM_AMMO_GL_SMOKE:       return "SMOKE GRENADE - DEPLOYS A VISION-BLOCKING CLOUD";
        case economy::ITEM_AMMO_GL_GAS:         return "GAS GRENADE - RELEASES A LINGERING TOXIC CLOUD";
        default:                                 return "";
    }
}

/// Short label of one role-shop tile.
const char* roleShopItemLabel(economy::Item item) {
    switch (item) {
        case economy::ITEM_ROLE_STRONG_AIRSTRIKE: return "HEAVY AIRSTRIKE";
        case economy::ITEM_ROLE_THERMAL_SCOPE:    return "THERMAL SCOPE";
        case economy::ITEM_ROLE_DRUM_MAGS:        return "DRUM MAGS";
        case economy::ITEM_ROLE_JUGGERNAUT_ARMOR: return "HEAVY ARMOR";
        case economy::ITEM_ROLE_MOUNTED_50CAL:    return "MOUNTED 50CAL";
        case economy::ITEM_ROLE_MEDKIT_UPGRADE:   return "MEDKIT MK2";
        case economy::ITEM_ROLE_REVIVE_STIM:      return "REVIVE STIM";
        case economy::ITEM_ROLE_TARGET_DESIGNATOR:return "TARGET DESIGNATOR";
        case economy::ITEM_ROLE_BREACH_CHARGES:   return "EXTRA CHARGES";
        case economy::ITEM_ROLE_SHAPED_CHARGE:    return "SHAPED CHARGE";
        case economy::ITEM_ROLE_KAMIKAZE_DRONE:   return "KAMIKAZE DRONE";
        case economy::ITEM_ROLE_EMP_DRONE:        return "EMP DRONE";
        case economy::ITEM_ROLE_GRENADE_LAUNCHER: return "GRENADE LAUNCHER";
        case economy::ITEM_ROLE_EXTRA_TRAPS:      return "EXTRA TRAPS";
        case economy::ITEM_ROLE_DECOY:            return "DECOY";
        case economy::ITEM_ROLE_APHE_ROUNDS:      return "APHE ROUNDS";
        default:                                  return "CLASS ITEM";
    }
}

std::string undeadDropPayloadLabel(int payload, int item, int upgrade,
                                   int weapon) {
    if (payload == 0) {   // PAYLOAD_ITEM
        const int weaponId = weapon_defs::itemWeaponId(item);
        if (weaponId >= 0) return std::string(weapon_defs::def(weaponId).name);
        if (item == economy::ITEM_KEVLAR) return "KEVLAR VEST";
        if (item == economy::ITEM_DEFUSE_KIT) return "DEFUSE KIT";
        return "SUPPLY ITEM";
    }
    if (payload == 1) {   // PAYLOAD_UPGRADE
        return std::string(weapon_defs::upgradeName(
                   static_cast<uint16_t>(upgrade))) + " / " +
               weapon_defs::def(weapon).name;
    }
    // PAYLOAD_AMMO
    return ammo::name(static_cast<ammo::Type>(
               std::max(0, weapon_defs::itemAmmoType(item)))) +
           std::string(" / ") + weapon_defs::def(weapon).name;
}

std::string lobbyPlayerLabel(const LobbyPlayerView& player) {
    return player.name + (player.ready ? "  READY" : "  WAITING");
}

/// Append the two-column team roster (Team A on the left, Team B on the
/// right). Human players come from the server lobby so every client sees the
/// same names and ready flags; bots fill the remaining slots of each side.
void appendTeamRoster(menu::Page& page, const LobbyView* lobby,
                      const std::string& localName, uint32_t selfId,
                      bool localReady, bool showReady, int playerTeam,
                      int botsTeamA, int botsTeamB) {
    std::vector<std::string> teamA;
    std::vector<std::string> teamB;

    bool localListed = false;
    if (lobby) {
        for (const LobbyPlayerView& player : lobby->players) {
            if (player.id == selfId) localListed = true;
            (player.team == 0 ? teamA : teamB).push_back(lobbyPlayerLabel(player));
        }
    }
    if (!localListed) {
        const std::string label = localName +
            (showReady ? (localReady ? "  READY" : "  WAITING") : std::string());
        if (playerTeam == 0) teamA.insert(teamA.begin(), label);
        else                 teamB.insert(teamB.begin(), label);
    }

    for (int i = 0; i < botsTeamA; ++i) {
        teamA.push_back("BOT " + std::to_string(i + 1));
    }
    for (int i = 0; i < botsTeamB; ++i) {
        teamB.push_back("BOT " + std::to_string(i + 1));
    }

    page.add(menu::separator("TEAMS"));
    page.add(menu::info("TEAM A", "TEAM B"));
    const size_t rows = std::max(teamA.size(), teamB.size());
    for (size_t slot = 0; slot < rows; ++slot) {
        page.add(menu::info(slot < teamA.size() ? teamA[slot] : std::string(),
                            slot < teamB.size() ? teamB[slot] : std::string()));
    }
}

/// Deathmatch has no sides: show every human in the setup in one list.
void appendLobbyPlayers(menu::Page& page, const LobbyView* lobby,
                        const std::string& localName, uint32_t selfId,
                        bool localReady, bool showReady) {
    page.add(menu::separator("PLAYERS"));
    bool localListed = false;
    if (lobby) {
        for (const LobbyPlayerView& player : lobby->players) {
            if (player.id == selfId) localListed = true;
            page.add(menu::info(player.name, player.ready ? "READY" : "WAITING"));
        }
    }
    if (!localListed) {
        page.add(menu::info(localName,
                            showReady ? (localReady ? "READY" : "WAITING")
                                      : std::string()));
    }
}
} // namespace

// ---------------------------------------------------------------------------
// View management
// ---------------------------------------------------------------------------

void Game::openMenuView(menu::MenuView& view, menu::Page page) {
    view.theme = menu::Theme();
    view.legend = {{"UP/DOWN", "SELECT"}, {"ENTER", "CONFIRM"}, {"ESC", "BACK"}};
    view.onClose = nullptr;
    // Drop hit rects from the previous page: a click before the first draw of
    // the new page must not activate a row of the old one.
    view.hits.clear();
    view.hoverIndex = -1;
    menu::begin(view, std::move(page));
    menuJustEntered = true;   // ignore keys still held from the previous screen
}

menu::MenuView& Game::activeMenuView() {
    switch (gameState) {
        case SETTINGS:        return settingsMenu_;
        case MAP_SELECTION:   return mapMenu_;
        case SERVER_CONNECT:  return serverMenu_;
        case TEAM_SETUP:      return teamMenu_;
        case MENU:
        default:              return mainMenu_;
    }
}

const menu::MenuView& Game::activeMenuViewConst() const {
    switch (gameState) {
        case SETTINGS:        return settingsMenu_;
        case MAP_SELECTION:   return mapMenu_;
        case SERVER_CONNECT:  return serverMenu_;
        case TEAM_SETUP:      return teamMenu_;
        case MENU:
        default:              return mainMenu_;
    }
}

void Game::menu() {
    menu::draw(activeMenuView(), renderer, window);
}

// ---------------------------------------------------------------------------
// Main menu
// ---------------------------------------------------------------------------

void Game::openMainMenu() {
    inp.resetNavKeys();
    menuJustEntered = true;
    clearMapPreview();

    menu::Page page(brand::kShortName, brand::kTagline);
    if (isConnectedToServer()) {
        page.add(menu::info("CONNECTION", std::to_string(playerCount) + " PLAYERS ONLINE",
                            "Connected to a LAN server"));
    }

    // The menu can be opened before the first game starts (nothing to
    // resume) and from the game itself (the first row resumes it).
    const bool resumable = gameInProgress_;
    page.add(menu::action(resumable ? "RESUME GAME" : "PLAY GAME", [this]() {
        resumeGameFromMenu();
    }, resumable ? "Back to the match" : "Start a match on the selected map"));

    page.add(menu::action("NEW GAME", [this]() {
        openMapSelection();
        gameState = MAP_SELECTION;
    }, "Choose the game mode and map"));

    if (!isConnectedToServer()) {
        page.add(menu::action("MAP EDITOR", [this]() {
            enterEditor();
        }, "Build and save maps"));
    }

    page.add(menu::action("CONNECT TO SERVER", [this]() {
        openServerConnect();
        gameState = SERVER_CONNECT;
    }, "Play over the local network"));

    page.add(menu::action("SETTINGS", [this]() {
        openSettings();
        gameState = SETTINGS;
    }, "Video, audio, gameplay and controls"));

    page.add(menu::action("EXIT", [this]() {
        glfwSetWindowShouldClose(window, true);
    }, "Close the game"));
    page.rows.back().destructive = true;

    openMenuView(mainMenu_, std::move(page));
    mainMenu_.legend = {{"UP/DOWN", "SELECT"}, {"ENTER", "CONFIRM"}, {"ESC", "CLOSE"}};
    menuSelection = mainMenu_.stack.selection();
}

// ---------------------------------------------------------------------------
// Buy menu
// ---------------------------------------------------------------------------

bool Game::canOpenBuyMenu() const {
    if (!window || !gameInProgress_ || isDead || spectatorMode || matchOver_) return false;
    if (isPlanting || isDefusing) return false;   // finish the objective first
    if (!isEconomyMode()) return true;   // free loadout menu in every other mode
    // Economic mode: only while the round is live and the freeze + grace
    // window has not run out. Moving after the freeze closes it early.
    return roundActive && buyTimeLeft_ > 0.0f && !buyWindowClosed_;
}

void Game::openBuyMenu() {
    inp.resetNavKeys();
    inp.gameplayBuyPressed = bindingDown(keyBindings.buy);
    menuJustEntered = true;
    gameState = BUY_MENU;

    buildBuyMenuEntries();
    // Start on the first thing that can actually be bought.
    buySelection_ = 0;
    for (size_t i = 0; i < buyEntries_.size(); ++i) {
        if (buyEntries_[i].available) { buySelection_ = static_cast<int>(i); break; }
    }
    playUiSound("ui_select");
}

void Game::closeBuyMenu() {
    if (gameState != BUY_MENU) return;
    closeUpgradePanel();
    gameState = PLAYING;
    inp.resetNavKeys();
    // The B press that closed the menu is still physically held; do not let
    // the gameplay input see it as a fresh edge and reopen the menu.
    inp.gameplayBuyPressed = bindingDown(keyBindings.buy);
    menuJustEntered = true;
    capturePlayCursor(true);
}

void Game::buildBuyMenuEntries() {
    if (!window) return;
    const bool economic = isPaidMode();
    const bool buyOpen = canOpenBuyMenu();
    const bool undeadShop = isUndeadMode();
    const bool roleShop = roleSelectionEnabled() && roles::valid(localRole_) &&
                          !undeadShop;
    const int roleId = roleShop ? static_cast<int>(localRole_) : 0;
    buyEntries_.clear();

    auto pendingOrderFor = [&](economy::Item item) {
        if (!undeadShop) return false;
        for (const SupplyDrop& drop : supplyDrops) {
            if (!drop.active || drop.delivered) continue;
            if (drop.payload == SupplyDrop::PAYLOAD_ITEM && drop.item == item)
                return true;
        }
        return false;
    };

    auto add = [&](economy::Item item, const char* label, int column, int row,
                   bool owned) {
        BuyEntry entry;
        entry.item = item;
        entry.label = label;
        entry.owned = owned;
        entry.column = column;
        entry.row = row;
        const int cost = roles::priceFor(roleId, item);
        if (!economic) {
            entry.value = owned ? "EQUIPPED" : (cost > 0 ? "FREE" : "ALWAYS");
            entry.available = true;
        } else if (undeadShop && pendingOrderFor(item)) {
            entry.value = "INBOUND";
            entry.available = false;
        } else if (owned) {
            entry.value = "OWNED";
            entry.available = false;
        } else {
            entry.value = "$" + std::to_string(cost);
            entry.available = buyOpen && money_ >= cost;
        }
        if (roles::isRoleItem(item)) {
            if (!roleShop || !roles::isRoleShopItem(roleId, item)) {
                entry.value = "LOCKED";
                entry.available = false;
            }
        } else if (!weapon_defs::itemAllowedInMode(
                       static_cast<int>(item),
                       static_cast<int>(currentGameMode))) {
            entry.value = "LOCKED";
            entry.available = false;
        }
        buyEntries_.push_back(std::move(entry));
    };

    // Column 0: gear. Column 1: primary. Column 2: sidearm. Column 3: melee
    // (one at a time). Column 4: grenades. Column 5: ammunition.
    add(economy::ITEM_KEVLAR, "KEVLAR VEST", 0, 0, armor_ >= 100);
    add(economy::ITEM_DEFUSE_KIT, "DEFUSE KIT", 0, 1, defuseKit_);

    add(economy::ITEM_PRIMARY_SHOTGUN, "PUMP SHOTGUN", 1, 0, hasPrimaryShotgun_);
    add(economy::ITEM_PRIMARY_SNIPER, "SNIPER RIFLE", 1, 1, hasPrimarySniper_);
    add(economy::ITEM_PRIMARY_RPG, "RPG", 1, 2, hasPrimaryRpg_);
    add(economy::ITEM_PRIMARY_GATLING, "GATLING GUN", 1, 3, hasPrimaryGatling_);
    add(economy::ITEM_PRIMARY_FLAMETHROWER, "FLAMETHROWER", 1, 4,
        hasPrimaryFlamethrower_);
    add(economy::ITEM_PRIMARY_GRENADE_LAUNCHER, "GRENADE LAUNCHER", 1, 5,
        hasPrimaryGrenadeLauncher_);

    add(economy::ITEM_SIDEARM_PISTOL, "PISTOL", 2, 0, !hasProPistol_);
    add(economy::ITEM_SIDEARM_PRO_PISTOL, "PRO PISTOL", 2, 1, hasProPistol_);

    add(economy::ITEM_MELEE_KNIFE, "KNIFE", 3, 0, meleeWeapon_ == KNIFE);
    add(economy::ITEM_MELEE_AXE, "BATTLE AXE", 3, 1, meleeWeapon_ == BATTLE_AXE);
    add(economy::ITEM_MELEE_MACE, "MACE", 3, 2, meleeWeapon_ == MACE);
    add(economy::ITEM_MELEE_LUNGE, "LUNGE MINE", 3, 3, meleeWeapon_ == LUNGE_MINE);
    add(economy::ITEM_MELEE_SHIELD, "RIOT SHIELD", 3, 4, meleeWeapon_ == SHIELD);

    add(economy::ITEM_HE_GRENADE, "HE GRENADE", 4, 0, hasHEGrenade_);
    add(economy::ITEM_FLASHBANG, "FLASHBANG", 4, 1, hasFlashbang_);
    add(economy::ITEM_GRENADE_AP_MINE, "AP MINE", 4, 2, hasAPMine_);
    add(economy::ITEM_SMOKE_GRENADE, "SMOKE", 4, 3, hasSmokeGrenade_);

    // Class shop column: the role-specific options from roles.hpp.
    if (roleShop) {
        int row = 0;
        for (const roles::ShopEntry& entry : roles::kRoleShop) {
            if (entry.role != roleId) continue;
            add(entry.item, roleShopItemLabel(entry.item), 5, row++,
                hasRoleItem(entry.item));
        }
    }

    // Layout on the virtual canvas: five category columns, plus the class
    // column while a role is active.
    // Ammunition lives in the right-click weapon panel, where each weapon
    // offers its own list (rifle rounds vs. RPG warheads). The Undead supply
    // shop reserves a right-hand dispatch manifest column.
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);
    const float margin = 26.0f;
    const int columns = roleShop ? 6 : 5;
    const float gapX = 12.0f;
    const float sidebarW = undeadShop ? 224.0f : 0.0f;
    const float sidebarGap = undeadShop ? 12.0f : 0.0f;
    const float colW = (b.width() - 2.0f * margin - sidebarW - sidebarGap -
                        (columns - 1) * gapX) / columns;
    const float gridTop = b.top + 104.0f;
    const float gridBottom = b.bottom - 44.0f;
    const float headerH = 22.0f;
    const float gapY = 8.0f;
    const int maxRows = 6;
    const float tileH = std::min(96.0f,
        ((gridBottom - gridTop) - headerH - (maxRows - 1) * gapY) / maxRows);
    for (BuyEntry& entry : buyEntries_) {
        entry.x = b.left + margin + static_cast<float>(entry.column) * (colW + gapX);
        entry.y = gridTop + headerH + gapY +
                  static_cast<float>(entry.row) * (tileH + gapY);
        entry.w = colW;
        entry.h = tileH;
    }
}

void Game::moveBuySelection(int deltaColumn, int deltaRow) {
    if (buyEntries_.empty()) return;
    if (buySelection_ < 0 || buySelection_ >= static_cast<int>(buyEntries_.size())) {
        buySelection_ = 0;
        return;
    }
    const BuyEntry current = buyEntries_[static_cast<size_t>(buySelection_)];

    if (deltaRow != 0) {
        const int targetRow = current.row + deltaRow;
        int best = -1;
        int bestRow = -1;
        for (size_t i = 0; i < buyEntries_.size(); ++i) {
            const BuyEntry& entry = buyEntries_[i];
            if (entry.column != current.column) continue;
            const bool forward = deltaRow > 0;
            const bool inRange = forward ? entry.row >= targetRow : entry.row <= targetRow;
            if (!inRange) continue;
            const bool better = best < 0 || (forward ? entry.row < bestRow
                                                     : entry.row > bestRow);
            if (better) { best = static_cast<int>(i); bestRow = entry.row; }
        }
        if (best >= 0) buySelection_ = best;
        return;
    }

    if (deltaColumn != 0) {
        const int columns = (roleSelectionEnabled() && roles::valid(localRole_) &&
                             !isUndeadMode()) ? 6 : 5;
        int searchColumn = current.column + deltaColumn;
        while (searchColumn >= 0 && searchColumn < columns) {
            int best = -1;
            int bestDistance = 1 << 30;
            for (size_t i = 0; i < buyEntries_.size(); ++i) {
                const BuyEntry& entry = buyEntries_[i];
                if (entry.column != searchColumn) continue;
                const int distance = std::abs(entry.row - current.row);
                if (distance < bestDistance) {
                    bestDistance = distance;
                    best = static_cast<int>(i);
                }
            }
            if (best >= 0) { buySelection_ = best; return; }
            searchColumn += deltaColumn > 0 ? 1 : -1;
        }
    }
}

void Game::renderBuyMenuWeaponPreviews() {
    if (!window) return;

    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);
    // Canvas y grows downwards; the preview camera uses a normal y-up ortho,
    // so canvas y is mirrored around the canvas centre. No y-flip in the
    // projection keeps triangle winding (and back-face culling) correct.
    const float canvasSum = b.top + b.bottom;
    const glm::mat4 projection =
        glm::ortho(b.left, b.right, b.top, b.bottom, -100.0f, 100.0f);
    renderer.setViewmodelCamera(glm::mat4(1.0f), projection);

    // Simple procedural previews for the melee weapons that have no glTF asset.
    auto addBox = [&](float cx, float cy, float w, float h,
                      const glm::vec3& color) {
        renderer.submitViewBoxOriented(
            glm::vec3(cx, cy, 0.0f),
            glm::vec3(w, 0.0f, 0.0f),
            glm::vec3(0.0f, h, 0.0f),
            glm::vec3(0.0f, 0.0f, 2.0f), color);
    };

    for (const BuyEntry& entry : buyEntries_) {
        const int weaponId = weapon_defs::itemWeaponId(static_cast<int>(entry.item));
        if (weaponId < 0) continue;

        // Preview window at the top of the tile, above the label.
        const float previewW = entry.w - 14.0f;
        const float previewH = 40.0f;
        const float previewCX = entry.x + entry.w * 0.5f;
        const float previewCY = entry.y + 5.0f + previewH * 0.5f;
        const float worldCX = previewCX;
        const float worldCY = canvasSum - previewCY;

        // Dark backing plate, in the same 3D pass but further from the camera
        // than the weapon, so the thumbnail sits on a clean card instead of
        // the live map geometry.
        renderer.submitViewBoxOriented(
            glm::vec3(worldCX, worldCY, -10.0f),
            glm::vec3(previewW, 0.0f, 0.0f),
            glm::vec3(0.0f, previewH, 0.0f),
            glm::vec3(0.0f, 0.0f, 1.0f),
            glm::vec3(0.045f, 0.055f, 0.070f));

        const int modelIndex = (weaponId == static_cast<int>(PRO_PISTOL)) ? 0 : weaponId;
        const bool hasModel = modelIndex >= 0 && modelIndex < weapon_defs::kWeaponCount &&
                              weaponModels_[modelIndex] &&
                              weaponModels_[modelIndex]->isLoaded() &&
                              weaponModelBounds_[modelIndex];

        if (hasModel) {
            const glm::vec3 center =
                (weaponModelMin_[modelIndex] + weaponModelMax_[modelIndex]) * 0.5f;
            // Side-on presentation with a slight top view so the silhouette
            // reads. The muzzle (model -Z) points right.
            const glm::mat3 rot = glm::mat3(
                glm::rotate(glm::mat4(1.0f), glm::radians(-78.0f),
                            glm::vec3(0.0f, 1.0f, 0.0f)));

            glm::vec3 rmin(1.0e30f), rmax(-1.0e30f);
            for (int c = 0; c < 8; ++c) {
                const glm::vec3 corner(
                    (c & 1) ? weaponModelMax_[modelIndex].x : weaponModelMin_[modelIndex].x,
                    (c & 2) ? weaponModelMax_[modelIndex].y : weaponModelMin_[modelIndex].y,
                    (c & 4) ? weaponModelMax_[modelIndex].z : weaponModelMin_[modelIndex].z);
                const glm::vec3 r = rot * corner;
                rmin = glm::min(rmin, r);
                rmax = glm::max(rmax, r);
            }
            const glm::vec3 rcenter = rot * center;
            const float extentX = std::max(0.001f, rmax.x - rmin.x);
            const float extentY = std::max(0.001f, rmax.y - rmin.y);
            const float scale =
                std::min(previewW / extentX, previewH / extentY) * 0.92f;

            glm::mat4 model = glm::translate(
                glm::mat4(1.0f),
                glm::vec3(worldCX - rcenter.x * scale,
                          worldCY - rcenter.y * scale, 0.0f));
            model = glm::scale(model, glm::vec3(scale));
            model = glm::rotate(model, glm::radians(-78.0f),
                                glm::vec3(0.0f, 1.0f, 0.0f));

            GltfInstance& instance = weaponModelAnims_[modelIndex];
            instance.setPose(-1, 0.0f, 0.0f);
            instance.update();
            renderer.submitViewModelModel(weaponModels_[modelIndex].get(),
                                          &instance, model);
            continue;
        }

        // Melee fallbacks: readable little silhouettes in the same window.
        const glm::vec3 metal(0.62f, 0.65f, 0.70f);
        const glm::vec3 dark(0.20f, 0.22f, 0.25f);
        const glm::vec3 wood(0.34f, 0.24f, 0.14f);
        const glm::vec3 hazard(0.80f, 0.42f, 0.10f);
        switch (weaponId) {
            case 5:  // knife
                addBox(worldCX - previewW * 0.12f, worldCY + 2.0f,
                       previewW * 0.52f, 6.0f, metal);
                addBox(worldCX + previewW * 0.25f, worldCY + 1.0f,
                       previewW * 0.24f, 9.0f, dark);
                addBox(worldCX + previewW * 0.08f, worldCY - 1.0f,
                       4.0f, 16.0f, dark);
                break;
            case 6:  // battle axe
                addBox(worldCX + 2.0f, worldCY - 2.0f,
                       previewW * 0.68f, 5.0f, wood);
                addBox(worldCX - previewW * 0.24f, worldCY + 2.0f,
                       14.0f, 22.0f, metal);
                break;
            case 7:  // mace
                addBox(worldCX + 2.0f, worldCY - 4.0f,
                       previewW * 0.68f, 6.0f, wood);
                addBox(worldCX - previewW * 0.28f, worldCY + 1.0f,
                       18.0f, 18.0f, metal);
                break;
            case 8:  // lunge mine
                addBox(worldCX + previewW * 0.14f, worldCY - 2.0f,
                       previewW * 0.45f, 15.0f, dark);
                addBox(worldCX - previewW * 0.24f, worldCY + 1.0f,
                       previewW * 0.22f, 24.0f, hazard);
                break;
            case 14: // flamethrower fallback silhouette
                addBox(worldCX + 2.0f, worldCY + 4.0f,
                       previewW * 0.62f, 5.0f, metal);
                addBox(worldCX - previewW * 0.20f, worldCY - 1.0f,
                       previewW * 0.22f, 14.0f, wood);
                addBox(worldCX + previewW * 0.16f, worldCY - 3.0f,
                       previewW * 0.26f, 13.0f, hazard);
                break;
            case 16: // grenade launcher fallback silhouette
                addBox(worldCX + 2.0f, worldCY + 2.0f,
                       previewW * 0.62f, 7.0f, metal);
                addBox(worldCX - previewW * 0.10f, worldCY - 5.0f,
                       previewW * 0.20f, 16.0f, dark);
                addBox(worldCX + previewW * 0.28f, worldCY - 2.0f,
                       8.0f, 12.0f, hazard);
                break;
            case 15: // riot shield fallback silhouette with open window
                addBox(worldCX, worldCY - 7.0f, previewW * 0.44f, 12.0f, metal);
                addBox(worldCX, worldCY + 8.0f, previewW * 0.44f, 7.0f, metal);
                addBox(worldCX - previewW * 0.235f, worldCY + 0.5f,
                       previewW * 0.13f, 8.0f, metal);
                addBox(worldCX + previewW * 0.235f, worldCY + 0.5f,
                       previewW * 0.13f, 8.0f, metal);
                break;
            default:
                break;
        }
    }
}

void Game::renderBuyMenu() {
    if (!window) return;
    buildBuyMenuEntries();
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);

    // 3D thumbnails are queued in the viewmodel pass, under the menu UI.
    renderBuyMenuWeaponPreviews();

    // The menu mixes translucent panels with opaque labels. Draw the whole
    // menu as one ordered blended group so panels never composite on top of
    // their text (or on top of the upgrade panel).
    renderer.beginUiBlendGroup();

    auto quad = [&](float cx, float cy, float w, float h, const glm::vec3& color) {
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(cx, cy, 0.0f));
        m = glm::scale(m, glm::vec3(w, h, 1.0f));
        renderer.drawColoredQuad(m, color);
    };
    // Translucent fill: keeps the live 3D scene (and teammates) visible while
    // the buy menu is open.
    auto quadAlpha = [&](float cx, float cy, float w, float h,
                         const glm::vec3& color, float alpha) {
        renderer.submitQuad(glm::vec2(cx, cy), glm::vec2(w, h), color, alpha);
    };
    auto textRight = [&](const std::string& text, float rightX, float y,
                         float scale, const glm::vec3& color) {
        renderer.drawTextColored(text, rightX - renderer.getTextWidth(text, scale),
                                 y, scale, color);
    };
    /// Right-aligned text shrunk to fit the available tile width.
    auto textRightFit = [&](const std::string& text, float rightX, float y,
                            float maxWidth, float scale, const glm::vec3& color) {
        const float needed = renderer.getTextWidth(text, scale);
        if (needed > maxWidth && needed > 0.0f) scale *= maxWidth / needed;
        renderer.drawTextColored(text, rightX - renderer.getTextWidth(text, scale),
                                 y, scale, color);
    };
    /// Centred text shrunk to fit the available column width.
    auto textCenteredFit = [&](const std::string& text, float centreX, float y,
                               float maxWidth, float scale) {
        const float needed = renderer.getTextWidth(text, scale);
        if (needed > maxWidth && needed > 0.0f) scale *= maxWidth / needed;
        renderer.drawTextColored(text, centreX - renderer.getTextWidth(text, scale) * 0.5f,
                                 y, scale, glm::vec3(1.0f));
    };

    const glm::vec3 kBg(0.045f, 0.055f, 0.070f);
    const glm::vec3 kPanel(0.070f, 0.085f, 0.110f);
    const glm::vec3 kHeader(0.11f, 0.13f, 0.17f);
    const glm::vec3 kTile(0.13f, 0.16f, 0.21f);
    const glm::vec3 kTileSel(0.30f, 0.24f, 0.07f);
    const glm::vec3 kTileOwned(0.10f, 0.20f, 0.13f);
    const glm::vec3 kTileLocked(0.085f, 0.095f, 0.115f);
    const glm::vec3 kGold(1.0f, 0.82f, 0.30f);
    const glm::vec3 kGreen(0.35f, 0.90f, 0.42f);
    const glm::vec3 kMuted(0.58f, 0.63f, 0.70f);

    // Translucent backdrop: the menu is an overlay over the running round, so
    // teammates stay visible during the buy phase, and the weapon thumbnails
    // behind it stay readable.
    quadAlpha(b.centerX(), b.centerY(), b.width(), b.height(), kBg, 0.38f);

    const bool economic = isPaidMode();
    const bool undeadShop = isUndeadMode();
    renderer.drawTextColored(undeadShop ? "UNDEAD SUPPLY SHOP" : "BUY MENU",
                             b.left + 26.0f, b.top + 12.0f, 0.80f, kGold);
    textRight(economic ? ("$" + std::to_string(money_)) : "FREE LOADOUT",
              b.right - 26.0f, b.top + 16.0f, 0.62f, kGreen);

    std::string info;
    if (undeadShop) {
        const int wave = std::max(1, undeadWave_);
        if (undeadWaveActive_) {
            info = "WAVE " + std::to_string(wave) +
                   " ACTIVE - CRATES LAND NEAR YOU AND OPEN WITH E";
        } else {
            const int secs = static_cast<int>(
                std::ceil(std::max(0.0f, undeadIntermission_)));
            info = "WAVE " + std::to_string(wave) + " CLEAR - NEXT WAVE IN " +
                   std::to_string(secs) +
                   "S - STOCK UP BEFORE THE HORDE ARRIVES";
        }
    } else if (economic) {
        const bool buyOpen = canOpenBuyMenu();
        const float shownLeft = isRoundFrozen() ? (freezeTime_ - roundAge_)
                                                : buyTimeLeft_;
        const int seconds = static_cast<int>(std::max(0.0f, shownLeft) + 0.999f);
        info = isRoundFrozen() ? "FREEZE " : "BUY WINDOW ";
        info += buyOpen ? (std::to_string(seconds) + "S") : "CLOSED";
    } else {
        info = "EVERYTHING IS FREE";
    }
    renderer.drawTextColored(info, b.left + 26.0f, b.top + 50.0f, 0.36f, kMuted);
    if (undeadShop) {
        // Command-strip accent under the title ties the shop to the HUD style.
        quadAlpha(b.left + 26.0f + 60.0f, b.top + 39.0f, 120.0f, 2.0f,
                  kGold, 0.85f);
        quadAlpha(b.right - 26.0f - 60.0f, b.top + 39.0f, 120.0f, 2.0f,
                  kGreen, 0.85f);
    }

    // Current loadout summary: what the next round will actually spawn with.
    int primaryId = -1;
    if (hasPrimaryShotgun_)      primaryId = static_cast<int>(PUMP_SHOTGUN);
    else if (hasPrimarySniper_)  primaryId = static_cast<int>(SNIPER);
    else if (hasPrimaryRpg_)     primaryId = static_cast<int>(RPG);
    else if (hasPrimaryGatling_) primaryId = static_cast<int>(GATLING_GUN);
    else if (hasPrimaryFlamethrower_) primaryId = static_cast<int>(FLAMETHROWER);
    else if (hasPrimaryGrenadeLauncher_) primaryId = static_cast<int>(GRENADE_LAUNCHER);
    const int sidearmId = (hasProPistol_ && lastSidearm_ == PRO_PISTOL)
                              ? static_cast<int>(PRO_PISTOL)
                              : static_cast<int>(PISTOL);
    std::string loadout = "EQUIPPED   PRIMARY: ";
    loadout += primaryId >= 0 ? weapon_defs::def(primaryId).name : "NONE";
    loadout += "      SIDEARM: ";
    loadout += weapon_defs::def(sidearmId).name;
    loadout += "      MELEE: ";
    loadout += weapon_defs::def(static_cast<int>(meleeWeapon_)).name;
    loadout += "      AMMO: ";
    loadout += ammo::name(weaponAmmo(static_cast<WeaponType>(
        primaryId >= 0 ? primaryId : sidearmId)));
    renderer.drawTextFit(loadout, b.left + 26.0f, b.top + 70.0f,
                         b.width() - 52.0f, 0.30f);

    const float margin = 26.0f;
    const bool roleShop = roleSelectionEnabled() && roles::valid(localRole_) &&
                          !undeadShop;
    const int columns = roleShop ? 6 : 5;
    const float gapX = 12.0f;
    const float sidebarW = undeadShop ? 224.0f : 0.0f;
    const float sidebarGap = undeadShop ? 12.0f : 0.0f;
    const float colW = (b.width() - 2.0f * margin - sidebarW - sidebarGap -
                        (columns - 1) * gapX) / columns;
    const float gridTop = b.top + 104.0f;

    static const char* const kHeaders[6] = {"GEAR", "PRIMARY", "SIDEARM",
                                            "MELEE", "GRENADES", "CLASS"};
    for (int c = 0; c < columns; ++c) {
        const float x = b.left + margin + static_cast<float>(c) * (colW + gapX);
        // No solid column panel: the tile frames around the model windows leave
        // the 3D scene (and the weapon thumbnails) visible behind them.
        quadAlpha(x + colW * 0.5f, gridTop + 11.0f, colW, 22.0f, kHeader, 0.88f);
        textCenteredFit(kHeaders[c], x + colW * 0.5f, gridTop + 2.0f,
                        colW - 8.0f, 0.40f);
    }

    for (size_t i = 0; i < buyEntries_.size(); ++i) {
        const BuyEntry& entry = buyEntries_[i];
        const bool selected = static_cast<int>(i) == buySelection_;
        glm::vec3 fill = entry.owned ? kTileOwned : (entry.available ? kTile : kTileLocked);
        if (selected) fill = kTileSel;

        const int previewWeapon = weapon_defs::itemWeaponId(static_cast<int>(entry.item));
        const bool hasPreview = previewWeapon >= 0;
        if (hasPreview) {
            // Tile background as a frame around a transparent model window.
            const float holeX = entry.x + 7.0f;
            const float holeY = entry.y + 5.0f;
            const float holeW = entry.w - 14.0f;
            const float holeH = 40.0f;
            quadAlpha(entry.x + entry.w * 0.5f, (entry.y + holeY) * 0.5f,
                      entry.w - 2.0f, holeY - entry.y, fill, 0.84f);
            quadAlpha(entry.x + entry.w * 0.5f,
                      holeY + holeH + (entry.y + entry.h - (holeY + holeH)) * 0.5f,
                      entry.w - 2.0f, entry.y + entry.h - (holeY + holeH), fill, 0.84f);
            quadAlpha((entry.x + holeX) * 0.5f, holeY + holeH * 0.5f,
                      holeX - entry.x, holeH, fill, 0.84f);
            quadAlpha(holeX + holeW + (entry.x + entry.w - (holeX + holeW)) * 0.5f,
                      holeY + holeH * 0.5f, entry.x + entry.w - (holeX + holeW),
                      holeH, fill, 0.84f);
        } else {
            quadAlpha(entry.x + entry.w * 0.5f, entry.y + entry.h * 0.5f,
                      entry.w - 2.0f, entry.h - 2.0f, fill, 0.84f);
        }
        if (selected) {
            quad(entry.x + 2.0f, entry.y + entry.h * 0.5f, 3.0f, entry.h - 6.0f, kGold);
        }

        // Weapon tiles reserve the top strip for the model thumbnail.
        const float labelY = hasPreview ? entry.y + 46.0f : entry.y + 8.0f;
        renderer.drawTextFit(entry.label, entry.x + 9.0f, labelY,
                             entry.w - 18.0f, selected ? 0.46f : 0.42f);
        const glm::vec3 valueColor = entry.owned ? kGreen
                                                : (entry.available ? kGold : kMuted);
        textRightFit(entry.value, entry.x + entry.w - 9.0f,
                     entry.y + entry.h - 20.0f, entry.w - 18.0f, 0.38f,
                     valueColor);
    }

    if (undeadShop) {
        const float sidebarX = b.right - margin - sidebarW;
        const float sidebarTop = gridTop;
        const float sidebarH = std::max(180.0f, b.bottom - 72.0f - sidebarTop);
        const float sx = sidebarX + sidebarW * 0.5f;
        quadAlpha(sx, sidebarTop + sidebarH * 0.5f, sidebarW, sidebarH,
                  kPanel, 0.90f);
        quadAlpha(sx, sidebarTop + 16.0f, sidebarW, 32.0f, kHeader, 0.94f);
        renderer.drawTextColored("DISPATCH MANIFEST", sidebarX + 12.0f,
                                 sidebarTop + 5.0f, 0.36f, kGold);
        renderer.drawTextColored("AIR-DROP NETWORK", sidebarX + 12.0f,
                                 sidebarTop + 21.0f, 0.23f, kMuted);

        if (undeadOrderFlash_ > 0.0f) {
            const float pulse = 0.55f + 0.45f * std::sin(undeadOrderFlash_ * 18.0f);
            quadAlpha(sx, sidebarTop + 43.0f, sidebarW - 16.0f, 20.0f,
                      kGreen, 0.22f + 0.18f * pulse);
            renderer.drawTextCenteredColored("ORDER TRANSMITTED", sx,
                                             sidebarTop + 45.0f, 0.24f,
                                             kGreen, sidebarW - 24.0f);
        }

        float y = sidebarTop + 66.0f;
        const float rowH = 42.0f;
        int shown = 0;
        for (const SupplyDrop& drop : supplyDrops) {
            if (!drop.active) continue;
            if (y > sidebarTop + sidebarH - 118.0f) break;
            quadAlpha(sx, y + rowH * 0.5f - 2.0f, sidebarW - 12.0f,
                      rowH - 4.0f, kTile, 0.82f);
            quadAlpha(sidebarX + 11.0f, y + rowH * 0.5f - 2.0f, 3.0f,
                      rowH - 12.0f, drop.delivered ? kGreen : kGold, 0.95f);
            const std::string label = undeadDropPayloadLabel(
                static_cast<int>(drop.payload), static_cast<int>(drop.item),
                static_cast<int>(drop.upgrade), static_cast<int>(drop.weapon));
            renderer.drawTextFit(label, sidebarX + 20.0f, y + 3.0f,
                                 sidebarW - 32.0f, 0.27f);
            std::string status;
            float progress = 0.0f;
            if (drop.delivered) {
                status = "DELIVERED";
            } else if (drop.landed) {
                status = "CRATE DOWN - PRESS " +
                         settings::keyName(keyBindings.pickup);
                progress = 1.0f;
            } else {
                const float altitude = std::max(0.0f, drop.position.y - playerPos.y);
                status = "INBOUND  " + std::to_string(
                    static_cast<int>(std::ceil(altitude))) + "M";
                progress = glm::clamp(1.0f - altitude / 18.0f, 0.05f, 0.95f);
            }
            renderer.drawTextColored(status, sidebarX + 20.0f, y + 18.0f,
                                     0.21f, drop.delivered ? kGreen : kGold);
            const float barW = sidebarW - 42.0f;
            quadAlpha(sidebarX + 20.0f + barW * 0.5f, y + 32.0f, barW, 4.0f,
                      glm::vec3(0.06f, 0.07f, 0.09f), 0.9f);
            quadAlpha(sidebarX + 20.0f + barW * progress * 0.5f, y + 32.0f,
                      barW * progress, 4.0f,
                      drop.delivered ? kGreen : kGold, 0.9f);
            y += rowH;
            ++shown;
        }
        if (shown == 0) {
            renderer.drawTextColored("NO CRATES INBOUND", sidebarX + 12.0f,
                                     y + 2.0f, 0.26f, kMuted);
            renderer.drawTextFit("SELECT GEAR AND PRESS ENTER TO CALL A DROP",
                                 sidebarX + 12.0f, y + 20.0f,
                                 sidebarW - 24.0f, 0.20f);
            y += rowH;
        }

        // Selected-tile detail card at the bottom of the manifest.
        const BuyEntry* selectedEntry =
            (buySelection_ >= 0 &&
             buySelection_ < static_cast<int>(buyEntries_.size()))
                ? &buyEntries_[static_cast<size_t>(buySelection_)]
                : nullptr;
        const float detailH = 96.0f;
        const float detailTop = sidebarTop + sidebarH - detailH - 6.0f;
        quadAlpha(sx, detailTop + detailH * 0.5f, sidebarW - 12.0f,
                  detailH, kHeader, 0.72f);
        if (selectedEntry) {
            renderer.drawTextColored("SELECTED ORDER", sidebarX + 12.0f,
                                     detailTop + 6.0f, 0.24f, kGreen);
            renderer.drawTextFit(selectedEntry->label, sidebarX + 12.0f,
                                 detailTop + 22.0f, sidebarW - 24.0f, 0.32f);
            textRight(selectedEntry->value, sidebarX + sidebarW - 12.0f,
                      detailTop + 21.0f, 0.30f,
                      selectedEntry->owned ? kGreen
                                           : (selectedEntry->available ? kGold
                                                                       : kMuted));
            const char* desc =
                undeadShopItemDescription(selectedEntry->item);
            renderer.drawTextFit(desc, sidebarX + 12.0f, detailTop + 42.0f,
                                 sidebarW - 24.0f, 0.20f);
            renderer.drawTextFit(
                selectedEntry->owned ? "ALREADY IN LOADOUT"
                : selectedEntry->value == "INBOUND" ? "CARGO PLANE EN ROUTE"
                : selectedEntry->available ? "ENTER / LMB  CALL SUPPLY DROP"
                                           : "NOT AVAILABLE",
                sidebarX + 12.0f, detailTop + 66.0f, sidebarW - 24.0f, 0.22f);
        } else {
            renderer.drawTextColored("NO ORDER SELECTED", sidebarX + 12.0f,
                                     detailTop + 36.0f, 0.26f, kMuted);
        }
    }

    textCenteredFit(
        undeadShop
            ? "ARROWS / MOUSE  SELECT      ENTER / LMB  CALL AIR DROP      RMB  WEAPON UPGRADES      DEL  SELL      B / ESC  CLOSE"
            : (roleSelectionEnabled() && canChangeRoleNow()
                   ? "ARROWS / MOUSE  SELECT      ENTER / LMB  BUY      RMB  UPGRADES      DEL  SELL      " +
                         settings::keyName(gameSettings_.bindRole) + "  CHANGE ROLE      B / ESC  CLOSE"
                   : "ARROWS / MOUSE  SELECT      ENTER / LMB  BUY      RMB  UPGRADES      DEL  SELL      B / ESC  CLOSE"),
        b.centerX(), b.bottom - 28.0f, b.width() - 40.0f, 0.36f);

    if (upgradePanelOpen_) renderUpgradePanel();
    renderer.endUiBlendGroup();
}

// ---------------------------------------------------------------------------
// Weapon upgrade panel (right-click a weapon tile)
// ---------------------------------------------------------------------------

bool Game::openUpgradePanel(economy::Item item) {
    const int weaponId = weapon_defs::itemWeaponId(static_cast<int>(item));
    if (weaponId < 0) return false;
    if (weapon_defs::upgradeMaskForWeapon(weaponId) == weapon_defs::UPG_NONE &&
        weapon_defs::ammoMaskForWeapon(weaponId) == 0) {
        return false;
    }
    upgradeWeapon_ = static_cast<WeaponType>(weaponId);
    upgradePanelOpen_ = true;
    upgradeSelection_ = 0;
    buildUpgradeEntries();
    playUiSound("ui_select");
    return true;
}

void Game::closeUpgradePanel() {
    upgradePanelOpen_ = false;
    upgradeEntries_.clear();
    upgradeSelection_ = 0;
}

void Game::buildUpgradeEntries() {
    upgradeEntries_.clear();
    if (!window || !upgradePanelOpen_) return;

    const int weaponId = static_cast<int>(upgradeWeapon_);
    const uint16_t available = weapon_defs::upgradeMaskForWeapon(weaponId);
    const uint32_t ammoMask = weapon_defs::ammoMaskForWeapon(weaponId);
    const uint16_t owned = weaponUpgradeMask(upgradeWeapon_);
    const bool hasWeapon = weaponOwned(upgradeWeapon_);
    const bool economic = isPaidMode();
    const bool undeadShop = isUndeadMode();
    const bool buyOpen = canOpenBuyMenu();
    const int roleId = (roleSelectionEnabled() && roles::valid(localRole_))
                           ? static_cast<int>(localRole_) : 0;
    auto pendingUpgrade = [&](uint8_t bit) {
        if (!undeadShop) return false;
        for (const SupplyDrop& drop : supplyDrops) {
            if (drop.active && !drop.delivered &&
                drop.payload == SupplyDrop::PAYLOAD_UPGRADE &&
                drop.weapon == upgradeWeapon_ && drop.upgrade == bit)
                return true;
        }
        return false;
    };
    auto pendingAmmo = [&](economy::Item item) {
        if (!undeadShop) return false;
        for (const SupplyDrop& drop : supplyDrops) {
            if (drop.active && !drop.delivered &&
                drop.payload == SupplyDrop::PAYLOAD_AMMO &&
                drop.weapon == upgradeWeapon_ && drop.item == item)
                return true;
        }
        return false;
    };

    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);
    const float panelW = std::min(480.0f, b.width() - 60.0f);
    const float rowH = 42.0f;
    const float ammoRowH = 32.0f;
    const float headerH = 54.0f;
    const float footerH = 30.0f;
    const float ammoHeaderH = ammoMask ? 28.0f : 0.0f;

    std::vector<uint16_t> upgradeBits;
    for (uint16_t bit = 1; bit != 0 && bit <= weapon_defs::UPG_SHIELD_SPIKES;
         bit = static_cast<uint16_t>(bit << 1)) {
        if (available & bit) upgradeBits.push_back(bit);
    }
    std::vector<int> ammoTypes;
    for (int type = 0; type < ammo::COUNT; ++type) {
        if (ammoMask & weapon_defs::ammoBit(type)) ammoTypes.push_back(type);
    }

    // An ammunition list can be long (a marksman rifle loads nine rounds), so
    // it uses two compact columns. Upgrades stay one full-width row each.
    const bool ammoTwoColumns = ammoTypes.size() > 4;
    const int ammoColumns = ammoTwoColumns ? 2 : 1;
    const int ammoRows = ammoTypes.empty()
                             ? 0
                             : (static_cast<int>(ammoTypes.size()) +
                                ammoColumns - 1) / ammoColumns;
    const float colGap = 8.0f;
    const float ammoEntryW = ammoTwoColumns
                                 ? (panelW - 28.0f - colGap) * 0.5f
                                 : (panelW - 28.0f);

    const float contentH = static_cast<float>(upgradeBits.size()) * rowH +
                           (ammoHeaderH > 0.0f
                                ? ammoHeaderH + static_cast<float>(ammoRows) * ammoRowH
                                : 0.0f);
    const float panelH = headerH + footerH + contentH;
    const float top = b.centerY() - panelH * 0.5f;
    upgradePanelTop_ = top;
    upgradePanelHeight_ = panelH;
    float y = top + headerH;

    for (uint16_t bit : upgradeBits) {
        UpgradeEntry entry;
        entry.upgrade = bit;
        entry.label = weapon_defs::upgradeName(bit);
        entry.owned = (owned & bit) != 0;
        const int cost = roles::upgradePriceFor(roleId, bit);
        if (entry.owned) {
            entry.value = "OWNED";
            entry.available = false;
        } else if (pendingUpgrade(bit)) {
            entry.value = "INBOUND";
            entry.available = false;
        } else if (weapon_defs::upgradeConflicts(owned, bit)) {
            entry.value = "INCOMPATIBLE";
            entry.available = false;
        } else if (!hasWeapon) {
            entry.value = "BUY WEAPON FIRST";
            entry.available = false;
        } else if (!economic) {
            entry.value = "FREE";
            entry.available = true;
        } else {
            entry.value = "$" + std::to_string(cost);
            entry.available = buyOpen && money_ >= cost;
        }
        entry.w = panelW - 28.0f;
        entry.h = rowH - 6.0f;
        entry.x = b.centerX() - panelW * 0.5f + 14.0f;
        entry.y = y + 3.0f;
        upgradeEntries_.push_back(std::move(entry));
        y += rowH;
    }

    if (!ammoTypes.empty()) {
        // A separate labelled block, so ammunition never looks like another
        // attachment row.
        UpgradeEntry header;
        header.ammoHeader = true;
        header.label = "AMMUNITION";
        header.available = false;
        header.w = panelW - 28.0f;
        header.h = ammoHeaderH - 6.0f;
        header.x = b.centerX() - panelW * 0.5f + 14.0f;
        header.y = y + 4.0f;
        upgradeEntries_.push_back(std::move(header));
        y += ammoHeaderH;

        const bool warheads = weaponId == 10;
        const bool grenadeShells = weaponId == 16;
        for (size_t index = 0; index < ammoTypes.size(); ++index) {
            const int type = ammoTypes[index];
            // Column-major order keeps the keyboard up/down path vertical: it
            // walks a column, then continues at the top of the next one.
            const int col = static_cast<int>(index) / ammoRows;
            const int row = static_cast<int>(index) % ammoRows;

            UpgradeEntry entry;
            entry.ammoRow = true;
            entry.ammoType = static_cast<ammo::Type>(type);
            entry.ammoItem = static_cast<economy::Item>(
                weapon_defs::itemForAmmoType(type));
            entry.label = ammo::name(entry.ammoType);
            if (warheads) entry.label += " WARHEAD";
            else if (grenadeShells) entry.label += " SHELL";
            entry.owned = weaponAmmo(upgradeWeapon_) == entry.ammoType;
            const int cost = roles::priceFor(roleId, entry.ammoItem);
            if (entry.owned) {
                entry.value = "LOADED";
                entry.available = false;
            } else if (pendingAmmo(entry.ammoItem)) {
                entry.value = "INBOUND";
                entry.available = false;
            } else if (!hasWeapon) {
                entry.value = "BUY WEAPON FIRST";
                entry.available = false;
            } else if (!roles::allowsAmmoInMode(
                           roleId, type, static_cast<int>(currentGameMode))) {
                entry.value = "LOCKED";
                entry.available = false;
            } else if (!economic) {
                entry.value = "FREE";
                entry.available = true;
            } else {
                entry.value = "$" + std::to_string(cost);
                entry.available = buyOpen && money_ >= cost;
            }
            entry.w = ammoEntryW;
            entry.h = ammoRowH - 6.0f;
            entry.x = b.centerX() - panelW * 0.5f + 14.0f +
                      static_cast<float>(col) * (ammoEntryW + colGap);
            entry.y = y + 3.0f + static_cast<float>(row) * ammoRowH;
            upgradeEntries_.push_back(std::move(entry));
        }
    }

    // Never leave the selection on the non-interactive ammunition header.
    auto isSelectable = [&](int index) {
        return index >= 0 && index < static_cast<int>(upgradeEntries_.size()) &&
               !upgradeEntries_[static_cast<size_t>(index)].ammoHeader;
    };
    if (!isSelectable(upgradeSelection_)) {
        upgradeSelection_ = 0;
        while (!isSelectable(upgradeSelection_) &&
               upgradeSelection_ < static_cast<int>(upgradeEntries_.size())) {
            ++upgradeSelection_;
        }
        if (!isSelectable(upgradeSelection_)) {
            upgradeSelection_ = 0;
        }
    }
}

void Game::moveUpgradeSelection(int delta) {
    if (upgradeEntries_.size() <= 1) return;
    const int count = static_cast<int>(upgradeEntries_.size());
    int next = upgradeSelection_;
    do {
        next = (next + delta + count) % count;
    } while (upgradeEntries_[static_cast<size_t>(next)].ammoHeader &&
             next != upgradeSelection_);
    upgradeSelection_ = next;
}

void Game::renderUpgradePanel() {
    if (!window || upgradeEntries_.empty()) return;
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);

    const glm::vec3 kPanel(0.060f, 0.075f, 0.100f);
    const glm::vec3 kHeader(0.14f, 0.11f, 0.20f);
    const glm::vec3 kTile(0.13f, 0.16f, 0.21f);
    const glm::vec3 kAmmoTile(0.10f, 0.15f, 0.22f);
    const glm::vec3 kTileOwned(0.10f, 0.20f, 0.13f);
    const glm::vec3 kTileLocked(0.085f, 0.095f, 0.115f);
    const glm::vec3 kTileSel(0.30f, 0.24f, 0.07f);
    const glm::vec3 kGold(1.0f, 0.82f, 0.30f);
    const glm::vec3 kGreen(0.35f, 0.90f, 0.42f);
    const glm::vec3 kMuted(0.58f, 0.63f, 0.70f);

    auto quad = [&](float cx, float cy, float w, float h, const glm::vec3& color) {
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(cx, cy, 0.0f));
        m = glm::scale(m, glm::vec3(w, h, 1.0f));
        renderer.drawColoredQuad(m, color);
    };
    auto textRight = [&](const std::string& text, float rightX, float y,
                         float scale, const glm::vec3& color) {
        renderer.drawTextColored(text,
                                 rightX - renderer.getTextWidth(text, scale),
                                 y, scale, color);
    };

    const float panelW = std::min(480.0f, b.width() - 60.0f);
    const float headerH = 54.0f;
    const float panelH = upgradePanelHeight_ > 0.0f
                             ? upgradePanelHeight_
                             : b.height() * 0.7f;
    const float panelTop = upgradePanelTop_;

    // Dim the buy grid a little, then draw the panel on top.
    renderer.submitQuad(glm::vec2(b.centerX(), b.centerY()),
                        glm::vec2(b.width(), b.height()),
                        glm::vec3(0.02f, 0.03f, 0.04f), 0.35f);
    quad(b.centerX(), panelTop + panelH * 0.5f, panelW, panelH, kPanel);
    quad(b.centerX(), panelTop + headerH * 0.5f, panelW, headerH, kHeader);

    const std::string title = std::string("UPGRADES  -  ") +
                              weapon_defs::def(static_cast<int>(upgradeWeapon_)).name;
    renderer.drawTextFit(title, b.centerX() - panelW * 0.5f + 16.0f,
                         panelTop + 14.0f, panelW - 32.0f, 0.52f);

    for (size_t i = 0; i < upgradeEntries_.size(); ++i) {
        const UpgradeEntry& entry = upgradeEntries_[i];
        if (entry.ammoHeader) {
            // Section label, not a selectable row.
            renderer.drawTextFit(entry.label, entry.x + 4.0f, entry.y + 2.0f,
                                 entry.w - 8.0f, 0.40f);
            quad(entry.x + entry.w * 0.5f, entry.y + entry.h - 4.0f,
                 entry.w, 1.5f, kMuted);
            continue;
        }

        const bool selected = static_cast<int>(i) == upgradeSelection_;
        glm::vec3 fill = entry.owned ? kTileOwned
                                     : (entry.available
                                            ? (entry.ammoRow ? kAmmoTile : kTile)
                                            : kTileLocked);
        if (selected) fill = kTileSel;
        quad(entry.x + entry.w * 0.5f, entry.y + entry.h * 0.5f,
             entry.w, entry.h, fill);
        if (selected) {
            quad(entry.x + 2.0f, entry.y + entry.h * 0.5f, 3.0f,
                 entry.h - 6.0f, kGold);
        }
        const glm::vec3 valueColor = entry.owned ? kGreen
                                                : (entry.available ? kGold : kMuted);
        if (entry.ammoRow) {
            // Rounds fit on one line: name on the left, price/state on the
            // right. Measure the value so the two never collide.
            const float valueW = renderer.getTextWidth(entry.value, 0.36f);
            const float labelW = std::max(20.0f, entry.w - 36.0f - valueW);
            renderer.drawTextFit(entry.label, entry.x + 10.0f, entry.y + 6.0f,
                                 labelW, selected ? 0.42f : 0.38f);
            textRight(entry.value, entry.x + entry.w - 10.0f,
                      entry.y + 6.0f, 0.36f, valueColor);
        } else {
            renderer.drawTextFit(entry.label, entry.x + 10.0f, entry.y + 6.0f,
                                 entry.w - 20.0f, selected ? 0.46f : 0.42f);
            textRight(entry.value, entry.x + entry.w - 10.0f,
                      entry.y + entry.h - 18.0f, 0.38f, valueColor);
        }
    }

    renderer.drawTextCentered(
        "ENTER / LMB  BUY      ESC / RMB  CLOSE",
        b.centerX(), panelTop + panelH - 24.0f, 0.34f);
}

void Game::processBuyMenuInput(float deltaTime) {
    (void)deltaTime;
    if (!window) return;
    if (menuJustEntered) {
        menuJustEntered = false;
        return;
    }

    buildBuyMenuEntries();
    if (buyEntries_.empty()) return;
    if (buySelection_ < 0 || buySelection_ >= static_cast<int>(buyEntries_.size())) {
        buySelection_ = 0;
    }

    // B closes the whole screen (even while the upgrade panel is open).
    if (bindingDown(keyBindings.buy)) {
        if (!inp.gameplayBuyPressed) {
            inp.gameplayBuyPressed = true;
            closeUpgradePanel();
            closeBuyMenu();
            return;
        }
    } else {
        inp.gameplayBuyPressed = false;
    }

    // Change role from inside the buy menu (the natural place to do it in the
    // between-rounds buy phase). Closes the menu and opens the class board.
    if (roleSelectionEnabled() && bindingDown(keyBindings.role)) {
        if (!inp.gameplayRolePressed) {
            inp.gameplayRolePressed = true;
            if (canChangeRoleNow()) {
                closeBuyMenu();
                openClassSelectForSwitch();
                return;
            }
        }
    } else {
        inp.gameplayRolePressed = false;
    }

    const bool enter = menuKeyPressed(GLFW_KEY_ENTER, window) ||
                       menuKeyPressed(GLFW_KEY_KP_ENTER, window);

    // ── Upgrade panel is modal: it owns navigation until it is closed. ──────
    if (upgradePanelOpen_) {
        buildUpgradeEntries();
        if (menuKeyPressed(GLFW_KEY_ESCAPE, window) || mouseRightClicked) {
            closeUpgradePanel();
            return;
        }
        if (menuKeyPressed(GLFW_KEY_UP, window))   moveUpgradeSelection(-1);
        if (menuKeyPressed(GLFW_KEY_DOWN, window)) moveUpgradeSelection(1);

        int hoveredUpgrade = -1;
        for (size_t i = 0; i < upgradeEntries_.size(); ++i) {
            const UpgradeEntry& entry = upgradeEntries_[i];
            if (entry.ammoHeader) continue;   // label row, not selectable
            if (mouseGUIPosX >= entry.x && mouseGUIPosX <= entry.x + entry.w &&
                mouseGUIPosY >= entry.y && mouseGUIPosY <= entry.y + entry.h) {
                hoveredUpgrade = static_cast<int>(i);
                break;
            }
        }
        if (hoveredUpgrade >= 0) upgradeSelection_ = hoveredUpgrade;

        const bool clickUpgrade = mouseClicked && hoveredUpgrade >= 0;
        if ((enter || clickUpgrade) && !upgradeEntries_.empty()) {
            const UpgradeEntry& entry =
                upgradeEntries_[static_cast<size_t>(upgradeSelection_)];
            if (entry.available) {
                if (entry.ammoRow) {
                    buyAmmo(upgradeWeapon_, entry.ammoItem);
                } else {
                    buyUpgrade(entry.upgrade);
                }
                buildUpgradeEntries();
            } else {
                playDryFire();
            }
        }
        return;
    }

    if (menuKeyPressed(GLFW_KEY_ESCAPE, window)) {
        closeBuyMenu();
        return;
    }

    if (menuKeyPressed(GLFW_KEY_UP, window))    moveBuySelection(0, -1);
    if (menuKeyPressed(GLFW_KEY_DOWN, window))  moveBuySelection(0, 1);
    if (menuKeyPressed(GLFW_KEY_LEFT, window))  moveBuySelection(-1, 0);
    if (menuKeyPressed(GLFW_KEY_RIGHT, window)) moveBuySelection(1, 0);

    // Mouse hover selects; a click buys the hovered tile.
    int hovered = -1;
    for (size_t i = 0; i < buyEntries_.size(); ++i) {
        const BuyEntry& entry = buyEntries_[i];
        if (mouseGUIPosX >= entry.x && mouseGUIPosX <= entry.x + entry.w &&
            mouseGUIPosY >= entry.y && mouseGUIPosY <= entry.y + entry.h) {
            hovered = static_cast<int>(i);
            break;
        }
    }
    if (hovered >= 0) buySelection_ = hovered;

    const bool click = mouseClicked && hovered >= 0;
    if (enter || click) {
        const BuyEntry& entry = buyEntries_[static_cast<size_t>(buySelection_)];
        if (entry.available) {
            buyItem(entry.item);
            buildBuyMenuEntries();
        } else {
            playDryFire();
        }
    }

    // Right-click opens the weapon upgrade panel for the hovered weapon.
    if (mouseRightClicked && hovered >= 0) {
        if (!openUpgradePanel(buyEntries_[static_cast<size_t>(hovered)].item)) {
            playDryFire();
        }
        return;
    }

    // Delete sells the hovered item, or the keyboard selection when the mouse
    // is not over a tile (100% refund). Only owned items can be sold; starter
    // gear and freebies are never sellable.
    if (menuKeyPressed(GLFW_KEY_DELETE, window)) {
        const int target = hovered >= 0 ? hovered : buySelection_;
        if (target >= 0 && target < static_cast<int>(buyEntries_.size())) {
            sellItem(buyEntries_[static_cast<size_t>(target)].item);
            buildBuyMenuEntries();
        }
    }
}

// ---------------------------------------------------------------------------
// Settings + controls
// ---------------------------------------------------------------------------

namespace {
/// The graphics API the game is actually running on, upper case for the menu
/// font ("VULKAN", "OPENGL"). It can differ from the RENDERER setting: that
/// applies after a restart, and Vulkan falls back to OpenGL without a driver.
std::string activeRenderApiName(const Renderer& renderer) {
    std::string api = "UNKNOWN";
    if (const IRenderBackend* backend = renderer.backend()) {
        api = backend->describe().api;
        for (char& c : api) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return api;
}
} // namespace

namespace {
/// Frame-generation technology AUTO would pick right now (OFF if none).
int effectiveFrameGenMode(const settings::GameSettings& s) {
    if (s.frameGen != settings::FRAMEGEN_AUTO) return s.frameGen;
    const GraphicsCapabilities& caps = graphicsCapabilities();
    if (caps.frameGenDlss) return settings::FRAMEGEN_DLSS;
    if (caps.frameGenFsr) return settings::FRAMEGEN_FSR;
    if (caps.frameGenXess) return settings::FRAMEGEN_XESS;
    return settings::FRAMEGEN_OFF;
}

bool frameGenModeSupported(int mode) {
    const GraphicsCapabilities& caps = graphicsCapabilities();
    switch (mode) {
        case settings::FRAMEGEN_OFF:  return true;
        case settings::FRAMEGEN_AUTO: return caps.frameGenAuto();
        case settings::FRAMEGEN_FSR:  return caps.frameGenFsr;
        case settings::FRAMEGEN_DLSS: return caps.frameGenDlss;
        case settings::FRAMEGEN_XESS: return caps.frameGenXess;
        default:                      return false;
    }
}

/// Generated frames per rendered frame this technology can reach (1 = 2X).
int maxGeneratedFrames(int mode) {
    const GraphicsCapabilities& caps = graphicsCapabilities();
    switch (mode) {
        case settings::FRAMEGEN_DLSS: return caps.frameGenDlss ? (caps.dlssMultiFrame ? 3 : 1) : 0;
        case settings::FRAMEGEN_FSR:  return caps.frameGenFsr ? 1 : 0;
        case settings::FRAMEGEN_XESS: return caps.frameGenXess ? 2 : 0;
        default:                      return 0;   // OFF / AUTO without a technology
    }
}

bool lowLatencySupported(int mode) {
    const GraphicsCapabilities& caps = graphicsCapabilities();
    switch (mode) {
        case settings::FRAMEGEN_DLSS: return caps.frameGenDlss;   // Reflex is part of DLSS-G
        case settings::FRAMEGEN_FSR:  return caps.frameGenFsr && caps.hasAmd;  // Anti-Lag 2
        default:                      return false;
    }
}

std::string frameGenModeNote(int mode) {
    const GraphicsCapabilities& caps = graphicsCapabilities();
    switch (mode) {
        case settings::FRAMEGEN_FSR:  return caps.fsrNote;
        case settings::FRAMEGEN_DLSS: return caps.dlssNote;
        case settings::FRAMEGEN_XESS: return caps.xessNote;
        case settings::FRAMEGEN_AUTO:
            return caps.frameGenAvailable() ? std::string() : "No frame generation technology is supported here";
        default: return std::string();
    }
}

bool settingRowEnabled(const settings::SettingDef& def, const settings::GameSettings& s) {
    const int tech = effectiveFrameGenMode(s);
    if (def.key == "frame_gen") {
        // With nothing to choose (OFF only), grey the row out. A saved mode
        // that this machine cannot run stays selectable so it can be turned off.
        return graphicsCapabilities().frameGenAvailable() ||
               !frameGenModeSupported(s.frameGen);
    }
    if (def.key == "frame_gen_output")
        return tech != settings::FRAMEGEN_OFF && frameGenModeSupported(tech);
    if (def.key == "frame_gen_low_latency")
        return tech != settings::FRAMEGEN_OFF && frameGenModeSupported(tech) && lowLatencySupported(tech);
    return true;
}

bool settingOptionEnabled(const settings::SettingDef& def, int index,
                          const settings::GameSettings& s) {
    if (def.key == "render_api") {
        if (index == settings::RENDER_API_VULKAN) return graphicsCapabilities().vulkanAvailable;
        return true;
    }
    if (def.key == "frame_gen") return frameGenModeSupported(index);
    if (def.key == "frame_gen_output") {
        return index >= 0 && index + 1 <= maxGeneratedFrames(effectiveFrameGenMode(s));
    }
    return true;
}

std::string settingRowHelp(const settings::SettingDef& def, const settings::GameSettings& s) {
    if (def.key == "render_api" && def.value->i == settings::RENDER_API_VULKAN &&
        !graphicsCapabilities().vulkanAvailable) {
        return "Vulkan is unavailable here: " + graphicsCapabilities().vulkanNote +
               ". The game runs on OPENGL.";
    }
    if (def.key == "frame_gen") {
        const std::string note = frameGenModeNote(def.value->i);
        if (!note.empty()) return note;
    }
    return std::string();
}

/// Filters that grey out options this OS / GPU / build cannot run.
menu::SettingRowsOptions settingRowsOptions(const settings::GameSettings& s) {
    menu::SettingRowsOptions options;
    options.rowEnabled = [&s](const settings::SettingDef& def) { return settingRowEnabled(def, s); };
    options.optionEnabled = [&s](const settings::SettingDef& def, int index) {
        return settingOptionEnabled(def, index, s);
    };
    options.rowHelp = [&s](const settings::SettingDef& def) { return settingRowHelp(def, s); };
    return options;
}

/// Re-evaluate the FRAME GENERATION rows after MODE changed (the page is kept
/// alive while the menu is open, so its enabled flags must follow the values).
void refreshFrameGenRows(menu::Page& page, const std::vector<settings::SettingDef>& defs,
                        const settings::GameSettings& s) {
    for (menu::Row& row : page.rows) {
        if (row.kind == menu::RowKind::Separator || row.kind == menu::RowKind::Info) continue;
        if (row.id < 0 || row.id >= static_cast<int>(defs.size())) continue;
        const settings::SettingDef& def = defs[static_cast<size_t>(row.id)];
        if (def.group != settings::kFrameGenGroup) continue;
        row.enabled = settingRowEnabled(def, s);
        if (row.kind == menu::RowKind::Cycle) {
            row.optionEnabled.assign(row.options.size(), true);
            for (size_t option = 0; option < row.options.size(); ++option) {
                row.optionEnabled[option] =
                    settingOptionEnabled(def, static_cast<int>(option), s);
            }
        }
        row.help = def.help;
        const std::string help = settingRowHelp(def, s);
        if (!help.empty()) row.help = help;
    }
}
} // namespace

namespace {
/// One line of help per settings group on the SETTINGS overview.
const char* groupHelp(const std::string& group) {
    if (group == "GAMEPLAY") return "Ammo, lying down and the FPS counter";
    if (group == "VIDEO") return "Frame rate, renderer and frame generation";
    if (group == "AUDIO") return "Master, music and effects volume";
    if (group == "INTERFACE") return "Discord status";
    return "";
}
} // namespace

void Game::onSettingRowChanged() {
    // Apply right away and play a feedback blip, so a new volume can be heard.
    applySettings();
    saveSettings();
    playUiSound("ui_select");
}

void Game::openSettings() {
    // SETTINGS is an overview: one entry per group, each a sub-screen pushed
    // on the same stack, so ESC returns here with that entry still selected.
    // The groups and their order come from the settings registry; key
    // bindings (CONTROLS) and FRAME GENERATION (inside VIDEO) have own pages.
    menu::Page page("SETTINGS", "CHANGES ARE SAVED AUTOMATICALLY");
    std::vector<std::string> groups;
    for (const settings::SettingDef& def : settingDefs_) {
        if (def.value->type == settings::ValueType::Key) continue;
        if (def.group == settings::kFrameGenGroup) continue;
        if (std::find(groups.begin(), groups.end(), def.group) == groups.end()) groups.push_back(def.group);
    }
    for (const std::string& group : groups) {
        page.add(menu::action(group, [this, group]() { openSettingsGroup(group); }, groupHelp(group)));
    }
    page.add(menu::action("CONTROLS", [this]() { openControlsSettings(); },
                          "Change the keyboard and mouse bindings"));

    openMenuView(settingsMenu_, std::move(page));
    settingsMenu_.legend = {{"UP/DOWN", "SELECT"}, {"ENTER", "OPEN"}, {"ESC", "LEAVE"}};
    settingsMenu_.onClose = [this]() { closeMenuToGame(); };
}

void Game::openSettingsGroup(const std::string& group) {
    menu::SettingRowsOptions options = settingRowsOptions(gameSettings_);
    options.onlyGroup = group;
    options.afterGroup = [this](menu::Page& page, const std::string& done) {
        if (done != "VIDEO") return;
        const GraphicsCapabilities& caps = graphicsCapabilities();
        page.add(menu::info("ACTIVE RENDERER", activeRenderApiName(renderer),
                            "Running now; a RENDERER change applies after a restart"));
        const std::string activeApi = activeRenderApiName(renderer);
        if (!caps.vulkanAvailable) {
            page.add(menu::info("VULKAN", "UNAVAILABLE", caps.vulkanNote));
        } else if (vulkanFallback_) {
            page.add(menu::info("VULKAN", "FAILED",
                                "Vulkan is available but could not start; the game is running on OPENGL"));
        } else if (!renderApiForcedByEnv_) {
            const bool selectedVulkan = gameSettings_.renderApi == settings::RENDER_API_VULKAN;
            if (selectedVulkan != (activeApi == "VULKAN")) {
                page.add(menu::info("VULKAN", "RESTART",
                                    "The RENDERER change applies after restarting the game"));
            }
        }
        page.add(menu::action(settings::kFrameGenGroup, [this]() { openFrameGenSettings(); },
                              "DLSS, FSR and XESS frame generation options"));
        if (!caps.frameGenAvailable()) {
            page.rows.back().value = "NOT SUPPORTED";
            page.rows.back().help = "No frame generation technology runs on this OS and GPU";
        }
    };
    menu::Page page(group, "CHANGES ARE SAVED AUTOMATICALLY");
    menu::appendSettingRows(page, settingDefs_, [this]() { onSettingRowChanged(); }, options);
    menu::push(settingsMenu_, std::move(page));
    settingsMenu_.legend = {{"UP/DOWN", "SELECT"}, {"ENTER", "CHANGE"},
                            {"LEFT/RIGHT", "ADJUST"}, {"ESC", "BACK"}};
}

void Game::refreshFrameGenStatus() {
    // A MODE change takes effect with the next frame (FSR swaps the
    // swapchain), so the ACTIVE row and the enabled options are refreshed
    // every frame while visible.
    menu::Page* page = settingsMenu_.stack.current();
    if (!page || page->title != settings::kFrameGenGroup) return;
    refreshFrameGenRows(*page, settingDefs_, gameSettings_);
    const FrameGenStatus status = renderer.frameGenerationStatus();
    std::string active = status.active.empty() ? std::string("OFF") : status.active;
    for (char& c : active) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (menu::Row& row : page->rows) {
        if (row.kind != menu::RowKind::Info || row.label != "ACTIVE") continue;
        row.value = active;
        row.help = !status.note.empty() ? status.note
                 : (active == "OFF" ? std::string("Frame generation is off")
                                    : std::string("Frame generation running now"));
    }
}

void Game::openControlsSettings() {
    // Built fresh on every open: bindings may have changed since. The
    // per-class ability keys live on their own sub-page (AGENT ABILITIES), so
    // this list stays about movement / combat / interface.
    menu::Page controls = menu::buildControlsPage(
        settingDefs_, [this]() { saveSettings(); refreshSettingsKeyCaps(); },
        settings::kAgentAbilityGroup);
    controls.add(menu::separator("ACTIONS"));
    controls.add(menu::action("AGENT ABILITIES", [this]() { openAgentAbilitiesSettings(); },
                              "Bind the signature ability of each class (scout drone, airstrike, ...)"));
    controls.add(menu::action("RESET BINDINGS", [this]() { resetBindingsToDefaults(); },
                              "Restore the default key bindings"));
    menu::push(settingsMenu_, std::move(controls));
    settingsMenu_.legend = {{"ENTER", "REBIND"}, {"R", "DEFAULTS"}, {"ESC", "BACK"}};
}

void Game::openAgentAbilitiesSettings() {
    menu::Page page = menu::buildAgentAbilitiesPage(
        settingDefs_, [this]() { saveSettings(); refreshSettingsKeyCaps(); });
    menu::push(settingsMenu_, std::move(page));
    settingsMenu_.legend = {{"ENTER", "REBIND"}, {"R", "DEFAULTS"}, {"ESC", "BACK"}};
}

void Game::refreshSettingsKeyCaps() {
    menu::Page* page = settingsMenu_.stack.current();
    if (!page) return;
    for (menu::Row& row : page->rows) {
        if (row.kind != menu::RowKind::Keybind) continue;
        for (const settings::SettingDef& def : settingDefs_) {
            if (def.label == row.label && def.value->type == settings::ValueType::Key) {
                row.code = def.value->i;
                break;
            }
        }
    }
}

void Game::openFrameGenSettings() {
    const GraphicsCapabilities& caps = graphicsCapabilities();
    menu::Page page = menu::buildFrameGenPage(settingDefs_,
                                              [this]() { onSettingRowChanged(); },
                                              settingRowsOptions(gameSettings_));

    // What runs right now and, when nothing does, why (renderer, GPU, files).
    const std::string api = activeRenderApiName(renderer);
    std::string supported;
    auto addSupported = [&supported](const char* name) {
        if (!supported.empty()) supported += " + ";
        supported += name;
    };
    if (caps.frameGenDlss) addSupported("DLSS");
    if (caps.frameGenFsr) addSupported("FSR");
    if (caps.frameGenXess) addSupported("XESS");
    if (supported.empty()) supported = "NONE";

    page.add(menu::separator("STATUS"));
    page.add(menu::info("RENDERER", api, "Graphics API the game is running on"));
    page.add(menu::info("PLATFORM", caps.os,
                        "Frame generation support depends on the OS and GPU"));
    page.add(menu::info("SUPPORT", supported,
                        supported == "NONE"
                            ? "No frame generation technology is available on this system"
                            : "Technologies this OS and GPU can run"));
    page.add(menu::info("VULKAN", caps.vulkanAvailable ? "AVAILABLE" : "UNAVAILABLE",
                        caps.vulkanNote));
    page.add(menu::info("ACTIVE", "", ""));   // filled by refreshFrameGenStatus()

    menu::push(settingsMenu_, std::move(page));
    refreshFrameGenStatus();
    settingsMenu_.legend = {{"UP/DOWN", "SELECT"}, {"LEFT/RIGHT", "ADJUST"}, {"ESC", "BACK"}};
}

void Game::resetBindingsToDefaults() {
    const settings::GameSettings defaults;
    gameSettings_.bindForward  = defaults.bindForward;
    gameSettings_.bindBackward = defaults.bindBackward;
    gameSettings_.bindLeft     = defaults.bindLeft;
    gameSettings_.bindRight    = defaults.bindRight;
    gameSettings_.bindJump     = defaults.bindJump;
    gameSettings_.bindSprint   = defaults.bindSprint;
    gameSettings_.bindSneak    = defaults.bindSneak;
    gameSettings_.bindProne    = defaults.bindProne;
    gameSettings_.bindShoot    = defaults.bindShoot;
    gameSettings_.bindScope    = defaults.bindScope;
    gameSettings_.bindInspect  = defaults.bindInspect;
    gameSettings_.bindBuy      = defaults.bindBuy;
    gameSettings_.bindRole     = defaults.bindRole;
    gameSettings_.bindSecondaryAbility = defaults.bindSecondaryAbility;
    gameSettings_.bindConsole  = defaults.bindConsole;
    gameSettings_.bindDrop     = defaults.bindDrop;
    gameSettings_.bindPickup   = defaults.bindPickup;
    gameSettings_.bindWeapon1  = defaults.bindWeapon1;
    gameSettings_.bindWeapon2  = defaults.bindWeapon2;
    gameSettings_.bindWeapon3  = defaults.bindWeapon3;
    gameSettings_.bindWeapon4  = defaults.bindWeapon4;
    gameSettings_.bindWeapon5  = defaults.bindWeapon5;
    gameSettings_.bindGrenade  = defaults.bindGrenade;
    gameSettings_.bindUse      = defaults.bindUse;
    gameSettings_.bindUnstuck  = defaults.bindUnstuck;
    gameSettings_.bindMenu     = defaults.bindMenu;
    for (int role = 0; role < roles::COUNT; ++role) {
        gameSettings_.bindAgentAbility[role] = defaults.bindAgentAbility[role];
    }

    // Registry first, then the key caps, so the page shows the defaults too.
    settings::syncSettingDefs(gameSettings_, settingDefs_);
    refreshSettingsKeyCaps();
    applySettings();
    saveSettings();
}

// ---------------------------------------------------------------------------
// Map selection
// ---------------------------------------------------------------------------

std::string Game::playerDisplayName() const {
    const std::string discordName = discord_presence::username();
    return discordName.empty() ? std::string("playerX") : discordName;
}

void Game::openMapSelection() {
    // NEW GAME starts with the mode cards; each card moves on to match length
    // (skipped for Undead) and then the map list. Leaving the setup screen
    // ends our lobby membership; the map list then shows the setups other
    // players are waiting in.
    leaveLobby();
    clearMapPreview();
    menu::Page page = buildGameModeSelectPage();
    openMenuView(mapMenu_, std::move(page));
    mapMenu_.legend = {{"ARROWS", "SELECT"}, {"ENTER", "CHOOSE"}, {"ESC", "LEAVE"}};
    mapMenu_.onClose = [this]() { closeMenuToGame(); };
}

menu::Page Game::buildGameModeSelectPage() {
    menu::Page page("NEW GAME", "CHOOSE A GAME MODE");

    auto chooseMode = [this](GameMode mode) {
        currentGameMode = mode;
        // Dropping out of a round mode must clear the bomb sites/planted bomb
        // immediately, even if the current map is not reloaded.
        refreshBombSitesForMode();
        if (mode == UNDEAD) {
            // Undead has no FREE PLAY / SWIFT / NORMAL match-length step.
            matchFormat_ = MATCH_FREE_PLAY;
            pushMapSelectionPage();
            return;
        }
        menu::push(mapMenu_, buildMatchFormatPage());
        mapMenu_.legend = {{"ARROWS", "SELECT"}, {"ENTER", "CHOOSE"}, {"ESC", "BACK"}};
    };

    page.cardColumns = 2;
    page.add(menu::card("DEATHMATCH", menu::Icon::Crosshair,
                        "FREE-FOR-ALL. EVERY PLAYER FOR THEMSELVES.",
                        [chooseMode]() { chooseMode(DEATHMATCH); },
                        currentGameMode == DEATHMATCH,
                        "Free-for-all deathmatch"));
    page.add(menu::card("TEAM DEATHMATCH", menu::Icon::Team,
                        "TWO TEAMS. HIGHEST TEAM SCORE WINS.",
                        [chooseMode]() { chooseMode(TEAM_VS_TEAM); },
                        currentGameMode == TEAM_VS_TEAM,
                        "Two teams fight for the highest team score"));
    page.add(menu::card("BOMB DEFUSAL", menu::Icon::Bomb,
                        "PLANT THE BOMB OR DEFEND THE SITES.",
                        [chooseMode]() { chooseMode(BOMB_DEFUSAL); },
                        currentGameMode == BOMB_DEFUSAL,
                        "Round-based bomb plant and defusal"));
    page.add(menu::card("UNDEAD", menu::Icon::Skull,
                        "SURVIVE ENDLESS WAVES OF THE UNDEAD.",
                        [chooseMode]() { chooseMode(UNDEAD); },
                        currentGameMode == UNDEAD,
                        "Solo or co-op survival against endless undead waves"));

    page.add(menu::separator("ROLES"));
    page.add(menu::toggle("ROLES", gameSettings_.roleSelect,
                          [this](bool on) {
                              gameSettings_.roleSelect = on;
                              saveSettings();
                          },
                          "Class pick before rounds; unique per team in team modes"));

    int enabledRoles = 0;
    for (int role = roles::RADIO_OPERATOR; role < roles::COUNT; ++role) {
        if (roleAllowed(role)) ++enabledRoles;
    }
    page.add(menu::info("ENABLED CLASSES",
                        std::to_string(enabledRoles) + "/" +
                            std::to_string(roles::COUNT - 1),
                        "Turn individual classes on/off in SETTINGS > ROLES"));
    return page;
}

menu::Page Game::buildMatchFormatPage() {
    menu::Page page("MATCH LENGTH", "CHOOSE HOW LONG MATCHES LAST");

    auto chooseFormat = [this](MatchFormat format) {
        matchFormat_ = format;
        pushMapSelectionPage();
    };

    page.cardColumns = 3;
    page.add(menu::card("FREE PLAY", menu::Icon::Infinity,
                        "ENDLESS SESSION. NO SCORE OR TIME LIMIT.",
                        [chooseFormat]() { chooseFormat(MATCH_FREE_PLAY); },
                        matchFormat_ == MATCH_FREE_PLAY,
                        "Endless free play session"));
    page.add(menu::card("SWIFT", menu::Icon::Bolt,
                        "SHORT MATCH. FIRST TO 7 ROUNDS / 25 KILLS.",
                        [chooseFormat]() { chooseFormat(MATCH_SWIFT); },
                        matchFormat_ == MATCH_SWIFT,
                        "Short match: first to 7 rounds or 25 kills"));
    page.add(menu::card("NORMAL", menu::Icon::Shield,
                        "FULL MATCH. FIRST TO 13 ROUNDS / 50 KILLS.",
                        [chooseFormat]() { chooseFormat(MATCH_NORMAL); },
                        matchFormat_ == MATCH_NORMAL,
                        "Standard match: first to 13 rounds or 50 kills"));
    return page;
}

void Game::pushMapSelectionPage() {
    menu::push(mapMenu_, buildMapSelectionPage());
    mapMenu_.legend = {{"UP/DOWN", "MAP"}, {"ENTER", "PLAY"}, {"ESC", "BACK"}};
}

void Game::openMapSelectionPage() {
    // Reached from MATCH SETUP "BACK" / "RETURN TO MAP SELECTION": rebuild
    // the same NEW GAME stack so ESC walks back through match length and
    // game mode before leaving the flow.
    leaveLobby();
    clearMapPreview();
    menu::Page root = buildGameModeSelectPage();
    openMenuView(mapMenu_, std::move(root));
    if (currentGameMode != UNDEAD) {
        menu::push(mapMenu_, buildMatchFormatPage());
    }
    menu::push(mapMenu_, buildMapSelectionPage());
    mapMenu_.legend = {{"UP/DOWN", "MAP"}, {"ENTER", "PLAY"}, {"ESC", "BACK"}};
    mapMenu_.onClose = [this]() { closeMenuToGame(); };
}

menu::Page Game::buildMapSelectionPage() {
    static const char* const kModeNames[] = {"DEATHMATCH", "TEAM DEATHMATCH",
                                             "BOMB DEFUSAL", "UNDEAD"};

    menu::Page page("SELECT MAP", "CHOOSE A MAP");
    page.coverPreview = true;
    // Open match setups come first: they are the "join a friend" entries.
    page.add(menu::separator("OPEN MATCH SETUPS"));
    bool anyLobby = false;
    for (size_t i = 0; i < mapFiles.size(); ++i) {
        const LobbyView* lobby = findLobby(mapFiles[i]);
        if (!lobby || lobby->empty()) continue;
        anyLobby = true;
        const int mode = std::max(0, std::min(3, lobby->gameMode));
        const int format = std::max(0, std::min(2, lobby->matchFormat));
        const int botsA = lobby->botsTeamA;
        const int botsB = lobby->botsTeamB;
        const int ready = lobby->readyCount;
        const int total = static_cast<int>(lobby->players.size());
        const std::string mapFile = mapFiles[i];
        page.add(menu::action(mapDisplayNames[i], [this, i, mapFile, mode, format,
                                                  botsA, botsB]() {
            currentGameMode = static_cast<GameMode>(mode);
            matchFormat_ = static_cast<MatchFormat>(format);
            botSetupTeamA_ = botsA;
            botSetupTeamB_ = botsB;
            botSetupBots_ = botsA + botsB;
            mapSelection = static_cast<int>(i);
            startSelectedMap(mapFile);
        }, "Join this open match setup", static_cast<int>(i)));
        page.rows.back().value = std::string(kModeNames[mode]) + "   " +
                                 std::to_string(ready) + "/" + std::to_string(total) +
                                 " READY";
        std::string teamA;
        std::string teamB;
        std::string everyone;
        for (const LobbyPlayerView& player : lobby->players) {
            const std::string item = player.name + (player.ready ? "*" : "");
            if (lobby->gameMode >= 1) {
                std::string& target = (player.team == 0) ? teamA : teamB;
                if (!target.empty()) target += "  ";
                target += item;
            }
            everyone += (everyone.empty() ? "" : ", ") + item;
        }
        if (lobby->gameMode >= 1) {
            page.rows.back().help = "Team A: " + (teamA.empty() ? std::string("-") : teamA) +
                                    "   |   Team B: " + (teamB.empty() ? std::string("-") : teamB) +
                                    "   (* = ready)";
        } else {
            page.rows.back().help = "Players: " + everyone + "   (* = ready)";
        }
    }
    if (!anyLobby) {
        page.add(menu::info("NO OPEN MATCH SETUPS", "",
                            "Pick a map below to create one for other players"));
    }

    page.add(menu::separator("MAPS"));
    for (size_t i = 0; i < mapDisplayNames.size(); ++i) {
        const LobbyView* lobby = findLobby(mapFiles[i]);
        const bool hasLobby = lobby && !lobby->empty();
        const int mode = hasLobby ? std::max(0, std::min(3, lobby->gameMode))
                                  : static_cast<int>(currentGameMode);
        const int format = hasLobby ? std::max(0, std::min(2, lobby->matchFormat))
                                    : static_cast<int>(matchFormat_);
        const int botsA = hasLobby ? lobby->botsTeamA : botSetupTeamA_;
        const int botsB = hasLobby ? lobby->botsTeamB : botSetupTeamB_;
        const std::string mapFile = mapFiles[i];
        page.add(menu::action(mapDisplayNames[i], [this, i, mapFile, hasLobby,
                                                  mode, format, botsA, botsB]() {
            if (hasLobby) {
                currentGameMode = static_cast<GameMode>(mode);
                matchFormat_ = static_cast<MatchFormat>(format);
                botSetupTeamA_ = botsA;
                botSetupTeamB_ = botsB;
                botSetupBots_ = botsA + botsB;
            }
            mapSelection = static_cast<int>(i);
            startSelectedMap(mapFile);
        }, hasLobby ? "Join the open setup on this map"
                    : "Create a match setup on this map", static_cast<int>(i)));
        if (hasLobby) {
            page.rows.back().value = "SETUP " + std::to_string(lobby->readyCount) + "/" +
                                     std::to_string(lobby->players.size()) + " READY";
        } else if (isConnectedToServer() && i < mapPlayerCounts.size() &&
                   mapPlayerCounts[i] > 0) {
            page.rows.back().value = std::to_string(mapPlayerCounts[i]) + " PLAYING";
        }
    }

    return page;
}

void Game::refreshMapSelectionRows() {
    // Only the map page has live lobby/player counts. While the NEW GAME mode
    // page is showing, there is nothing to rebuild here.
    menu::Page* current = mapMenu_.stack.current();
    if (!current || current->title != "SELECT MAP") return;
    const int previousSelection = mapMenu_.stack.selection();
    menu::replaceCurrent(mapMenu_, buildMapSelectionPage());
    if (previousSelection >= 0) {
        mapMenu_.stack.setSelection(previousSelection);
    }
}

// ---------------------------------------------------------------------------
// Map-selection cover preview
// ---------------------------------------------------------------------------

void Game::restoreWorldAfterPreview() {
    if (!previewWorldInstalled_) return;
    previewWorldInstalled_ = false;
    if (!currentMap) return;
    renderer.setThermalWorld(thermalWorldActive_);
    renderer.refreshTextures(currentMap);
    renderer.buildWorld(currentMap);
}

void Game::clearMapPreview() {
    previewMapLoader_.cancel();
    previewRequestedFile_.clear();
    restoreWorldAfterPreview();
    previewMap_.reset();
    previewLoadedFile_.clear();
}

void Game::updateMapPreview() {
    // Collect a finished preview load first (MapLoader::pollFinished clears
    // the loading flag, so it must run while isLoading() is still true).
    if (previewMapLoader_.isLoading()) {
        std::unique_ptr<Map> loaded = previewMapLoader_.pollFinished();
        if (loaded) {
            previewMap_ = std::move(loaded);
            previewLoadedFile_ = previewRequestedFile_;
        }
    }

    const menu::Page* page = (gameState == MAP_SELECTION)
                                 ? mapMenu_.stack.current()
                                 : nullptr;
    const bool want = page && page->coverPreview;

    if (!want) {
        if (!previewRequestedFile_.empty()) {
            previewMapLoader_.cancel();
            previewRequestedFile_.clear();
        }
        restoreWorldAfterPreview();
        return;
    }

    int mapIndex = -1;
    const int selected = mapMenu_.stack.selection();
    if (page && selected >= 0 && selected < static_cast<int>(page->rows.size())) {
        const menu::Row& row = page->rows[static_cast<size_t>(selected)];
        if (row.id >= 0 && row.id < static_cast<int>(mapFiles.size())) mapIndex = row.id;
    }
    if (mapIndex < 0) {
        if (!previewRequestedFile_.empty()) {
            previewMapLoader_.cancel();
            previewRequestedFile_.clear();
        }
        restoreWorldAfterPreview();
        return;
    }

    const std::string& file = mapFiles[static_cast<size_t>(mapIndex)];
    if (file != previewRequestedFile_) {
        previewMapLoader_.start(file);
        previewRequestedFile_ = file;
        // While the new preview loads, put the real map back rather than
        // leaving the previous map's cover behind the list.
        restoreWorldAfterPreview();
    }

    if (previewMap_ && previewLoadedFile_ == file) {
        if (!previewWorldInstalled_) {
            renderer.setThermalWorld(false);
            renderer.refreshTextures(previewMap_.get());
            renderer.buildWorld(previewMap_.get());
            renderer.markCameraCut();
            previewWorldInstalled_ = true;
        }
    }
}

// ---------------------------------------------------------------------------
// Starting a map
// ---------------------------------------------------------------------------

void Game::startSelectedMap(const std::string& mapFile) {
    // Choosing a map opens the pre-match team / bot setup. The map is only
    // loaded and the match started from that screen (see beginMatch()).
    pendingMapFile_ = mapFile;
    lobbyReady_ = false;
    openTeamSetup();
    gameState = TEAM_SETUP;
}

void Game::startMatchNow(const std::string& mapFile) {
    clearMapPreview();
    static const char* const kModeNames[] = {"Deathmatch", "Team Deathmatch",
                                             "Bomb Defusal", "Undead"};
    // Undead now runs co-operatively online: the lowest-id human on the map
    // hosts the wave/enemy simulation and snapshots it to the other players.
    if (currentGameMode == UNDEAD && networkClient && networkClient->isConnected()) {
        std::cout << "Starting co-op Undead on " << mapFile << std::endl;
    }
    const int modeIndex = static_cast<int>(currentGameMode);
    std::cout << "Loading " << mapFile << " with game mode "
              << kModeNames[(modeIndex >= 0 && modeIndex < 4) ? modeIndex : 0] << "..." << std::endl;

    // Tell the server (if any) and drop remote players from the old map.
    if (networkClient && networkClient->isConnected()) {
        networkClient->sendMapChange(mapFile);
        // After the map change the server sees the new map name, so a fresh
        // lobby request resets that map's scoreboard (not the previous one).
        // publishLobby is false: the server already started this match.
        sendLobbySetup(true, false);
        // A fresh bomb match needs an explicit first round on the server; an
        // ongoing match would otherwise still be waiting for a round start.
        if (currentGameMode == BOMB_DEFUSAL) {
            networkClient->sendRoundStart(static_cast<uint8_t>(currentGameMode),
                                          static_cast<uint8_t>(attackingTeam & 1),
                                          static_cast<uint8_t>(matchFormat_), true);
        }
        for (int i = 0; i < MAX_REMOTE_PLAYERS; i++) {
            remotePlayers[i].active         = false;
            remotePlayers[i].id             = 0;
            remotePlayers[i].position       = glm::vec3(0.0f);
            remotePlayers[i].renderPosition = glm::vec3(0.0f);
            remotePlayers[i].velocity       = glm::vec3(0.0f);
            remotePlayers[i].yaw            = 0.0f;
            remotePlayers[i].pitch          = 0.0f;
            remotePlayers[i].health         = 0.0f;
            remotePlayers[i].isDead         = true;
            remotePlayers[i].stance         = 0;
            remotePlayers[i].stateSequence  = 0;
        }
        playerCount = 1;
    }

    // Loads on a worker thread when possible; the menu stays responsive and
    // the map is swapped in by pollMapLoad() once ready.
    requestMapLoad(mapFile);

    menuJustEntered = true;
    gameInProgress_ = true;
    gameState = PLAYING;
    playUiSound("round_start");
    capturePlayCursor(true);
}

// ---------------------------------------------------------------------------
// Pre-match team / bot setup
// ---------------------------------------------------------------------------

void Game::openTeamSetup() {
    menuJustEntered = true;   // ignore the ENTER that selected the map
    sendLobbySetup();         // ask the server for its current pool / limits
    refreshTeamSetupRows();
    teamMenu_.legend = {{"UP/DOWN", "SELECT"}, {"LEFT/RIGHT", "CHANGE"},
                        {"ENTER", "START"}, {"ESC", "BACK"}};
    teamMenu_.onClose = [this]() {
        openMapSelectionPage();
        gameState = MAP_SELECTION;
    };
}

void Game::refreshTeamSetupRows() {
    static const char* const kModeNames[] = {"DEATHMATCH", "TEAM DEATHMATCH",
                                             "BOMB DEFUSAL", "UNDEAD"};
    static const char* const kFormatNames[] = {"FREE PLAY", "NORMAL", "SWIFT"};

    const bool online = isConnectedToServer();
    const bool teamMode = matchUsesTeamScore();
    const std::string mapLabel = pendingMapFile_.empty()
        ? std::string("SELECT A MAP")
        : formatMapDisplayName(pendingMapFile_);
    const std::string subtitle = mapLabel + "   " +
        kModeNames[static_cast<int>(currentGameMode) % 4] + "   " +
        kFormatNames[static_cast<int>(matchFormat_) % 3];
    menu::Page page("MATCH SETUP", subtitle);
    const int previousSelection = teamMenu_.stack.selection();

    const LobbyView* lobby = online ? findLobby(pendingMapFile_) : nullptr;
    const uint32_t selfId = networkClient ? networkClient->getClientId() : 0;
    const std::string localName = playerDisplayName();

    // The ready control lives at the top so it never scrolls out of reach.
    page.add(menu::separator("LOBBY"));
    if (online) {
        const int humans = lobby ? static_cast<int>(lobby->players.size()) : 1;
        const int ready = lobby ? lobby->readyCount : (lobbyReady_ ? 1 : 0);
        page.add(menu::info("PLAYERS", std::to_string(ready) + "/" +
                                        std::to_string(humans) + " READY",
                            "Every player in this setup must press READY"));
        menu::Row readyRow = menu::toggle("READY", lobbyReady_,
            [this](bool on) {
                lobbyReady_ = on;
                sendLobbySetup();
                refreshTeamSetupRows();
            },
            "Press READY when the setup is final");
        readyRow.onText = "READY";
        readyRow.offText = "WAITING";
        readyRow.value = lobbyReady_ ? "READY" : "WAITING";
        page.add(std::move(readyRow));
    } else {
        page.add(menu::action("START MATCH", [this]() { beginMatch(); },
                              "Load the map and start playing"));
    }

    if (teamMode) {
        // Keep the displayed roster and the counters in sync before building
        // either. Deathmatch has no sides, so only the team modes show this.
        if (online) {
            const int pool = std::max(0, serverBotPool_);
            botSetupTeamA_ = std::max(0, std::min(botSetupTeamA_, pool));
            botSetupTeamB_ = std::max(0, std::min(botSetupTeamB_, pool - botSetupTeamA_));
        } else {
            constexpr int kMaxPerTeam = 8;
            botSetupTeamA_ = std::max(0, std::min(botSetupTeamA_, kMaxPerTeam));
            botSetupTeamB_ = std::max(0, std::min(botSetupTeamB_, kMaxPerTeam));
        }
        botSetupBots_ = botSetupTeamA_ + botSetupTeamB_;

        appendTeamRoster(page, lobby, localName, selfId, lobbyReady_, online,
                         playerTeam & 1, botSetupTeamA_, botSetupTeamB_);

        page.add(menu::separator("YOUR TEAM"));
        page.add(menu::cycle("TEAM", {"TEAM A", "TEAM B"}, playerTeam & 1,
                             [this](int index) {
                                 playerTeam = index & 1;
                                 lobbyReady_ = false;
                                 sendLobbySetup();
                                 refreshTeamSetupRows();
                             },
                             "Switch sides before the match starts"));
    } else {
        appendLobbyPlayers(page, lobby, localName, selfId, lobbyReady_, online);
    }

    if (isUndeadMode()) {
        page.add(menu::separator("UNDEAD"));
        page.add(menu::info("HOSTILE FORCE",
                            "ENDLESS WAVES - 19 UNDEAD KINDS AND BOSSES",
                            "Survive, earn money and order gear by cargo drop"));
        if (online) {
            page.add(menu::info("CO-OP SURVIVAL",
                                "THE LOWEST-ID PLAYER HOSTS THE HORDE",
                                "All players in this lobby share the same waves"));
        }
    } else {
    page.add(menu::separator("BOTS"));
    if (online) {
        const int pool = std::max(0, serverBotPool_);
        page.add(menu::info("SERVER BOT POOL", std::to_string(pool)));
        if (teamMode) {
            page.add(menu::cycle("TEAM A BOTS", buildCountOptions(pool), botSetupTeamA_,
                                 [this, pool](int index) {
                                     botSetupTeamA_ = index;
                                     // Never allocate more than the server owns.
                                     botSetupTeamB_ = std::min(botSetupTeamB_, pool - index);
                                     botSetupBots_ = botSetupTeamA_ + botSetupTeamB_;
                                     lobbyReady_ = false;
                                     sendLobbySetup();
                                     refreshTeamSetupRows();
                                 },
                                 "Bots assigned to Team A"));
            page.add(menu::cycle("TEAM B BOTS", buildCountOptions(pool), botSetupTeamB_,
                                 [this, pool](int index) {
                                     botSetupTeamB_ = index;
                                     botSetupTeamA_ = std::min(botSetupTeamA_, pool - index);
                                     botSetupBots_ = botSetupTeamA_ + botSetupTeamB_;
                                     lobbyReady_ = false;
                                     sendLobbySetup();
                                     refreshTeamSetupRows();
                                 },
                                 "Bots assigned to Team B"));
        } else {
            botSetupBots_ = std::max(0, std::min(botSetupBots_, pool));
            page.add(menu::cycle("BOTS", buildCountOptions(pool), botSetupBots_,
                                 [this](int index) {
                                     botSetupBots_ = index;
                                     lobbyReady_ = false;
                                     sendLobbySetup();
                                 },
                                 "Bots in this deathmatch"));
        }
        int maxAccuracy = serverBotMaxAccuracy_ > 0 ? serverBotMaxAccuracy_ : 100;
        maxAccuracy = (maxAccuracy / 10) * 10;
        if (maxAccuracy < 10) maxAccuracy = 10;
        if (botSetupAccuracy_ > maxAccuracy) botSetupAccuracy_ = maxAccuracy;
        page.add(menu::cycle("BOT STRENGTH", buildAccuracyOptions(maxAccuracy),
                             std::max(0, botSetupAccuracy_ / 10 - 1),
                             [this, maxAccuracy](int index) {
                                 botSetupAccuracy_ = (index + 1) * 10;
                                 (void)maxAccuracy;
                                 lobbyReady_ = false;
                                 sendLobbySetup();
                             },
                             "Bots cannot exceed the server's accuracy setting"));
    } else {
        constexpr int kMaxPerTeam = 8;
        constexpr int kMaxBots = 16;
        if (teamMode) {
            page.add(menu::cycle("TEAM A BOTS", buildCountOptions(kMaxPerTeam), botSetupTeamA_,
                                 [this](int index) {
                                     botSetupTeamA_ = index;
                                     botSetupBots_ = botSetupTeamA_ + botSetupTeamB_;
                                 },
                                 "Single-player bots on Team A"));
            page.add(menu::cycle("TEAM B BOTS", buildCountOptions(kMaxPerTeam), botSetupTeamB_,
                                 [this](int index) {
                                     botSetupTeamB_ = index;
                                     botSetupBots_ = botSetupTeamA_ + botSetupTeamB_;
                                 },
                                 "Single-player bots on Team B"));
        } else {
            botSetupBots_ = std::max(0, std::min(botSetupBots_, kMaxBots));
            page.add(menu::cycle("BOTS", buildCountOptions(kMaxBots), botSetupBots_,
                                 [this](int index) { botSetupBots_ = index; },
                                 "Single-player bots in this deathmatch"));
        }
        page.add(menu::cycle("BOT STRENGTH", buildAccuracyOptions(100),
                             std::max(0, botSetupAccuracy_ / 10 - 1),
                             [this](int index) { botSetupAccuracy_ = (index + 1) * 10; },
                             "Per-bot aim accuracy (single player has no server cap)"));
    }

    }

    page.add(menu::separator("ACTIONS"));
    page.add(menu::action("BACK", [this]() {
        openMapSelectionPage();
        gameState = MAP_SELECTION;
    }, "Return to map selection"));

    teamMenu_.legend.clear();
    teamMenu_.legend.push_back({"UP/DOWN", "SELECT"});
    teamMenu_.legend.push_back({"LEFT/RIGHT", "CHANGE"});
    teamMenu_.legend.push_back({"ENTER", online ? "READY" : "START"});
    teamMenu_.legend.push_back({"ESC", "BACK"});

    menu::replaceCurrent(teamMenu_, std::move(page));
    if (previousSelection >= 0) teamMenu_.stack.setSelection(previousSelection);
}

void Game::sendLobbySetup(bool freshMatch, bool publishLobby) {
    if (!networkClient || !networkClient->isConnected()) return;

    // Keep the roster name current even if Discord connected after the session
    // was established.
    networkClient->setPlayerName(playerDisplayName());
    // Undead is a co-op survival mode: no PvP bots take part in the lobby.
    const int botsA = isUndeadMode() ? 0 : setupBotsTeamA();
    const int botsB = isUndeadMode() ? 0 : setupBotsTeamB();
    networkClient->sendLobbySetup(
        static_cast<uint8_t>(playerTeam & 1),
        static_cast<uint8_t>(botsA),
        static_cast<uint8_t>(botsB),
        static_cast<uint8_t>(std::max(0, std::min(100, botSetupAccuracy_))),
        static_cast<uint8_t>(matchFormat_), freshMatch, pendingMapFile_,
        static_cast<uint8_t>(currentGameMode),
        publishLobby && lobbyReady_, publishLobby);
}

void Game::leaveLobby() {
    if (lobbyReady_) lobbyReady_ = false;
    if (!networkClient || !networkClient->isConnected()) return;
    sendLobbySetup(false, false);
}

void Game::beginMatch() {
    if (isConnectedToServer()) {
        // Online matches start through the lobby: every player must press
        // READY, then the server tells all of them to load the map together.
        lobbyReady_ = !lobbyReady_;
        sendLobbySetup();
        refreshTeamSetupRows();
        return;
    }

    sendLobbySetup();
    localBotsPending_ = !isUndeadMode() &&
                        (setupBotsTeamA() > 0 || setupBotsTeamB() > 0);
    if (!localBotsPending_) stopLocalBots();
    startMatchNow(pendingMapFile_);
}

void Game::applyLobbyState(uint8_t /*team*/, uint8_t pool, uint8_t botsA,
                           uint8_t botsB, uint8_t accuracy, uint8_t maxAccuracy,
                           uint8_t matchFormat) {
    serverBotPool_ = pool;
    serverBotMaxAccuracy_ = maxAccuracy > 0 ? maxAccuracy : 100;
    if (matchUsesTeamScore()) {
        botSetupTeamA_ = std::min<int>(botsA, pool);
        botSetupTeamB_ = std::min<int>(botsB, std::max(0, pool - botSetupTeamA_));
        botSetupBots_ = botSetupTeamA_ + botSetupTeamB_;
    } else {
        // Deathmatch has a single pool. Keep the remembered team split for a
        // later team match, but show the server's total here.
        botSetupBots_ = std::min<int>(botsA + botsB, pool);
    }
    if (accuracy > 0) botSetupAccuracy_ = std::min<int>(accuracy, serverBotMaxAccuracy_);
    (void)matchFormat;   // the local map-menu choice drives this client's match
    lobbyDirty_ = true;
}

// ---------------------------------------------------------------------------
// Settings persistence
// ---------------------------------------------------------------------------

bool Game::saveSettings() {
    settings::SettingsFile file(settings::defaultSettingsPath());
    const bool ok = file.save(settingDefs_);
    if (ok) rememberSettingsText();
    return ok;
}

void Game::rememberSettingsText() {
    settingFileText_.clear();
    for (const settings::SettingDef& def : settingDefs_) {
        settingFileText_.push_back(settings::serializeValue(def));
    }
}

void Game::applySettings() {
    gameSettings_.maxFps = std::max(0, std::min(gameSettings_.maxFps, 1000));
    gameSettings_.performance = std::max(0, std::min(gameSettings_.performance, 2));

    // Mirror into the engine members the rest of the game uses.
    showFps = gameSettings_.showFps;
    maxFps = gameSettings_.maxFps;
    vsyncEnabled = gameSettings_.vsync;
    setPerformanceLevel(gameSettings_.performance);
    renderer.setVsync(vsyncEnabled);

    // Frame generation (FRAME GENERATION page); the renderer decides what can
    // run and reports it back (see openFrameGenSettings).
    {
        FrameGenSettings fg;
        switch (gameSettings_.frameGen) {
            case settings::FRAMEGEN_AUTO: fg.tech = FrameGenTech::Auto; break;
            case settings::FRAMEGEN_FSR:  fg.tech = FrameGenTech::FSR;  break;
            case settings::FRAMEGEN_DLSS: fg.tech = FrameGenTech::DLSS; break;
            case settings::FRAMEGEN_XESS: fg.tech = FrameGenTech::XeSS; break;
            default:                      fg.tech = FrameGenTech::Off;  break;
        }
        fg.generatedFrames = gameSettings_.frameGenOutput + 1;
        fg.lowLatency = gameSettings_.frameGenLowLatency;
        renderer.setFrameGeneration(fg);
    }

    // Infinite ammo is read from the game member by the gameplay code, and
    // mirrored into every weapon (their own canShoot()/shoot() check is what
    // stops ammo loss). Do not guard this with "value changed": weapons are
    // created after loadSettings(), so grenades/flashbangs used to stay on
    // their finite count while the HUD showed INF. Economic modes force it off.
    refreshWeaponInfiniteAmmo();

    // Audio: volumes apply live (the menu previews them through the mixer).
    audio.setMasterVolume(gameSettings_.masterVolume / 100.0f);
    audio.setSFXVolume(gameSettings_.effectsVolume / 100.0f);
    audio.setMusicVolume(gameSettings_.musicVolume / 100.0f);

    keyBindings.forward  = gameSettings_.bindForward;
    keyBindings.backward = gameSettings_.bindBackward;
    keyBindings.left     = gameSettings_.bindLeft;
    keyBindings.right    = gameSettings_.bindRight;
    keyBindings.jump     = gameSettings_.bindJump;
    keyBindings.sprint   = gameSettings_.bindSprint;
    keyBindings.sneak    = gameSettings_.bindSneak;
    keyBindings.prone    = gameSettings_.bindProne;
    // Bindings are stored as one integer for keys *and* mouse buttons:
    // keyboard codes are 32..348 and mouse buttons are encoded as 1000 + n.
    // glfwGetKeyName/glfwGetKey belong to keyboard codes only, so the engine
    // needs the two split apart here.
    keyBindings.shootButton = settings::mouseButtonOf(gameSettings_.bindShoot);
    keyBindings.shootKey    = keyBindings.shootButton >= 0 ? -1 : gameSettings_.bindShoot;
    keyBindings.shoot       = keyBindings.shootKey;   // kept for compatibility
    keyBindings.scopeButton = settings::mouseButtonOf(gameSettings_.bindScope);
    keyBindings.scopeKey    = keyBindings.scopeButton >= 0 ? -1 : gameSettings_.bindScope;
    keyBindings.weaponSlot[0] = gameSettings_.bindWeapon1;
    keyBindings.weaponSlot[1] = gameSettings_.bindWeapon2;
    keyBindings.weaponSlot[2] = gameSettings_.bindWeapon3;
    keyBindings.weaponSlot[3] = gameSettings_.bindWeapon4;
    keyBindings.weaponSlot[4] = gameSettings_.bindWeapon5;
    keyBindings.grenade  = gameSettings_.bindGrenade;
    keyBindings.inspect  = gameSettings_.bindInspect;
    keyBindings.buy      = gameSettings_.bindBuy;
    keyBindings.role     = gameSettings_.bindRole;
    keyBindings.secondaryAbility = gameSettings_.bindSecondaryAbility;
    keyBindings.console  = gameSettings_.bindConsole;
    keyBindings.use      = gameSettings_.bindUse;
    keyBindings.drop     = gameSettings_.bindDrop;
    keyBindings.pickup   = gameSettings_.bindPickup;
    keyBindings.unstuck  = gameSettings_.bindUnstuck;
    keyBindings.menu     = gameSettings_.bindMenu;
    for (int role = 0; role < roles::COUNT; ++role) {
        keyBindings.agentAbility[role] = gameSettings_.bindAgentAbility[role];
    }

    // Discord Rich Presence is optional and can be toggled from Settings.
    // The integration no-ops when Discord is not running.
    discord_presence::setEnabled(gameSettings_.discordRichPresence);
}

void Game::loadSettings() {
    settingDefs_ = settings::makeGameSettingDefs(gameSettings_);
    settings::SettingsFile file(settings::defaultSettingsPath());
    file.load(settingDefs_);
    if (!file.lastMessage().empty()) std::cout << file.lastMessage() << std::endl;

    // The file load updated the registry rows; write them into the game's
    // settings and apply them to the engine.
    settings::applySettingDefs(gameSettings_, settingDefs_);
    applySettings();

    rememberSettingsText();

    std::cout << "Settings loaded:";
    for (const settings::SettingDef& def : settingDefs_) {
        std::cout << " " << def.key << "=" << settings::serializeValue(def);
    }
    std::cout << std::endl;
}

void Game::pollSettingsFile() {
    // Once a second is plenty for a hand-edited file and keeps the game free
    // of file I/O in the frame loop.
    const double now = glfwGetTime();
    if (now < nextSettingsPoll_) return;
    nextSettingsPoll_ = now + 1.0;

    namespace fs = std::filesystem;
    const std::string path = settings::defaultSettingsPath();
    std::error_code ec;
    const fs::file_time_type stamp = fs::last_write_time(path, ec);
    if (ec) return;                          // file missing / not readable
    if (stamp == settingsFileTime_) return;  // not touched since last look
    settingsFileTime_ = stamp;

    // The file was changed outside the game (editor, another process). Apply
    // every value whose text differs from what the game last used.
    settings::SettingsFile file(path);
    std::vector<settings::SettingDef>& defs = settingDefs_;
    if (!file.load(defs)) return;

    bool changed = false;
    for (size_t i = 0; i < defs.size(); ++i) {
        const std::string text = settings::serializeValue(defs[i]);
        if (i < settingFileText_.size() && text == settingFileText_[i]) continue;
        if (defs[i].apply) defs[i].apply(*defs[i].value);
        changed = true;
    }
    if (!changed) return;

    // Update the values the menu shows, then apply to the engine.
    settings::syncSettingDefs(gameSettings_, defs);
    applySettings();
    rememberSettingsText();

    // Rebuild the settings screen so its rows show the new values.
    if (gameState == SETTINGS) {
        // Reopen the same path (e.g. SETTINGS > VIDEO > FRAME GENERATION).
        std::vector<std::string> path;
        for (size_t i = 1; i < settingsMenu_.stack.depth(); ++i)
            path.push_back(settingsMenu_.stack.pageAt(i).title);
        openSettings();
        for (const std::string& title : path) {
            if (title == "CONTROLS") openControlsSettings();
            else if (title == settings::kFrameGenGroup) openFrameGenSettings();
            else openSettingsGroup(title);
        }
        menuJustEntered = true;
    }
    std::cout << "Settings reloaded from " << path << std::endl;
}

// ---------------------------------------------------------------------------
// Key edges for the menu framework
// ---------------------------------------------------------------------------

void Game::syncMenuEdges(GLFWwindow* window) {
    // Called once per frame, before the menu asks about any key. A key that is
    // still physically down counts as "already handled": holding ENTER after a
    // screen change must not activate a row on the new screen, and must not
    // repeat the action every frame.
    inp.menuEdgesNeedSync = false;
    inp.upPressed    = glfwGetKey(window, GLFW_KEY_UP) == GLFW_PRESS;
    inp.downPressed  = glfwGetKey(window, GLFW_KEY_DOWN) == GLFW_PRESS;
    inp.leftPressed  = glfwGetKey(window, GLFW_KEY_LEFT) == GLFW_PRESS;
    inp.rightPressed = glfwGetKey(window, GLFW_KEY_RIGHT) == GLFW_PRESS;
    inp.enterPressed = glfwGetKey(window, GLFW_KEY_ENTER) == GLFW_PRESS ||
                       glfwGetKey(window, GLFW_KEY_KP_ENTER) == GLFW_PRESS;
    inp.escapePressed = glfwGetKey(window, GLFW_KEY_ESCAPE) == GLFW_PRESS;
    inp.upHeld = inp.downHeld = inp.leftHeld = inp.rightHeld = 0.0;
}

bool Game::menuKeyPressed(int key, GLFWwindow* window) {
    // Only ever look at the *physical* state of `key`: the menu asks about many
    // keys per frame, so "this key is not down" must not clear another key's
    // edge (that made the same key press fire twice, or be lost).
    const bool down = glfwGetKey(window, key) == GLFW_PRESS;

    bool* edge = nullptr;
    double* held = nullptr;
    double* last = nullptr;
    switch (key) {
        case GLFW_KEY_UP:    edge = &inp.upPressed;    held = &inp.upHeld;    last = &inp.upLast;    break;
        case GLFW_KEY_DOWN:  edge = &inp.downPressed;  held = &inp.downHeld;  last = &inp.downLast;  break;
        case GLFW_KEY_LEFT:  edge = &inp.leftPressed;  held = &inp.leftHeld;  last = &inp.leftLast;  break;
        case GLFW_KEY_RIGHT: edge = &inp.rightPressed; held = &inp.rightHeld; last = &inp.rightLast; break;
        case GLFW_KEY_ENTER:
        case GLFW_KEY_KP_ENTER: edge = &inp.enterPressed; break;
        case GLFW_KEY_ESCAPE:   edge = &inp.escapePressed; break;
        default: break;
    }
    if (!edge) {
        // Letters, digits, function keys... only matter while capturing a key
        // binding, where a held key is fine.
        return down;
    }
    if (!down) {
        *edge = false;
        if (held) { *held = 0.0; *last = 0.0; }
        return false;
    }

    if (edge == &inp.enterPressed || edge == &inp.escapePressed) {
        if (*edge) return false;   // still the same physical press
        *edge = true;
        return true;
    }

    // Navigation keys: fire once on press, then repeat while held (like text
    // cursors), so holding UP/DOWN scrolls through long lists. LEFT/RIGHT
    // adjust a value, where a repeat would race through all options, so they
    // only fire on the initial press.
    const double now = glfwGetTime();
    if (!*edge) {
        *edge = true;
        *held = 0.0;
        *last = now;
        return true;
    }
    if (key == GLFW_KEY_LEFT || key == GLFW_KEY_RIGHT) {
        *last = now;
        return false;
    }
    const double step = std::min(InputState::kMaxHeldStep, std::max(0.0, now - *last));
    *held += step;
    *last = now;
    if (*held >= InputState::kRepeatDelay) {
        *held = InputState::kRepeatDelay - InputState::kRepeatRate;
        return true;
    }
    return false;
}

void Game::resetMenuKeyEdges(GLFWwindow* window) {
    inp.resetNavKeys();
    // Keys still held stay marked as pressed, so they are not re-triggered on
    // release; keys released in the meantime are cleared by menuKeyPressed().
    if (glfwGetKey(window, GLFW_KEY_ENTER) != GLFW_PRESS &&
        glfwGetKey(window, GLFW_KEY_KP_ENTER) != GLFW_PRESS) {
        inp.enterPressed = false;
    }
    if (glfwGetKey(window, GLFW_KEY_ESCAPE) != GLFW_PRESS) {
        inp.escapePressed = false;
    }
}

// ---------------------------------------------------------------------------
// Developer hook (see game.hpp): drives the menus without GLFW keyboard input
// ---------------------------------------------------------------------------

bool Game::debugMenuKey(const std::string& key) {
    if (gameState != MENU && gameState != SETTINGS &&
        gameState != MAP_SELECTION && gameState != SERVER_CONNECT) {
        return false;
    }
    menu::MenuView& view = activeMenuView();

    // "capture:<code>" finishes a key-binding capture with that key code.
    const bool capturing = key.rfind("capture:", 0) == 0;
    const int captureCode = capturing ? std::atoi(key.c_str() + 8) : -1;

    // Which keys this synthetic press reports. Like a real key edge, each one
    // reports down only once (menu code may ask several times per frame).
    std::set<int> pressedKeys;
    if (capturing) {
        pressedKeys.insert(captureCode);
    } else if (key == "up")          { pressedKeys.insert(GLFW_KEY_UP); }
    else if (key == "down")          { pressedKeys.insert(GLFW_KEY_DOWN); }
    else if (key == "left")          { pressedKeys.insert(GLFW_KEY_LEFT); }
    else if (key == "right")         { pressedKeys.insert(GLFW_KEY_RIGHT); }
    else if (key == "enter")         { pressedKeys.insert(GLFW_KEY_ENTER); }
    else if (key == "space")         { pressedKeys.insert(GLFW_KEY_SPACE); }
    else if (key == "escape")        { pressedKeys.insert(GLFW_KEY_ESCAPE); }

    menu::MenuInput input;
    std::set<int> consumed;
    input.pressed = [pressedKeys, consumed](int k) mutable {
        if (pressedKeys.count(k) == 0 || consumed.count(k)) return false;
        consumed.insert(k);
        return true;
    };
    input.held = [](int) { return false; };
    input.isModifier = [](int) { return false; };

    menu::MouseState mouse;   // no mouse in the hook
    mouse.inside = false;
    mouse.clicked = false;
    return menu::processInput(view, window, mouse, input);
}

bool Game::debugMenuSelect(const std::string& label) {
    menu::Page* page = activeMenuView().stack.current();
    if (!page) return false;
    for (size_t i = 0; i < page->rows.size(); ++i) {
        if (page->rows[i].label == label && page->rows[i].selectable()) {
            activeMenuView().stack.setSelection(static_cast<int>(i));
            return true;
        }
    }
    return false;
}

void Game::debugPumpFrame() {
    // The real per-frame network pump and gameplay step (input + physics +
    // sending), exactly like the game loop's frame, without drawing. A match
    // test never means to be in the menu (ESC would open it).
    if (gameState == MENU) gameState = PLAYING;
    update(1.0f / 60.0f);
}

void Game::debugRunFrames(int frames) {
    for (int i = 0; i < frames; ++i) {
        gameState = PLAYING;
        update(1.0f / 60.0f);
        render();
    }
}

// ── Spawn / movement tests ───────────────────────────────────────────────────
// These call the same code the player does (installMap -> resetGame ->
// updatePlayerPhysics); only the input source is scripted.

bool Game::debugStartMapForTest(const std::string& mapFile) {
    currentGameMode = DEATHMATCH;
    std::unique_ptr<Map> map = std::make_unique<Map>("assets/maps/" + mapFile);
    installMap(std::move(map));      // handles bomb sites + GPU state
    menuJustEntered = true;
    gameInProgress_ = true;
    gameState = PLAYING;
    capturePlayCursor(true);
    return currentMap != nullptr;
}

bool Game::debugStartMapWithModeForTest(const std::string& mapFile, int mode) {
    currentGameMode = static_cast<GameMode>(mode);
    std::unique_ptr<Map> map = std::make_unique<Map>("assets/maps/" + mapFile);
    installMap(std::move(map));
    menuJustEntered = true;
    gameInProgress_ = true;
    gameState = PLAYING;
    capturePlayCursor(true);
    return currentMap != nullptr;
}

void Game::debugStepForTest(int frames, float dt) {
    // No keys and no mouse are pressed while the test runs.
    for (int i = 0; i < frames; ++i) {
        update(dt);
    }
}

void Game::debugSetViewForTest(const glm::vec3& eye, float yawDeg, float pitchDeg) {
    camera.Position = eye;
    camera.Yaw = yawDeg;
    camera.Pitch = pitchDeg;
    camera.updateCameraVectors();
}

void Game::debugStepWithInputForTest(int frames, float dt, float forward, float strafe) {
    // Same convention as processGameInput: horizontal velocity is set from
    // the keys each frame, then the real physics (and everything else) runs.
    for (int i = 0; i < frames; ++i) {
        // Like a player in a match: never leave the menu state behind.
        if (gameState != PLAYING) gameState = PLAYING;
        const float yaw = glm::radians(camera.Yaw);
        const glm::vec2 fwd(std::cos(yaw), std::sin(yaw));        // same as the keys
        const glm::vec2 side(std::cos(yaw + glm::radians(90.0f)), std::sin(yaw + glm::radians(90.0f)));
        glm::vec2 move = fwd * forward + side * strafe;
        if (glm::length(move) > 1e-4f) {
            move = glm::normalize(move) * 5.0f;   // moveSpeed from processGameInput
            playerVelocity.x = move.x;
            playerVelocity.z = move.y;
        } else {
            playerVelocity.x = 0.0f;
            playerVelocity.z = 0.0f;
        }
        update(dt);   // updateNetwork, physics, gameplay, network send
    }
}

void Game::debugExplodeForTest(const glm::vec3& at) {
    createSimpleExplosion(at);
}

bool Game::debugInstallMapForTest(std::unique_ptr<Map> map) {
    // Same path as a loaded map: reset the match on the new geometry and give
    // the renderer the world batch.
    if (!map) return false;
    installMap(std::move(map));
    if (currentMap) {
        renderer.buildWorld(currentMap);
    }
    return currentMap != nullptr;
}

bool Game::debugKeyDownForTest(int key) const {
    if (key < 0) return false;
    if (settings::isMouseBinding(key)) {
        // Movement / stance bindings may be mouse buttons too. The scripted
        // test keys only stand in for keyboard codes, so use the real button.
        const int button = settings::mouseButtonOf(key);
        return button >= 0 && button <= GLFW_MOUSE_BUTTON_LAST &&
               window && glfwGetMouseButton(window, button) == GLFW_PRESS;
    }
    if (!debugKeysHeldForTest.empty()) {
        for (int held : debugKeysHeldForTest) if (held == key) return true;
        return false;
    }
    return window && glfwGetKey(window, key) == GLFW_PRESS;
}

void Game::debugStepWithKeysForTest(float dt, const std::vector<int>& keys) {
    // Same call as the game loop makes; the key reports in debugKeyDownForTest
    // stand in for the keyboard.
    debugKeysHeldForTest = keys;
    processInput(dt);
    update(dt);
    debugKeysHeldForTest.clear();
}

void Game::debugPlayerState(glm::vec3& feet, glm::vec3& velocity, bool& onGround) const {
    feet = playerPos;
    velocity = playerVelocity;
    // Standing still, vertical velocity 0 and a surface right under the feet.
    onGround = std::abs(playerVelocity.y) < 0.5f && playerPos.y > -20.0f;
}

bool Game::debugPlayerStuck() const {
    // The very condition the automatic unstuck uses.
    return bodyBlockedAt(playerPos);
}

void Game::debugShootAndStepForTest() {
    // Fire whatever weapon is held, then let the mixer and the projectile
    // simulation run for a few frames (audio smoke test).
    shoot();
    for (int i = 0; i < 20; ++i) update(1.0f / 60.0f);
}

int Game::debugPlayingSoundCount() const { return audio.getPlayingSourceCount(); }

void Game::debugShowPage(menu::Page page) {
    openMenuView(settingsMenu_, std::move(page));
    gameState = SETTINGS;
    menuJustEntered = false;
}

menu::Page* Game::debugMenuPage() {
    return activeMenuView().stack.current();
}

// Console dump of the active page, for scripts and bug reports.
void Game::debugMenuDump() const {
    const menu::Page* page = activeMenuViewConst().stack.current();
    if (!page) { std::cout << "(no menu)" << std::endl; return; }
    std::cout << "=== " << page->title << " (depth " << activeMenuViewConst().stack.depth()
              << ") ===" << std::endl;
    const int selected = activeMenuViewConst().stack.selection();
    for (size_t i = 0; i < page->rows.size(); ++i) {
        const menu::Row& row = page->rows[i];
        if (row.kind == menu::RowKind::Separator) {
            std::cout << "-- " << row.label << " --" << std::endl;
            continue;
        }
        std::cout << (static_cast<int>(i) == selected ? "> " : "  ") << row.label;
        if (!row.value.empty()) std::cout << "  [" << row.value << "]";
        if (!row.enabled) std::cout << "  (disabled)";
        std::cout << std::endl;
    }
}
// DEBUG-TEMP
#include <cstdio>

// ---------------------------------------------------------------------------
// Developer hooks (see game.hpp): scripted UI checks without keyboard input
// ---------------------------------------------------------------------------

void Game::debugOpenMenu(const std::string& name) {
    if (name == "main") {
        openMainMenu();
        gameState = MENU;
    } else if (name == "settings") {
        openSettings();
        gameState = SETTINGS;
    } else if (name == "video" || name == "audio" || name == "gameplay" ||
               name == "roles") {
        openSettings();
        std::string group = name;
        for (char& c : group) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        openSettingsGroup(group);
        gameState = SETTINGS;
    } else if (name == "framegen") {
        openSettings();
        openSettingsGroup("VIDEO");
        openFrameGenSettings();
        gameState = SETTINGS;
    } else if (name == "controls") {
        openSettings();
        openControlsSettings();
        gameState = SETTINGS;
    } else if (name == "agents") {
        openSettings();
        openControlsSettings();
        openAgentAbilitiesSettings();
        gameState = SETTINGS;
    } else if (name == "maps") {
        openMapSelection();
        gameState = MAP_SELECTION;
    } else if (name == "maplist") {
        openMapSelectionPage();
        gameState = MAP_SELECTION;
    } else if (name == "server") {
        openServerConnect();
        gameState = SERVER_CONNECT;
    }
    menuJustEntered = false;
}

