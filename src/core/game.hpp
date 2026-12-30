/**
 * @file game.hpp
 * @brief Game class managing the main game loop, window, and game state
 * @author OpenGL Game Developer
 * @date 2025
 */

#ifndef GAME_HPP
#define GAME_HPP

// Game code uses GLFW for windowing and input only; all drawing goes through
// the engine Renderer, so no graphics API headers are needed here.
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include <vector>
#include <glm/glm.hpp>
#include <unordered_map>
#include <map>
#include <filesystem>
#include <chrono>
#include <cstring>
#include "engine/camera.hpp"
#include "engine/renderer.hpp"
#include "engine/render_window.hpp"
#include "engine/gltf_model.hpp"
#include "humanoid.hpp"
#include "engine/map.hpp"
#include "engine/map_loader.hpp"
#include "prop_library.hpp"
#include "engine/thread_pool.hpp"
#include <memory>
#include "../ui/menu.hpp"
#include "../ui/menu_pages.hpp"
#include "settings.hpp"
#include "../systems/weapon.hpp"
#include "../systems/physics.hpp"
#include "../systems/input.hpp"
#include "../systems/enemy.hpp"
#include <skphysics/world.hpp>
#include "../network/network.hpp"
#include "../game/economy.hpp"
#include "../game/ammo.hpp"
#include "../game/roles.hpp"
#include "../game/weapon_defs.hpp"
#include "../game/undead.hpp"
#include "../game/vehicle.hpp"
#include "engine/audio_manager.hpp"

class LocalBotHost;

/// One human player in an open pre-match setup (from the server's lobby state).
struct LobbyPlayerView {
    uint32_t id = 0;
    std::string name;
    uint8_t team = 0;
    bool ready = false;
};

/// State of one map's pre-match setup, mirrored from the server. The map
/// selection lists these as joinable matches and the setup screen renders the
/// roster from it.
struct LobbyView {
    std::string mapName;
    int gameMode = 0;
    int matchFormat = 0;
    int botPool = 0;
    int botsTeamA = 0;
    int botsTeamB = 0;
    int botAccuracy = 0;
    int botMaxAccuracy = 100;
    int readyCount = 0;
    std::vector<LobbyPlayerView> players;

    bool empty() const { return players.empty(); }
};

/**
 * @brief Main game class managing the application lifecycle
 *
 * Handles window creation, input processing, game loop,
 * rendering, and game state management.
 */
class Game {
public:
    friend class Knife;       ///< melee weapons resolve hits through Game
    friend class BattleAxe;
    friend class Mace;
    friend class LungeMine;
    friend class AntiPersonnelMine; ///< plants mines through Game::placeApMine
    friend class Flamethrower;       ///< emits fuel jets through Game
    friend class RiotShield;         ///< shield kick / flash / sidearm actions
    friend class GrenadeLauncher;    ///< fires grenades with explicit fuse modes
    /**
     * @brief Construct a new Game object
     * 
     * @param width Window width in pixels
     * @param height Window height in pixels
     */
    Game(int width, int height);
    
    /**
     * @brief Destructor - cleans up GLFW resources
     */
    ~Game();

    /**
     * @brief Initialize game systems and resources
     */
    void init();
    
    /**
     * @brief Process user input
     * 
     * @param deltaTime Time delta for frame-independent input processing
     */
    void processInput(float deltaTime);
    void beginFrame();               ///< Frame start, before input (latency markers)
    void endFrame(float deltaTime);  ///< Frame-end bookkeeping (FPS counter)
    void frameWait();  ///< Spin-wait to cap FPS based on maxFps
    
    /**
     * @brief Update game state
     * 
     * @param deltaTime Time delta for frame-independent updates
     */
    void update(float deltaTime);
    
    /**
     * @brief Render the current frame
     */
    void render();
    
    /**
     * @brief Clean up game resources
     */
    void cleanup();
    
    /**
     * @brief Load a new map
     * 
     * @param mapFile Path to the map file
     * @return true if loaded successfully, false otherwise
     */
    bool loadMap(const std::string& mapFile);

    /**
     * @brief Begin loading a map in the background (non-blocking)
     *
     * The old map keeps rendering until the new one is ready, then it is
     * swapped in on the main thread. Falls back to a blocking load when a
     * worker GL context can't be created.
     */
    void requestMapLoad(const std::string& mapFile);

    /// @return true while a background map load is in progress
    bool isMapLoading() const { return mapLoader_.isLoading(); }

    /// Finish a background map load if it is ready (call once per frame).
    void pollMapLoad();

    /// @return number of helper threads in the task pool
    unsigned int workerThreadCount() const { return threadPool_.threadCount(); }

    /// Performance profile shown in Settings, mapped onto the renderer and the
    /// background loader. Defaults to Balanced so the game never hammers a
    /// machine unless the player asks for it.
    void setPerformanceLevel(int level);
    int  performanceLevel() const { return perfLevel; }

    /// Live settings (loaded from assets/settings.cfg at startup).
    settings::GameSettings& gameSettings() { return gameSettings_; }
    const settings::GameSettings& gameSettings() const { return gameSettings_; }

    // ── Menu framework glue (used by the free functions in game_input.cpp) ──
    /// Key-edge query: true once per press (edges stored in Game::inp).
    bool menuKeyPressed(int key, GLFWwindow* window);
    /// Forget menu key edges (after a key-binding capture ends).
    void resetMenuKeyEdges(GLFWwindow* window);
    /// Re-read the menu key edges from the keyboard after a screen change, so
    /// a key that is still held is not seen as a new press on the next frame.
    void syncMenuEdges(GLFWwindow* window);

    /**
     * @brief Developer hook: drive the active menu from tests/scripts.
     *
     * Keys are handled exactly like a physical press (no GLFW needed), so UI
     * integration tests can navigate menus on a headless machine:
     *   up down left right enter space escape   - as the key named
     *   capture:<glfwKeyCode>                   - finish a key-binding capture
     * Returns false when no menu is active.
     */
    bool debugMenuKey(const std::string& key);

    /// Print the active menu page (selection, values) to stdout.
    void debugMenuDump() const;

    /// Select the row with this exact label on the active page.
    bool debugMenuSelect(const std::string& label);

    /// Show `page` in the settings view (framework tests).
    void debugShowPage(menu::Page page);
    /// The active view / page / window, for framework tests.
    menu::MenuView* debugMenuView() { return &activeMenuView(); }
    menu::Page* debugMenuPage();
    GLFWwindow* windowHandle() const { return window; }
    int debugGameState() const { return static_cast<int>(gameState); }
    int debugGameMode() const { return static_cast<int>(currentGameMode); }
    void debugSetGameModeForTest(int mode) {
        currentGameMode = static_cast<GameMode>(mode);
    }
    int debugMatchFormat() const { return static_cast<int>(matchFormat_); }
    void debugSetMatchFormatForTest(int format) {
        matchFormat_ = static_cast<MatchFormat>(format);
    }
    int debugVehicleCount() const;
    float debugVehicleModuleHealth(int vehicle, int module) const;
    float debugVehicleCrewHealth(int vehicle) const;
    void debugDamageVehicleForTest(int vehicle, float damage, ammo::Type ammo, int side);
    int debugVehicleType(int vehicle) const;
    int debugVehicleAmmoIndex(int vehicle) const;
    float debugVehicleTurretYaw(int vehicle) const;
    glm::vec3 debugVehiclePosition(int vehicle) const;
    float debugVehicleYaw(int vehicle) const;
    int debugActiveVehicleSeat() const { return vehicleSeat_; }
    int debugActiveVehicleIndex() const;
    bool debugFireVehicleWeaponForTest();
    bool debugLastProjectileForTest(glm::vec3& position, glm::vec3& velocity,
                                    int& type, int& ammoType) const;
    bool debugVehicleGunSightActiveForTest() const { return vehicleGunSightActive(); }
    bool debugVehicleCurrentSeatCanAimForTest() const {
        return vehicleCurrentSeatCanAim();
    }
    bool debugVehicleCupolaOpen(int vehicle) const;
    float debugVehicleCommanderMgYaw(int vehicle) const;
    glm::vec3 debugVehicleCommanderMgMuzzle(int vehicle) const;
    int debugVehicleSeatCount(int vehicle) const;
    float debugVehicleSpeed(int vehicle) const;
    float debugVehicleRecoilKick(int vehicle) const;
    bool debugVehicleRifleAttached(int vehicle) const;
    bool debugVehicleHasRemoteOccupant(int vehicle) const;
    bool debugRemoteIdInVehicle(uint32_t id) const;
    int debugActiveDeployedRifle() const { return activeDeployedRifle_; }
    int debugDeployedRifleCount() const;
    glm::vec3 debugDeployedRiflePosition(int index) const;
    bool debugFireDeployedRifleForTest();
    bool debugDeployRifleFromVehicleForTest(int vehicle);
    bool debugFireCommanderMgForTest();
    bool debugFirePassengerWeaponForTest();
    void debugSetWeaponScrollForTest(int dir) { pendingWeaponScroll_ = dir; }
    int debugTeamAScore() const { return teamAScore_; }
    int debugTeamBScore() const { return teamBScore_; }
    bool debugMatchOver() const { return matchOver_; }
    int debugLocalBotCount() const;
    /// Force the round-end sequence (tests: movement window / popup timer).
    void debugEndRoundForTest(int winner, int reason) {
        endRound(winner, static_cast<RoundEndReason>(reason));
    }
    float debugRoundEndTimerForTest() const { return roundEndTimer; }

    int debugMenuSelection() const { return activeMenuViewConst().stack.selection(); }
    bool debugMainMenuReady() const { return mainMenu_.stack.current() != nullptr; }
    /// Client id of the live session (0 when not connected).
    uint32_t debugClientId() const {
        return networkClient ? networkClient->getClientId() : 0;
    }
    /// Set the address the connect screen will use (network tests).
    void serverAddressForTest(const std::string& address, uint16_t port) {
        serverAddress = address;
        serverPort = port;
        refreshServerRows();
    }
    int debugShootButton() const { return keyBindings.shootButton; }
    int debugShootKey() const { return keyBindings.shootKey; }
    /// Re-resolve bindings from the current settings (framework tests).
    void applySettingsForTest() { applySettings(); }
    size_t debugMenuDepth() const { return activeMenuViewConst().stack.depth(); }

    /// Scripted run: play `frames` frames of the current state ("game:N").
    void debugRunFrames(int frames);
    /// Audio smoke test: fire the held weapon and step a few frames.
    void debugShootAndStepForTest();
    /// Fire the held weapon once without stepping (stream tests).
    void debugShootForTest() { shoot(); }
    /// Number of sound effects currently playing (audio smoke test).
    int debugPlayingSoundCount() const;
    /// One frame of the current state with input routing but without drawing
    /// (network tests drive the connect screen with it).
    void debugPumpFrame();
    int debugState() const { return (int)gameState; }
    /// Open a menu screen by name ("main", "settings", "gameplay", "video",
    /// "audio", "framegen", "maps", "server").
    void debugOpenMenu(const std::string& name);

    // ── In-game console / chat test hooks ────────────────────────────────────
    int debugConsoleKey() const { return keyBindings.console; }
    bool debugConsoleOpenForTest() const { return consoleOpen_; }
    void debugOpenConsoleForTest() { openConsole(); }
    void debugCloseConsoleForTest() { closeConsole(); }
    void debugConsoleTypeForTest(const std::string& text) {
        if (!consoleOpen_) openConsole();
        if (consoleInput_.size() < kConsoleMaxLength) {
            const size_t room = kConsoleMaxLength - consoleInput_.size();
            consoleInput_ += text.substr(0, room);
        }
    }
    void debugConsoleSetInputForTest(const std::string& text) {
        if (!consoleOpen_) openConsole();
        consoleInput_ = text.substr(0, kConsoleMaxLength);
    }
    std::string debugConsoleInputForTest() const { return consoleInput_; }
    bool debugConsoleAutocompleteForTest() { return consoleAutocomplete(); }
    void debugConsoleSubmitForTest() {
        if (!consoleOpen_) openConsole();
        submitConsoleInput();
    }
    void debugConsoleRunCommandForTest(const std::string& command) {
        if (!consoleOpen_) openConsole();
        consoleInput_ = command;
        submitConsoleInput();
    }
    std::string debugConsoleLastMessageForTest() const {
        return consoleLines_.empty() ? std::string() : consoleLines_.back();
    }
    bool debugOpThermalForTest() const { return opThermal_; }
    bool debugOpInfiniteAmmoForTest() const { return opInfiniteAmmo_; }
    bool debugOpInfiniteHealthForTest() const { return opInfiniteHealth_; }

    // ── Riot shield test hooks ───────────────────────────────────────────────
    int debugShieldWindowHitsForTest() const { return shieldWindowHits_; }
    bool debugShieldWindowBrokenForTest() const { return shieldWindowBroken_; }
    bool debugShieldProtectionActiveForTest() const { return shieldProtectionActive(); }
    float debugShieldFlashCooldownForTest() const { return shieldFlashCooldown_; }
    bool debugShieldWallCountForTest() const {
        int n = 0;
        for (const DroppedWeapon& d : droppedWeapons)
            if (d.active && d.shieldWall) ++n;
        return n > 0;
    }
    void debugShieldFlashForTest() { shieldFlash(); }
    void debugShieldFireSidearmForTest() { (void)shieldFireSidearm(); }
    void debugShieldKickForTest() {
        if (currentWeaponInstance) currentWeaponInstance->shoot(this);
    }
    void debugShieldAltForTest() {
        if (currentWeaponInstance) currentWeaponInstance->altAttack(this);
    }
    /// Apply incoming damage as if fired from `sourcePos`; optional hit height
    /// (relative to the player's feet) selects the shield window or body.
    void debugDamagePlayerFromForTest(float damage, int ammoType,
                                      const glm::vec3& sourcePos,
                                      float hitHeightFromFeet = -1.0f,
                                      bool melee = false) {
        const ammo::Type type = static_cast<ammo::Type>(ammoType);
        if (hitHeightFromFeet >= 0.0f) {
            const glm::vec3 hit(playerPos.x, playerPos.y + hitHeightFromFeet,
                                playerPos.z);
            damagePlayer(damage, type, &sourcePos, &hit, melee);
        } else {
            damagePlayer(damage, type, &sourcePos, nullptr, melee);
        }
    }
    int debugShieldFeatureMaskForTest() const {
        return static_cast<int>(weaponUpgradeMask(SHIELD));
    }
    void debugSetShieldWindowForTest(int hits, bool broken) {
        shieldWindowHits_ = std::max(0, hits);
        shieldWindowBroken_ = broken || shieldWindowHits_ <= 0;
    }
    bool debugIsFlashedForTest() const { return isFlashed; }
    float debugFlashEffectTimeForTest() const { return flashEffectTime; }
    float debugEnemyFlashTimerForTest(int index) const {
        return (index >= 0 && index < MAX_ENEMIES) ? enemies[index].flashTimer
                                                   : 0.0f;
    }
    int debugEnemyShieldWindowHitsForTest(int index) const {
        return (index >= 0 && index < MAX_ENEMIES) ? enemies[index].shieldWindowHits
                                                   : 0;
    }
    void debugDropWeaponForTest() { dropWeapon(); }
    void debugPickupWeaponForTest() { pickupWeapon(); }
    void debugSetEnemyShieldFeaturesForTest(int index, int features) {
        if (index >= 0 && index < MAX_ENEMIES) {
            enemies[index].shieldFeatures = static_cast<uint16_t>(features);
            enemies[index].shieldWindowHits = weapon_defs::kShieldWindowMaxHits;
        }
    }
    int debugEnemyShieldFeaturesForTest(int index) const {
        if (index < 0 || index >= MAX_ENEMIES) return 0;
        return static_cast<int>(enemies[index].shieldFeatures);
    }

    // ── Spawn / movement tests ───────────────────────────────────────────────
    /// Start a real match on `mapFile` exactly like the map menu does
    /// (installMap -> resetGame -> PLAYING).
    bool debugStartMapForTest(const std::string& mapFile);
    /// Same, but on a specific GameMode (0 deathmatch, 1 team, 2 bomb).
    bool debugStartMapWithModeForTest(const std::string& mapFile, int mode);
    /// Economy / buy-menu state for tests.
    bool debugCanOpenBuyMenuForTest() const { return canOpenBuyMenu(); }
    float debugBuyTimeLeftForTest() const { return buyTimeLeft_; }
    void debugOpenBuyMenuForTest() { openBuyMenu(); }
    void debugCloseBuyMenuForTest() { closeBuyMenu(); }
    bool debugWeaponOwnedForTest(int weapon) const {
        return weaponOwned(static_cast<WeaponType>(weapon));
    }
    /// Step real gameplay frames without input, with the current map loaded.
    void debugStepForTest(int frames, float dt);
    /// Put the camera at a fixed eye position / yaw / pitch (degrees) so a
    /// rendered frame is reproducible (render capture / backend parity tests).
    void debugSetViewForTest(const glm::vec3& eye, float yawDeg, float pitchDeg);
    /// The live camera (read-only, for tests).
    const Camera& debugCamera() const { return camera; }
    /// The renderer (tests: frame capture, active backend).
    Renderer& debugRenderer() { return renderer; }
    /// Start the single-player bots (default setup) on the map started with
    /// debugStartMapForTest, so tests also draw skinned glTF bodies.
    void debugStartLocalBotsForTest(const std::string& mapFile) {
        activeMapFile_ = mapFile;
        startLocalBots();
    }
    /// Press the movement/jump keys for `frames` frames (real input path).
    void debugStepWithInputForTest(int frames, float dt, float forward, float strafe);
    /// Player feet position, velocity and on-ground flag.
    void debugPlayerState(glm::vec3& feet, glm::vec3& velocity, bool& onGround) const;
    /// Live map pointer (nullptr when a map is loading).
    Map* debugCurrentMap() const { return currentMap; }
    /// True when the player body overlaps solid geometry (stuck).
    bool debugPlayerStuck() const;
    /// The normal "died and came back" path (resetGame).
    void debugRespawnForTest() { resetGame(); }
    /// Install a hand-built map (body collision tests) and enter PLAYING.
    bool debugInstallMapForTest(std::unique_ptr<Map> map);
    /// Enter PLAYING with the current map without loading a file (and take the
    /// player out of the match menu, or every ESC key would reopen it).
    void debugEnterPlayingForTest() {
        gameState = PLAYING;
        gameInProgress_ = true;
        menuJustEntered = false;
    }
    /// Renderer diagnostics for the rendering test: map draws in the last frame.
    int debugWorldDrawsLastFrame() const { return renderer.debugWorldDrawsLastFrame(); }
    size_t debugMapInstancesLastFrame() const { return renderer.debugMapInstancesLastFrame(); }
    /// Faces submitted for the held weapon viewmodel in the last frame.
    size_t debugViewmodelInstancesLastFrame() const {
        return renderer.debugViewmodelInstancesLastFrame();
    }
    size_t debugViewmodelModelsLastFrame() const {
        return renderer.debugViewmodelModelsLastFrame();
    }
    /// Press jump exactly like a key press does: a fresh press that starts the
    /// jump (a test helper, so several jumps can follow each other).
    void debugJumpForTest() { isJumping = false; handleJump(); }
    /// Detonate a grenade at `at` exactly like a grenade would (blast + damage).
    void debugExplodeForTest(const glm::vec3& at);
    /// Current player health (grenade test).
    float debugPlayerHealth() const { return playerHealth; }
    float debugPlayerMaxHealth() const { return playerMaxHealth; }
    int debugPlayerTeamForTest() const { return playerTeam & 1; }
    /// HUD match statistics (tests can verify kills/deaths and round counters).
    int debugKills() const { return kills_; }
    int debugDeaths() const { return deaths_; }
    int debugRoundNumber() const { return roundNumber_; }
    /// Position of the first live remote player / local bot (thermal tests).
    bool debugFirstRemotePlayerForTest(glm::vec3& feet) const {
        for (const RemotePlayer& remote : remotePlayers) {
            if (!remote.active || remote.isDead) continue;
            feet = remote.position;
            return true;
        }
        return false;
    }
    /// Current held weapon id (see Game::WeaponType).
    int debugCurrentWeapon() const { return static_cast<int>(currentWeapon); }
    /// Ammo of the held weapon (weapon-system value, not the legacy mirror).
    int debugCurrentAmmo() const {
        return currentWeaponInstance ? currentWeaponInstance->getAmmo() : 0;
    }
    /// Switch the held weapon like pressing 1-5 (viewmodel screenshots/tests).
    void debugSelectWeaponForTest(int index) {
        switchWeapon(static_cast<WeaponType>(index % weapon_defs::kWeaponCount));
    }
    /// Resolve a number-key slot (0 primary, 1 sidearm, 2 melee, ...) for tests.
    void debugSelectWeaponSlotForTest(int slot) { selectWeaponSlot(slot); }
    /// Economy state (tests / HUD).
    int debugMoneyForTest() const { return money_; }
    int debugArmorForTest() const { return armor_; }
    void debugSetMoneyForTest(int money) { money_ = std::max(0, money); }
    void debugSetArmorForTest(int armor) { armor_ = std::max(0, armor); }
    int debugRoleAbilityUsesLeftForTest() const { return roleAbilityUsesLeft(); }
    float debugEnemyForcedRevealForTest(int index) const {
        return (index >= 0 && index < MAX_ENEMIES)
                   ? enemies[index].forcedRevealTimer : 0.0f;
    }
    bool debugHasDefuseKitForTest() const { return defuseKit_; }
    int debugAmmoTypeForTest() const {
        return static_cast<int>(weaponAmmo(currentWeapon));
    }
    int debugWeaponAmmoForTest(int weapon) const {
        return static_cast<int>(weaponAmmo(static_cast<WeaponType>(weapon)));
    }
    int debugWeaponMagazineForTest(int weapon) const {
        Weapon* w = weaponInstance(static_cast<WeaponType>(weapon));
        return w ? w->getAmmo() : 0;
    }
    int debugCurrentWeaponAmmoTypeForTest() const {
        return currentWeaponInstance
                   ? static_cast<int>(currentWeaponInstance->getAmmoType())
                   : static_cast<int>(ammo::FMJ);
    }
    float debugLoadoutWeightForTest() const { return loadoutWeight(); }
    float debugMovementScaleForTest() const { return loadoutMovementScale(); }
    float debugRoleMovementScaleForTest() const { return roleMovementScale(); }
    float debugJumpScaleForTest() const { return loadoutJumpScale(); }
    uint8_t debugWeaponUpgradeMaskForTest(int weapon) const {
        if (weapon < 0 || weapon >= weapon_defs::kWeaponCount) return 0;
        return weaponUpgrades_[weapon];
    }
    bool debugDiedThisRoundForTest() const { return diedThisRound_; }
    float debugWeaponControlForTest() const { return effectiveWeaponControl(); }
    int debugWeaponCapacityForTest() const {
        return currentWeaponInstance ? currentWeaponInstance->capacity() : 0;
    }
    int debugWeaponReserveForTest() const {
        return currentWeaponInstance ? currentWeaponInstance->getReserveAmmo() : 0;
    }
    bool debugWeaponReloadingForTest() const {
        return currentWeaponInstance && currentWeaponInstance->isReloading();
    }
    float debugWeaponReloadProgressForTest() const {
        return currentWeaponInstance ? currentWeaponInstance->reloadProgress() : 0.0f;
    }
    float debugWeaponReloadDurationForTest() const {
        return currentWeaponInstance ? currentWeaponInstance->reloadDuration() : 0.0f;
    }
    void debugStartReloadForTest() {
        if (currentWeaponInstance) currentWeaponInstance->reload();
    }
    /// Smoke-system tests: spawn a cloud and inspect / manipulate it.
    void debugSpawnSmokeForTest(const glm::vec3& at) { spawnSmokeCloud(at); }
    void debugSpawnGasForTest(const glm::vec3& at) { spawnGasCloud(at); }
    int debugActiveGasCloudsForTest() const {
        int n = 0;
        for (const GasCloud& cloud : gasClouds_) if (cloud.active) ++n;
        return n;
    }
    int debugActiveExplosionsForTest() const {
        int n = 0;
        for (const Explosion& e : explosions) if (e.active) ++n;
        return n;
    }
    int debugActiveSmokeCloudsForTest() const {
        int n = 0;
        for (const SmokeCloud& cloud : smokeClouds) if (cloud.active) ++n;
        return n;
    }
    int debugSmokeHoleCountForTest(int index) const {
        if (index < 0 || index >= MAX_SMOKE_CLOUDS || !smokeClouds[index].active) return 0;
        int n = 0;
        for (const SmokeHole& hole : smokeClouds[index].holes)
            if (hole.life > 0.0f) ++n;
        return n;
    }
    void debugCarveSmokeForTest(const glm::vec3& from, const glm::vec3& to) {
        carveSmokeHoles(from, to, 0.9f);
    }
    void debugPushSmokeForTest(const glm::vec3& at, float radius) {
        pushSmokeFromBlast(at, radius, 8.0f);
    }
    glm::vec3 debugSmokeCenterForTest(int index) const {
        if (index < 0 || index >= MAX_SMOKE_CLOUDS) return glm::vec3(0.0f);
        return smokeClouds[index].position;
    }
    float debugSmokeRadiusForTest(int index) const {
        if (index < 0 || index >= MAX_SMOKE_CLOUDS) return 0.0f;
        return smokeClouds[index].radius;
    }
    float debugWallThicknessForTest(const glm::vec3& from,
                                    const glm::vec3& to) const {
        return wallThicknessBetween(from, to);
    }
    // ── Ammunition-effect tests ──────────────────────────────────────────────
    /// Number of active flame puffs / burning ground patches (physics tests).
    int debugActiveFlameProjectilesForTest() const {
        int n = 0;
        for (const Projectile& p : projectiles)
            if (p.active && p.type == 9) ++n;
        return n;
    }
    int debugActiveFirePatchesForTest() const {
        int n = 0;
        for (const FirePatch& patch : firePatches)
            if (patch.active) ++n;
        return n;
    }
    /// First active flame puff's position / velocity (physics assertions).
    bool debugFirstFlameForTest(glm::vec3& position, glm::vec3& velocity) const {
        for (const Projectile& p : projectiles) {
            if (!p.active || p.type != 9) continue;
            position = p.position;
            velocity = p.velocity;
            return true;
        }
        return false;
    }
    /// Spawn one flame puff directly (bypasses weapon cooldown) for tests.
    bool debugSpawnFlameForTest(const glm::vec3& at, const glm::vec3& velocity,
                                float lifetime = flamethrower::kParticleLifetime,
                                float damageScale = 1.0f) {
        if (!createProjectile(at, velocity, lifetime, 0u, 9, ammo::INCENDIARY))
            return false;
        const int slot = lastCreatedProjectile_;
        if (slot < 0) return false;
        projectiles[slot].flameLife = lifetime;
        projectiles[slot].damageScale = damageScale;
        projectiles[slot].radius = flamethrower::kStartRadius;
        projectiles[slot].seed = 0.37f;
        projectiles[slot].age = 0.0f;
        projectiles[slot].hitMask = 0;
        return true;
    }
    /// Spawn a burning ground patch directly for area-burn tests.
    void debugSpawnFirePatchForTest(const glm::vec3& at, float radius = 1.0f) {
        spawnFirePatch(at, radius);
    }
    /// Fire a real projectile (bypasses weapon cooldowns) for effect tests.
    void debugSpawnProjectileForTest(const glm::vec3& at, const glm::vec3& velocity,
                                     int type, int ammoType, uint32_t owner = 0,
                                     int fuseMode = -1, float fuseTime = -1.0f,
                                     float lifetime = 2.0f) {
        createProjectile(at, velocity, lifetime, owner, type,
                         static_cast<ammo::Type>(ammoType), fuseMode, fuseTime);
    }
    int debugActiveProjectilesForTest() const { return activeProjectiles; }
    /// Spawn a practice target in front of the given feet position.
    void debugSpawnEnemyForTest(const glm::vec3& at) { spawnEnemy(at); }
    int debugActiveEnemiesForTest() const { return activeEnemies; }
    int debugLastSpawnedEnemyForTest() const { return lastSpawnedEnemy_; }
    float debugEnemyHealthForTest(int index) const {
        if (index < 0 || index >= MAX_ENEMIES) return 0.0f;
        return enemies[index].health;
    }
    bool debugEnemyActiveForTest(int index) const {
        return index >= 0 && index < MAX_ENEMIES && enemies[index].active;
    }
    bool debugEnemyAirborneForTest(int index) const {
        return index >= 0 && index < MAX_ENEMIES && enemies[index].active &&
               enemies[index].airborne;
    }
    bool debugEnemyThrownAirborneForTest(int index) const {
        return index >= 0 && index < MAX_ENEMIES && enemies[index].active &&
               enemies[index].thrownAirborne;
    }
    int debugEnemyBossAnimForTest(int index) const {
        if (index < 0 || index >= MAX_ENEMIES) return -1;
        return static_cast<int>(enemies[index].bossAnim);
    }
    float debugEnemyBossAnimTimeForTest(int index) const {
        if (index < 0 || index >= MAX_ENEMIES) return 0.0f;
        return enemies[index].bossAnimTime;
    }
    int debugEnemyBossPhaseForTest(int index) const {
        if (index < 0 || index >= MAX_ENEMIES) return -1;
        return static_cast<int>(enemies[index].bossPhase);
    }
    int debugEnemyBossActionForTest(int index) const {
        if (index < 0 || index >= MAX_ENEMIES) return 0;
        return static_cast<int>(enemies[index].bossAction);
    }
    bool debugUndeadBossBarActiveForTest() const {
        return activeUndeadBoss() != nullptr;
    }
    int debugUndeadBossKindForTest() const {
        const Enemy* boss = activeUndeadBoss();
        return boss ? static_cast<int>(boss->undeadKind) : -1;
    }
    float debugUndeadBossHealthFractionForTest() const {
        const Enemy* boss = activeUndeadBoss();
        if (!boss || boss->maxHealth <= 0.0f) return 0.0f;
        return boss->health / boss->maxHealth;
    }
    bool debugPlaceApMineForTest(const glm::vec3& nearPos) {
        return placeApMine(nearPos);
    }
    bool debugGhostLadyClipsReadyForTest() const {
        const auto& model = undeadModels_[undead::GHOST_LADY];
        if (!model || !model->isLoaded()) return false;
        for (int i = 0; i < static_cast<int>(undead::BossAnim::Count); ++i) {
            if (model->findAnimation(undead::bossAnimName(
                    static_cast<undead::BossAnim>(i))) < 0) return false;
        }
        return true;
    }
    bool debugPhilStickClipsReadyForTest() const {
        const auto& model = undeadModels_[undead::PHIL_THE_STICK];
        if (!model || !model->isLoaded()) return false;
        for (int i = 0; i < static_cast<int>(undead::StickAnim::Count); ++i) {
            if (model->findAnimation(undead::stickAnimName(
                    static_cast<undead::StickAnim>(i))) < 0) return false;
        }
        return true;
    }
    float debugEnemyBurnForTest(int index) const {
        if (index < 0 || index >= MAX_ENEMIES) return 0.0f;
        return enemies[index].burnTime;
    }
    void debugPlaceEnemyForTest(int index, const glm::vec3& feet) {
        if (index < 0 || index >= MAX_ENEMIES || !enemies[index].active) return;
        enemies[index].x = feet.x;
        enemies[index].y = feet.y;
        enemies[index].z = feet.z;
    }
    glm::vec3 debugEnemyPositionForTest(int index) const {
        if (index < 0 || index >= MAX_ENEMIES) return glm::vec3(0.0f);
        return glm::vec3(enemies[index].x, enemies[index].y, enemies[index].z);
    }
    void debugApplyBurnToEnemyForTest(int index, float dps, float duration) {
        if (index >= 0 && index < MAX_ENEMIES && enemies[index].active)
            applyBurnToEnemy(enemies[index], dps, duration);
    }
    /// Run the fragmentation cone from a synthetic round at `impact`.
    void debugFragmentForTest(const glm::vec3& impact, const glm::vec3& direction,
                              int ammoType) {
        Projectile probe{};
        probe.type = 0;
        probe.ammoType = static_cast<ammo::Type>(ammoType);
        probe.damageScale = 1.0f;
        applyFragmentationCone(probe, impact, direction);
    }
    /// Burn state of the local player (damage-over-time tests).
    float debugPlayerBurnForTest() const { return playerBurnTime_; }
    void debugSetPlayerHealthForTest(float health) { playerHealth = health; }
    // ── Undead mode tests ───────────────────────────────────────────────────
    int debugUndeadWaveForTest() const { return undeadWave_; }
    bool debugUndeadWaveActiveForTest() const { return undeadWaveActive_; }
    bool debugUndeadIsHostForTest() const { return undeadIsHost(); }
    uint32_t debugUndeadHostIdForTest() const { return undeadHostId(); }
    void debugApplyUndeadNetworkStateForTest(int wave, bool active,
                                             int spawns, int enemyKind,
                                             const glm::vec3& enemyPos,
                                             float enemyHealth) {
        UndeadStatePacket p{};
        p.hostId = 999;
        p.wave = wave;
        p.waveActive = active ? 1 : 0;
        p.spawnsRemaining = spawns;
        p.waveTotal = spawns;
        p.enemyCount = 1;
        p.enemies[0].slot = 0;
        p.enemies[0].kind = static_cast<uint8_t>(enemyKind);
        p.enemies[0].alive = 1;
        p.enemies[0].flags = 1;
        p.enemies[0].x = enemyPos.x;
        p.enemies[0].y = enemyPos.y;
        p.enemies[0].z = enemyPos.z;
        p.enemies[0].health = enemyHealth;
        p.enemies[0].maxHealth = enemyHealth;
        applyUndeadNetworkState(p);
    }
    void debugSendUndeadNetworkSnapshotForTest() { sendUndeadNetworkSnapshot(); }
    int debugUndeadSpawnsRemainingForTest() const { return undeadSpawnsRemaining_; }
    int debugUndeadWaveTotalForTest() const { return undeadWaveTotal_; }
    int debugUndeadAliveForTest() const {
        int n = 0;
        for (int i = 0; i < MAX_ENEMIES; ++i)
            if (enemies[i].active && enemies[i].alive) ++n;
        return n;
    }
    float debugUndeadIntermissionForTest() const { return undeadIntermission_; }
    int debugEnemyKindForTest(int index) const {
        if (index < 0 || index >= MAX_ENEMIES) return -1;
        return static_cast<int>(enemies[index].undeadKind);
    }
    float debugEnemyMaxHealthForTest(int index) const {
        if (index < 0 || index >= MAX_ENEMIES) return 0.0f;
        return enemies[index].maxHealth;
    }
    float debugEnemySizeScaleForTest(int index) const {
        if (index < 0 || index >= MAX_ENEMIES) return 0.0f;
        return enemies[index].sizeScale;
    }
    void debugSpawnUndeadForTest(int kind, const glm::vec3& at) {
        spawnUndead(static_cast<undead::Kind>(kind), at);
    }
    void debugDamageEnemyForTest(int index, float damage) {
        if (index < 0 || index >= MAX_ENEMIES || !enemies[index].active ||
            !enemies[index].alive) return;
        applyEnemyDamage(enemies[index], damage);
    }
    void debugStartUndeadWaveForTest() { startUndeadWave(); }
    void debugSetUndeadWaveForTest(int wave) { undeadWave_ = std::max(0, wave); }
    void debugSetUndeadIntermissionForTest(float seconds) {
        undeadIntermission_ = seconds;
    }
    int debugSupplyDropCountForTest() const {
        int n = 0;
        for (const SupplyDrop& drop : supplyDrops) if (drop.active) ++n;
        return n;
    }
    bool debugSupplyDropLandedForTest(int index) const {
        return index >= 0 && index < MAX_SUPPLY_DROPS && supplyDrops[index].active &&
               supplyDrops[index].landed;
    }
    bool debugSupplyDropDeliveredForTest(int index) const {
        return index >= 0 && index < MAX_SUPPLY_DROPS && supplyDrops[index].active &&
               supplyDrops[index].delivered;
    }
    glm::vec3 debugSupplyDropPositionForTest(int index) const {
        if (index < 0 || index >= MAX_SUPPLY_DROPS) return glm::vec3(0.0f);
        return supplyDrops[index].position;
    }
    bool debugSupplyPlaneActiveForTest() const { return supplyPlane_.active; }
    bool debugOpenSupplyCrateForTest() { return openNearbySupplyCrate(); }
    int debugDroppedWeaponCountForTest() const {
        int n = 0;
        for (const DroppedWeapon& d : droppedWeapons) if (d.active) ++n;
        return n;
    }
    int debugDroppedWeaponTypeForTest(int index) const {
        if (index < 0 || index >= MAX_DROPPED_WEAPONS) return -1;
        return droppedWeapons[index].active
                   ? static_cast<int>(droppedWeapons[index].weapon)
                   : -1;
    }
    bool debugAcquireWeaponForTest(int weapon) {
        return acquireWeapon(static_cast<WeaponType>(weapon), true, true);
    }
    /// Dropped ammo pickup test hooks.
    int debugDroppedAmmoCountForTest() const {
        int n = 0;
        for (const DroppedAmmo& d : droppedAmmo) if (d.active) ++n;
        return n;
    }
    bool debugSpawnAmmoDropForTest(const glm::vec3& at, int weapon, int rounds) {
        const WeaponType w = static_cast<WeaponType>(weapon);
        return spawnAmmoDrop(at, w, weaponAmmo(w), rounds);
    }
    void debugSettleAmmoDropsForTest() {
        for (DroppedAmmo& d : droppedAmmo) {
            if (!d.active) continue;
            d.position.y = std::max(d.position.y, -1.0f);
            d.velocity = glm::vec3(0.0f);
            d.settled = true;
        }
    }
    bool debugPickupAmmoForTest() { return pickupAmmo(); }
    void debugSetDroppedAmmoPositionForTest(int index, const glm::vec3& at) {
        if (index >= 0 && index < MAX_DROPPED_AMMO && droppedAmmo[index].active)
            droppedAmmo[index].position = at;
    }
    void debugSetWeaponReserveForTest(int weapon, int reserve) {
        Weapon* w = weaponInstance(static_cast<WeaponType>(weapon));
        if (w) w->setReserveAmmoForTest(reserve);
    }
    void debugSetWeaponAmmoForTest(int weapon, int ammo, int reserve) {
        Weapon* w = weaponInstance(static_cast<WeaponType>(weapon));
        if (!w) return;
        w->setAmmo(ammo);
        w->setReserveAmmoForTest(reserve);
    }
    int debugWeaponReserveForTest(int weapon) const {
        Weapon* w = weaponInstance(static_cast<WeaponType>(weapon));
        return w ? w->getReserveAmmo() : 0;
    }
    bool debugUndeadNavReadyForTest() const {
        return undeadNav_ && undeadNav_->ready;
    }
    int debugUndeadNavNodeCountForTest() const {
        return undeadNav_ ? static_cast<int>(undeadNav_->nodes.size()) : 0;
    }
    bool debugEnemyHasNavPathForTest(int index) const {
        return index >= 0 && index < MAX_ENEMIES && !enemies[index].navPath.empty();
    }
    bool debugEnemyRevealBlinkingForTest(int index) const {
        return index >= 0 && index < MAX_ENEMIES && enemies[index].active &&
               enemies[index].alive && enemies[index].revealBlinkTime >= 0.0f;
    }
    bool debugEnemyRevealVisibleForTest(int index) const {
        return index >= 0 && index < MAX_ENEMIES && enemies[index].active &&
               enemies[index].alive &&
               (opThermal_ || undead::revealVisible(enemies[index].revealBlinkTime));
    }
    float debugEnemyStationaryTimeForTest(int index) const {
        return (index >= 0 && index < MAX_ENEMIES)
                   ? enemies[index].revealStationaryTime
                   : 0.0f;
    }
    int debugUndeadPathSearchesForTest() const { return undeadPathSearches_; }
    int debugUndeadIntroCountForTest() const {
        return static_cast<int>(undeadIntroKinds_.size());
    }
    int debugUndeadIntroKindForTest(int index) const {
        if (index < 0 || index >= static_cast<int>(undeadIntroKinds_.size()))
            return -1;
        return static_cast<int>(undeadIntroKinds_[static_cast<size_t>(index)]);
    }
    float debugUndeadIntroTimerForTest() const { return undeadWaveIntroTimer_; }
    void debugDamagePlayerWithAmmoForTest(float damage, int ammoType) {
        damagePlayer(damage, static_cast<ammo::Type>(ammoType));
    }
    /// Count and position of live tracer-reveal markers.
    int debugTracerRevealCountForTest() const {
        int n = 0;
        for (const TracerReveal& r : tracerReveals) if (r.active) ++n;
        return n;
    }
    bool debugUpgradePanelOpenForTest() const { return upgradePanelOpen_; }
    void debugOpenUpgradePanelForTest(int item) {
        openUpgradePanel(static_cast<economy::Item>(item));
    }
    void debugBuyUpgradeForTest(int weapon, int upgrade) {
        applyWeaponUpgrade(static_cast<WeaponType>(weapon),
                           static_cast<uint16_t>(upgrade), true);
    }
    void debugBuyAmmoForTest(int weapon, int item) {
        buyAmmo(static_cast<WeaponType>(weapon),
                static_cast<economy::Item>(item));
    }
    bool debugBuyMenuOpenForTest() const { return gameState == BUY_MENU; }
    std::string debugBuyEntryValueForTest(int itemId) {
        buildBuyMenuEntries();
        for (const BuyEntry& entry : buyEntries_) {
            if (static_cast<int>(entry.item) == itemId) return entry.value;
        }
        return std::string();
    }
    void debugBuyItemForTest(int item) {
        buyItem(static_cast<economy::Item>(item));
    }
    // ── Role-selection tests ─────────────────────────────────────────────────
    bool debugClassSelectOpenForTest() const { return gameState == CLASS_SELECT; }
    bool debugRolesActiveForTest() const { return roleSelectionEnabled(); }
    void debugSetRoleSelectForTest(bool enabled) { gameSettings_.roleSelect = enabled; }
    void debugSetRoleDisabledForTest(int role, bool disabled) {
        if (!roles::valid(role)) return;
        if (disabled) gameSettings_.disabledRoles |= (1u << role);
        else          gameSettings_.disabledRoles &= ~(1u << role);
    }
    bool debugRoleAllowedForTest(int role) const { return roleAllowed(role); }
    bool debugCanChangeRoleForTest() const { return canChangeRoleNow(); }
    void debugOpenClassSelectForTest() {
        roleSelectShownForMatch_ = true;
        openClassSelect();
    }
    void debugOpenRoleSwitchForTest() { openClassSelectForSwitch(); }
    /// Pick a role for the local player (same path as ENTER in the menu).
    bool debugClassSelectPickForTest(int role) {
        return pickLocalRole(static_cast<roles::Role>(role));
    }
    /// Advance the selection timer / bot fill without a real frame.
    void debugClassSelectStepForTest(float dt) { updateClassSelect(dt); }
    float debugClassSelectTimerForTest() const { return classSelectTimer_; }
    int debugLocalRoleForTest() const { return static_cast<int>(localRole_); }
    int debugRemoteRoleForTest(uint32_t id) const {
        auto it = remoteRoles_.find(id);
        return it == remoteRoles_.end() ? 0 : static_cast<int>(it->second);
    }
    /// True when every player on `team` holds a different role (bots included).
    bool debugTeamRolesUniqueForTest(int team) const;
    /// Number of players on `team` (local + bots + remotes).
    int debugTeamMemberCountForTest(int team) const;
    /// Number of players on `team` with a valid class.
    int debugTeamAssignedRolesForTest(int team) const;
    // ── Role ability / class shop test hooks ────────────────────────────────
    void debugSetLocalRoleForTest(int role) {
        localRole_ = static_cast<roles::Role>(role);
        applyRoleLoadout();
    }
    bool debugActivateRoleAbilityForTest() { return activateRoleAbility(); }
    int debugAgentAbilityKeyForTest(int role) const {
        return (role >= 0 && role < roles::COUNT) ? keyBindings.agentAbility[role] : -1;
    }
    void debugResetRoleAbilityStateForTest() { resetRoleAbilityState(false); }
    void debugClearWeaponUpgradesForTest() { clearWeaponUpgrades(); }
    void debugSetAbilityCooldownForTest(float seconds) { abilityCooldown_ = seconds; }
    int debugPlacedMineCountForTest() const {
        int n = 0;
        for (const PlacedMine& mine : placedMines)
            if (mine.active) ++n;
        return n;
    }
    int debugEnemyActionCountForTest() const { return activeEnemies; }
    void debugSetAbilityBuffForTest(float seconds) { abilityBuffTime_ = seconds; }
    float debugAbilityCooldownForTest() const { return abilityCooldown_; }
    float debugAbilityBuffTimeForTest() const { return abilityBuffTime_; }
    float debugPeriscopeTimeForTest() const { return periscopeTime_; }
    bool debugPeriscopeActiveForTest() const { return periscopeActive(); }
    bool debugHasRoleItemForTest(int item) const {
        return hasRoleItem(static_cast<economy::Item>(item));
    }
    int debugRoleItemsMaskForTest() const { return roleItems_; }
    void debugSetRoleItemsMaskForTest(int mask) {
        roleItems_ = static_cast<uint16_t>(mask);
    }
    int debugAbilityGadgetCountForTest(int kind = -1) const {
        int n = 0;
        for (const AbilityGadget& g : abilityGadgets_) {
            if (g.active && (kind < 0 || static_cast<int>(g.kind) == kind)) ++n;
        }
        return n;
    }
    /// Position of the first active gadget of `kind` (false when none).
    bool debugAbilityGadgetPositionForTest(int kind, glm::vec3& out) const {
        for (const AbilityGadget& g : abilityGadgets_) {
            if (g.active && (kind < 0 || static_cast<int>(g.kind) == kind)) {
                out = g.position;
                return true;
            }
        }
        return false;
    }
    glm::vec3 debugAbilityAimPointForTest(float distance) const {
        return abilityAimPoint(distance);
    }
    int debugLocalBotBlindedCountForTest() const;
    bool debugPilotingDroneForTest() const { return pilotingDrone(); }
    int debugLocalDroneIndexForTest() const { return localDroneIndex_; }
    bool debugDroneRemoteOpenForTest() const { return droneRemoteOpen_; }
    void debugOpenDroneRemoteForTest() {
        openDroneRemote();
    }
    void debugSetDroneRemoteSelectionForTest(int index) {
        droneRemoteSelection_ = std::max(0, std::min(2, index));
    }
    int debugDroneRemoteSelectionForTest() const {
        return droneRemoteSelection_;
    }
    bool debugLaunchSelectedDroneForTest();
    bool debugActivateSecondaryAbilityForTest() { return activateSecondaryAbility(); }
    bool debugSecondaryAbilityHudTextForTest() const {
        std::string text;
        glm::vec3 color(1.0f);
        return roleSecondaryHudText(text, color);
    }
    int debugSecondaryAbilityKeyForTest() const {
        return keyBindings.secondaryAbility;
    }
    float debugDroneHealthForTest(int kind = -1) const {
        for (const AbilityGadget& g : abilityGadgets_) {
            if (!g.active) continue;
            if (g.kind != AbilityGadget::SCOUT_DRONE &&
                g.kind != AbilityGadget::KAMIKAZE_DRONE &&
                g.kind != AbilityGadget::EMP_DRONE) continue;
            if (kind < 0 || static_cast<int>(g.kind) == kind) return g.health;
        }
        return 0.0f;
    }
    void debugApplyRemoteDroneStateForTest(const DroneStatePacket& p) {
        applyRemoteDroneState(p);
    }
    void debugApplyRemoteDroneDamageForTest(const DroneDamagePacket& p) {
        applyRemoteDroneDamage(p);
    }
    bool debugHasSoundForTest(const std::string& name) const {
        return audio.hasSound(name);
    }
    int debugDynamicWallCountForTest() const {
        int n = 0;
        for (const DynamicWall& w : dynamicWalls_) if (w.active) ++n;
        return n;
    }
    bool debugRoleAbilityHudTextForTest() const {
        std::string text;
        glm::vec3 color(1.0f);
        return roleAbilityHudText(text, color);
    }
    /// Force the sniper scope on/off for screenshots and tests (bypasses RMB).
    void debugSetScopedForTest(bool scoped) {
        debugScopeOverride_ = true;
        debugScopedValue_ = scoped;
        // Render immediately, without waiting for a gameplay input tick.
        sniperScoped_ = scoped;
        camera.Zoom = scoped ? kSniperFov : kDefaultFov;
    }
    /// Current bindings (key test).
    int debugForwardKey() const { return keyBindings.forward; }
    int debugJumpKey() const { return keyBindings.jump; }
    int debugSprintKey() const { return keyBindings.sprint; }
    int debugSneakKey() const { return keyBindings.sneak; }
    int debugProneKey() const { return keyBindings.prone; }
    int debugGrenadeKey() const { return keyBindings.grenade; }
    /// Local stance (0 standing, 1 crouching, 2 prone) and eye height for tests.
    int debugStanceForTest() const { return static_cast<int>(stance_); }
    float debugEyeHeightForTest() const { return eyeHeightCurrent_; }
    /// Queue wheel notches exactly like scrollCallback (tests).
    void debugScrollWeaponForTest(int direction) { pendingWeaponScroll_ = direction; }
    /// Held weapon index (0 pistol, 1 shotgun, 2 sniper, 3 grenade, 4 flash, 5 knife).
    int debugWeaponForTest() const { return static_cast<int>(currentWeapon); }
    /// Infinite-ammo flag actually used by the held weapon.
    bool debugWeaponInfiniteForTest() const {
        return currentWeaponInstance && currentWeaponInstance->isInfiniteAmmo();
    }
    /// True when the held weapon would allow another shot right now.
    bool debugWeaponCanShootForTest() const {
        return currentWeaponInstance && currentWeaponInstance->canShoot();
    }
    /// Run one frame of real gameplay input holding exactly these keys (a
    /// keyboard press, as far as processGameInput can tell).
    void debugStepWithKeysForTest(float dt, const std::vector<int>& keys);
    /// Player feet Y (key test: did the key press jump?).
    float debugFeetY() const { return playerPos.y; }
    /// Vertical speed (key test: was the key held jump a real take-off?).
    float debugVelocityY() const { return playerVelocity.y; }
    /// Teleport for physics tests: place the feet and set the vertical speed.
    void debugSetFeetForTest(const glm::vec3& feet) { playerPos = feet; }
    void debugSetVerticalVelocityForTest(float vy) { playerVelocity.y = vy; }
    /// Face the camera in a known direction for movement tests (yaw in degrees).
    void debugSetYawForTest(float yaw) { camera.Yaw = yaw; camera.updateCameraVectors(); }
    /// True when the player stands on a floor right now (feet on a surface).
    bool debugStandingOnFloorForTest() const { return isOnGround(); }
    /// Keys held during debugStepWithKeysForTest (empty = real keyboard).
    std::vector<int> debugKeysHeldForTest;
    /// Is `key` pressed? Either the real keyboard or a test's scripted keys.
    bool debugKeyDownForTest(int key) const;
    /// Feet position of a remote player as this client believes it.
    bool debugRemotePlayerFeetForTest(uint32_t id, glm::vec3& feet) const {
        return getRemotePlayerFeet(id, feet);
    }


    /// First active projectile position (map/projectile boundary regression test).
    bool debugFirstProjectileForTest(glm::vec3& position, int& type) const {
        for (int i = 0; i < MAX_PROJECTILES; ++i) {
            if (!projectiles[i].active) continue;
            position = projectiles[i].position;
            type = projectiles[i].type;
            return true;
        }
        return false;
    }
    /// Detailed snapshot of the first active projectile (grenade fuse/bounce tests).
    bool debugFirstProjectileStateForTest(glm::vec3& position,
                                          glm::vec3& velocity, int& type,
                                          bool& timeFused,
                                          float& fuseTimer) const {
        for (int i = 0; i < MAX_PROJECTILES; ++i) {
            if (!projectiles[i].active) continue;
            position = projectiles[i].position;
            velocity = projectiles[i].velocity;
            type = projectiles[i].type;
            timeFused = projectiles[i].timeFused;
            fuseTimer = projectiles[i].fuseTimer;
            return true;
        }
        return false;
    }
    /// Spawn a projectile with an explicit fuse mode for tests (-1 = auto).
    bool debugSpawnFusedProjectileForTest(const glm::vec3& at,
                                          const glm::vec3& velocity,
                                          int type, int ammoType,
                                          int fuseMode, float fuseTime,
                                          float lifetime = 2.0f,
                                          uint32_t owner = 0) {
        return createProjectile(at, velocity, lifetime, owner, type,
                                static_cast<ammo::Type>(ammoType),
                                fuseMode, fuseTime);
    }

    /// Write the current settings to the settings file.
    bool saveSettings();

    /**
     * @brief Pick up changes made to the settings file while the game runs.
     *
     * Called once a second: compares the file's modification time and applies
     * the values whose text changed (so editing assets/settings.cfg takes
     * effect immediately, like reading it at startup).
     */
    void pollSettingsFile();
    /// Apply the current settings to the engine (vsync, performance, bindings).
    void applySettings();
    
    /**
     * @brief Get the current map
     * 
     * @return Map* Pointer to the current map
     */
    Map* getCurrentMap();

    /**
     * @brief Check if the game should close
     * 
     * @return true if the window should close, false otherwise
     */
    bool shouldClose() const;

    /**
     * @brief Connect to multiplayer server
     * @param address Server IP address (e.g., "127.0.0.1" or "192.168.1.5")
     * @param port Server port
     * @return true if connected successfully
     */
    bool connectToServer(const std::string& address, uint16_t port = 7777);
    
    /**
     * @brief Disconnect from server
     */
    void disconnectFromServer();
    
    /**
     * @brief Check if connected to multiplayer server
     */
    bool isConnectedToServer() const;

    /// True while a connection attempt is in progress.
    bool isConnectingToServer() const;

    /// Pump the network session (handshake, packets, loss detection) in any
    /// state, including the connect screen. Called once per frame.
    void updateNetwork();

    /// Set when connecting fails or a live session is lost; shown on the
    /// connect screen until the next attempt. Cleared by connectToServer().
    const std::string& getServerConnectError() const { return serverConnectError_; }
    /// Address/port of the current (or last attempted) session.
    std::string getServerAddress() const;
    uint16_t getServerPort() const;
    
    /**
     * @brief Enable/disable multiplayer mode
     */
    void setMultiplayerMode(bool enabled) { multiplayerMode = enabled; }
    
    /**
     * @brief Create a new projectile
     *
     * @param position Starting position
     * @param velocity Initial velocity
     * @param lifetime How long the projectile exists
     * @param owner Owner ID (0 for local player)
     * @param type Projectile type (0=pistol, 1=grenade, 2=flashbang, 3=shotgun, 4=sniper, 5=rpg, 6=gatling)
     * @param ammoType Round / warhead profile (FMJ / AP / JHP / APHE or HE / HEAT / TANDEM)
     * @param fuseMode -1 = auto (timed for HE grenades), 0 = impact, 1 = timed
     * @param fuseTime Seconds to detonation for a timed fuse (<=0 uses lifetime)
     * @return true if projectile was created, false if max projectiles reached
     */
    bool createProjectile(const glm::vec3& position, const glm::vec3& velocity,
                          float lifetime, uint32_t owner, int type = 0,
                          ammo::Type ammoType = ammo::FMJ,
                          int fuseMode = -1, float fuseTime = -1.0f);
    int getActiveProjectiles() const { return activeProjectiles; }
    const Camera& getCamera() const { return camera; }

    // ── Sound (used by the weapon classes and the menus) ─────────────────
    /// Play a sound effect at a world position (attenuated + panned from the
    /// camera). A no-op while the audio device is unavailable.
    void playSoundEffect(const std::string& name, const glm::vec3& position,
                         float volume = 1.0f, float pitch = 1.0f);
    /// Play an interface sound (2D, no distance falloff).
    void playUiSound(const std::string& name);
    /// Fire sound of the player's own weapon, with a slight random pitch so
    /// repeated shots never sound identical.
    void playGunshot(const std::string& name, float volume = 1.0f);
    /// Queue the bolt-action rattle (delay lets the gunshot ring out first).
    void scheduleSniperBolt(float delay);
    /// Trigger click when a weapon with no ammo is fired.
    void playDryFire();
    /// Switch the music track (main menu vs. in-game); called per frame.
    void updateMusicForState();

    /// Game mode type
    enum GameMode {
        DEATHMATCH,      ///< free-for-all deathmatch
        TEAM_VS_TEAM,    ///< team deathmatch: deathmatch rules with two teams
        BOMB_DEFUSAL,    ///< the only round-based PvP mode
        UNDEAD           ///< survival waves against undead (solo or co-op)
    };

    /// Match length / win-condition preset. Free play keeps the old endless
    /// session; normal and swift add score limits and half-time side switches.
    enum MatchFormat {
        MATCH_FREE_PLAY = 0, ///< endless (old behaviour)
        MATCH_NORMAL    = 1, ///< first to 13 rounds / 50 kills
        MATCH_SWIFT     = 2  ///< first to 7 rounds / 25 kills
    };

private:
    /// Take ownership of a loaded map and make it the active one (GL thread).
    void installMap(std::unique_ptr<Map> loaded);

    /// Publish the current menu / match / editor state to Discord. No-op when
    /// Rich Presence is disabled or Discord is not running.
    void updateDiscordPresence();

    /// Hide/grab the cursor for gameplay (PLAYING / MAP_EDITOR): focus the
    /// window, enable raw motion where supported, hide the cursor and forget
    /// the last mouse position so the first move does not spin the camera.
    /// Safe to call on every PLAYING frame via capturePlayCursor(false) from
    /// processInput; the reset-on-transition path calls it once.
    void capturePlayCursor(bool resetLook = true);

    /// Shared map-start logic for the map selection menu (ENTER / click).
    void startSelectedMap(const std::string& mapFile);

    // ── Audio ────────────────────────────────────────────────────────────
    /// Load assets/audio, open the device + apply the volume settings.
    void initAudio();
    /// Push the listener (camera) into the mixer; once per frame.
    void updateAudio(float deltaTime);
    /// Footstep sounds while walking, landing after a fall or a jump.
    void updateFootsteps(float deltaTime);
    /// Decide whether the player's head is under water (muffles footsteps).
    void updateUnderwater();

    /// The sound engine (3D positional audio, music, volumes).
    AudioManager audio;
    /// Per-sound volume multipliers applied after loading (see initAudio).
    void applyAudioMix();

    /// Current game map
    Map* currentMap;
    /// Main game window
    GLFWwindow* window;
    /// Camera for scene navigation
    Camera camera;
    /// Renderer for drawing objects
    Renderer renderer;
    /// True when this launch requested Vulkan but had to fall back to OpenGL
    /// (shown on VIDEO so a restart that changed nothing is explained).
    bool vulkanFallback_ = false;
    /// True when CUBE_RENDER_API overrides the saved RENDERER setting (tests
    /// and development runs): no "restart to apply" hint then.
    bool renderApiForcedByEnv_ = false;
    
    // New weapon system. Zero-initialised: loadSettings() runs in the
    // constructor before these are allocated and calls
    // refreshWeaponInfiniteAmmo(), which null-checks every slot.
    Weapon* currentWeaponInstance = nullptr;
    Pistol* pistol = nullptr;
    ProPistol* proPistol = nullptr;
    PumpShotgun* shotgun = nullptr;
    Sniper* sniper = nullptr;
    Grenade* grenade = nullptr;
    Flashbang* flashbang = nullptr;
    SmokeGrenade* smokeGrenade = nullptr;
    Knife* knife = nullptr;
    BattleAxe* battleAxe = nullptr;
    Mace* mace = nullptr;
    LungeMine* lungeMine = nullptr;
    RiotShield* shield = nullptr;
    Rpg* rpg = nullptr;
    GatlingGun* gatlingGun = nullptr;
    AntiPersonnelMine* apMine = nullptr;
    Flamethrower* flamethrower = nullptr;
    GrenadeLauncher* grenadeLauncher = nullptr;

    /// Sniper scope (held SCOPE binding, right mouse by default): zooms the
    /// camera and draws the scope overlay while the sniper is held.
    bool sniperScoped_ = false;
    /// The renderer is currently in grayscale/thermal world mode.
    bool thermalWorldActive_ = false;
    /// Screenshot/test override for the scope state (see debugSetScopedForTest).
    bool debugScopeOverride_ = false;
    bool debugScopedValue_ = false;
    static constexpr float kDefaultFov = 45.0f;   ///< hip-fire / normal FOV
    static constexpr float kSniperFov  = 14.0f;   ///< scoped FOV (approx. 3.2x)

    // Bolt-action sniper: the rattle is delayed until after the shot, and
    // switching to the rifle requires racking it before it can fire.
    bool  sniperBoltSoundPending_ = false;
    float sniperBoltSoundDelay_ = 0.0f;
    static constexpr float kSniperRackTime = 0.85f;
    
    // Physics system
    Physics physics;

    // Optional rigid-body props (skphysics). F8 toggles a local sandbox:
    // map blocks become static colliders and a few boxes can be dropped in.
    // Disabled by default; set WEXYRON_PHYSICS_PROPS=1 to enable on map load.
    std::unique_ptr<skphysics::PhysicsWorld> physicsProps_;
    std::unordered_map<std::uint32_t, glm::vec3> physicsPropColors_;
    bool physicsPropsEnabled_ = false;
    bool physicsToggleHeld_ = false;
    bool physicsThrowHeld_ = false;
    std::uint32_t nextPhysicsPropId_ = 1;

    /// Player position
    glm::vec3 playerPos;
    /// Player velocity
    glm::vec3 playerVelocity;
    /// Is player currently jumping
    bool isJumping;
    /// Current score
    int score;
    /// Last frame time for delta time calculation
    float lastFrame;
    /// First mouse movement flag
    bool firstMouse;
    /// Last mouse X position
    float lastX, lastY;
    /// Mouse position in framebuffer coordinates (updated each frame when in GUI states)
    float mouseGUIPosX, mouseGUIPosY;
    /// Whether LMB has transitioned from pressed to released this frame (edge trigger)
    bool mouseClicked;
    /// Previous-frame LMB state for edge detection
    bool prevMouseDown;
    /// Whether RMB has transitioned to pressed this frame (edge trigger).
    bool mouseRightClicked = false;
    /// Previous-frame RMB state for edge detection.
    bool prevMouseRightDown = false;
    /// Hand cursor for hover-over-clickable items
    GLFWcursor* handCursor;
    
    /// Game state (playing, menu, settings)
    enum GameState {
        MENU,
        PLAYING,
        SETTINGS,
        MAP_SELECTION,
        SERVER_CONNECT,
        TEAM_SETUP,
        MAP_EDITOR,
        DEAD,
        BUY_MENU,        ///< buy phase overlay over the running match
        CLASS_SELECT     ///< pre-round role selection overlay over the match
    } gameState;
    
    /// Weapon types
    enum WeaponType {
        PISTOL,
        PUMP_SHOTGUN,
        SNIPER,
        GRENADE,
        FLASHBANG,
        KNIFE,           ///< melee slot: always-owned starter knife
        BATTLE_AXE,      ///< melee slot: bought heavy axe
        MACE,            ///< melee slot: bought heavy mace
        LUNGE_MINE,      ///< melee slot: one-use forward blast
        PRO_PISTOL,      ///< sidearm: semi-automatic pistol (one shot per click)
        RPG,             ///< primary: rocket launcher, explodes on impact
        GATLING_GUN,     ///< primary: rapid-fire minigun
        AP_MINE,         ///< grenade slot: anti-personnel mine (placed)
        SMOKE_GRENADE,   ///< grenade slot: smoke screen (vision denial)
        FLAMETHROWER,    ///< primary: continuous burning fuel jet
        SHIELD,          ///< melee slot: riot shield + upgrades
        GRENADE_LAUNCHER ///< primary: launches impact / timed bouncing grenades
    };
    
    /// Current weapon
    WeaponType currentWeapon;
    
    /// Menu selection (index of the selected row in the main menu page)
    int menuSelection;

    /// Death state
    bool isDead;
    
    /// Map selection (map gameModeRow_ picks a mode instead of a map)
    int mapSelection = 0;

    /// Game mode selection
    int gameModeSelection = 0; // 0 = Deathmatch, 1 = Team Deathmatch

    /// Map player counts (received from server)
    std::vector<int> mapPlayerCounts; // Player count for each map

    /// Dynamic map list loaded from assets/maps folder
    std::vector<std::string> mapFiles;    // Actual filenames (e.g., "simple.map")
    std::vector<std::string> mapDisplayNames; // Display names (e.g., "Simple")

    /// Menu state tracking
    bool menuJustEntered = true; // Reset key states when entering menu

    /// True once a match has started (the main menu then offers RESUME).
    bool gameInProgress_ = false;

    // ---------------------------------------------------------------
    // All per-frame key-state booleans live here so they can be reset
    // atomically when the game changes state – the root cause of the
    // "stuck navigation after visiting server menu" bug.
    // ---------------------------------------------------------------
    struct InputState {
        // Shared navigation (MENU / MAP_SELECTION / SETTINGS / SERVER_CONNECT)
        bool escapePressed  = false;
        bool upPressed      = false;
        bool downPressed    = false;
        bool enterPressed   = false;
        bool leftPressed    = false;
        bool rightPressed   = false;

        /// Set when the menu edges must be re-read from the keyboard (after a
        /// screen change). Processed once at the start of the next frame by
        /// Game::syncMenuEdges(), never in the middle of a menu's input pass.
        bool menuEdgesNeedSync = true;

        // Repeat support for the menu navigation keys: how long the key has
        // been held and when it last fired. Holding UP/DOWN scrolls a list.
        double upHeld = 0.0, downHeld = 0.0, leftHeld = 0.0, rightHeld = 0.0;
        double upLast = 0.0, downLast = 0.0, leftLast = 0.0, rightLast = 0.0;

        // Server-connect specific
        bool tabPressed       = false;
        bool backspacePressed = false;
        bool periodPressed    = false;
        bool rPressed         = false;
        bool digitPressed[10];

        /// Jump key held: holding it keeps jumping on every landing.
        bool jumpHeld         = false;

        // Editor specific
        bool gPressed         = false;
        bool mPressed         = false;
        bool shapeResetPressed = false;
        bool nPressed         = false;
        bool f9Pressed        = false;
        bool texKeyPressed[10]; // Now used for texture (1-4) keys
        bool rmbPressed       = false;
        bool qPressed         = false;
        bool ePressed         = false;
        bool lbracketPressed  = false;
        bool rbracketPressed  = false;
        bool upArrowPressed   = false;
        bool downArrowPressed = false;
        bool leftArrowPressed = false;
        bool rightArrowPressed= false;
        bool f1Pressed = false, f2Pressed = false;
        bool f3Pressed = false, f4Pressed = false, f5Pressed = false, f6Pressed = false;
        double lastPlaceTime  = 0.0;
        float sidewaysOffset  = 0.0f;

        // Gameplay specific
        bool gameplayGPressed  = false;
        bool gameplayPronePressed = false;
        bool gameplayInspectPressed = false;
        bool gameplayBuyPressed = false;
        bool gameplayRolePressed = false;
        bool gameplayAbilityPressed = false; // primary class ability edge
        bool gameplaySecondaryPressed = false; // secondary class ability edge
        bool gameplayShootPressed = false; // shot-trigger edge (semi-automatic)
        bool gameplayReloadPressed = false; // R manual-reload edge
        bool gameplayDropPressed = false;  // weapon-drop trigger edge
        bool gameplayPickupPressed = false; // pickup trigger edge
        bool gameplayConsolePressed = false; // console open trigger edge
        bool gameplayAltPressed = false;     // right-click edge for shield secondary
        bool gameplayWeaponPressed[5] = {false, false, false, false, false}; // indices 0-4

        InputState() {
            memset(digitPressed,  0, sizeof(digitPressed));
            memset(texKeyPressed, 0, sizeof(texKeyPressed));
        }

        /// Longest frame step, so held keys do not fire spuriously after a stall.
        static constexpr double kMaxHeldStep = 0.1;
        /// Repeat delay and interval for held navigation keys (seconds).
        static constexpr double kRepeatDelay = 0.4;
        static constexpr double kRepeatRate = 0.10;

        /// Forget the pressed-state of the navigation keys. NEVER clears a key
        /// that is still physically held: that would make the framework see a
        /// new press next frame and repeat the action every frame while the
        /// key is held (the key-edge bookkeeping must follow the physical key,
        /// see Game::menuKeyPressed()).
        /// Forget the navigation keys' press state when switching screens.
        ///
        /// This clears *consumed* edges only. The menu-edge bookkeeping is run
        /// by Game::menuKeyPressed() from the physical key state before this is
        /// used; a key that is still held will be marked as already handled on
        /// the next frame, so the action is not repeated every frame (the bug
        /// where holding ENTER changed a setting again and again).
        void resetNavKeys() {
            menuEdgesNeedSync = true;   // edges are re-read at the next frame
            upPressed        = true;
            downPressed      = true;
            leftPressed      = true;
            rightPressed     = true;
            shapeResetPressed = false;
            gameplayGPressed = false;
            gameplayPronePressed = false;
            gameplayInspectPressed = false;
            gameplayBuyPressed = false;
            gameplayRolePressed = false;
            gameplayAbilityPressed = false;
            gameplaySecondaryPressed = false;
            gameplayShootPressed = false;
            gameplayReloadPressed = false;
            gameplayDropPressed = false;
            gameplayPickupPressed = false;
            gameplayConsolePressed = false;
            gameplayAltPressed = false;
            for (int i = 0; i < 5; i++) gameplayWeaponPressed[i] = false;
        }
    } inp;

    /// Keyboard state for a binding, false for unbound (-1) keys and for
    /// mouse-button codes.
    bool keyDown(int key) const;
    /// Mouse-button state for a binding, false for unbound (-1) / invalid.
    bool mouseDown(int button) const;
    /// Either kind of binding: keyboard code or encoded mouse button.
    bool bindingDown(int code) const;

    /// Bindings resolved from `gameSettings_` (GLFW key / mouse codes).
    struct KeyBindings {
        int forward;
        int backward;
        int left;
        int right;
        int jump;
        int sprint;
        int sneak;        ///< crouch (hold)
        int prone;        ///< lie down / crawl (toggle)
        int menu;
        int shoot;        ///< shoot as a key code (-1 when bound to the mouse)
        int shootKey;     ///< same as `shoot`, explicit name
        int shootButton;  ///< mouse button for shooting (-1 when bound to a key)
        int scopeKey;     ///< scope as a key code (-1 when bound to the mouse)
        int scopeButton;  ///< mouse button for scoping (-1 when bound to a key)
        int weaponSlot[5];///< select primary/sidearm/knife/grenade/flashbang
        int grenade;
        int inspect;      ///< play the weapon inspect animation
        int buy;          ///< open the buy menu
        int role;         ///< open the class picker (mid-round switch)
        int secondaryAbility; ///< global secondary active-ability key
        int console;      ///< open the in-game console / chat
        int use;          ///< plant / defuse
        int drop;         ///< drop the held weapon (physics prop)
        int pickup;       ///< pick up a nearby dropped weapon
        int unstuck;
        int agentAbility[roles::COUNT]; ///< signature ability per class
    } keyBindings;

    /// Live settings (bindings, video, gameplay) and the settings file.
    settings::GameSettings gameSettings_;
    std::vector<settings::SettingDef> settingDefs_;
    /// Text of every setting as last read from / written to the file, so
    /// external edits can be detected per setting.
    std::vector<std::string> settingFileText_;
    /// Remember every setting's current file text (after a load or save).
    void rememberSettingsText();
    /// When the settings file was last seen (modification time).
    std::filesystem::file_time_type settingsFileTime_{};
    double nextSettingsPoll_ = 0.0;

    /// Menu screens built by game_menus.cpp. All of them are framework views;
    /// an "active" view is the one belonging to the current menu state.
    menu::MenuView mainMenu_;     ///< main menu (bottom page of the stack)
    menu::MenuView settingsMenu_; ///< settings page, controls pushed on top
    menu::MenuView mapMenu_;      ///< map selection
    menu::MenuView serverMenu_;   ///< connect to server
    menu::MenuView teamMenu_;     ///< pre-match team / bot setup
    /// Set while the current state shows one of the menu views.
    bool menuActive_ = false;

    /// Show `page` in `view` (resets selection/scroll).
    void openMenuView(menu::MenuView& view, menu::Page page);
    /// The view of the current menu state.
    menu::MenuView& activeMenuView();
    const menu::MenuView& activeMenuViewConst() const;
    /// Open the settings screen (values + controls sub-page).
    void openSettings();
    /// One settings group ("GAMEPLAY", "VIDEO", "AUDIO", ...) as a sub-screen.
    void openSettingsGroup(const std::string& group);
    /// Key bindings sub-screen.
    void openControlsSettings();
    /// Per-class signature-ability key bindings (opened from CONTROLS).
    void openAgentAbilitiesSettings();
    /// FRAME GENERATION sub-screen (opened from VIDEO).
    void openFrameGenSettings();
    /// Update that page's ACTIVE row from the renderer (every frame).
    void refreshFrameGenStatus();
    /// Apply + save after a row changed, with a feedback blip.
    void onSettingRowChanged();
    /// Restore the default key bindings (controls page "RESET BINDINGS").
    void resetBindingsToDefaults();
    /// Re-read the visible key-cap rows after a binding changed (including
    /// another row that lost the key to a conflict).
    void refreshSettingsKeyCaps();
    /// Rebuild the current server page (list/status/address values change).
    void refreshServerRows();
    /// Poll LAN discovery and type into the IP/port row (SERVER_CONNECT).
    void processServerConnectTextInput();
    /// Open the NEW GAME flow: game mode boxes first, then match length
    /// (skipped for Undead), then the map list.
    void openMapSelection();
    /// Build the NEW GAME mode card page (mode boxes + ROLES toggle).
    menu::Page buildGameModeSelectPage();
    /// Build the match-length card page (FREE PLAY / SWIFT / NORMAL).
    menu::Page buildMatchFormatPage();
    /// Build the map list page (open lobbies + maps), without mode settings.
    menu::Page buildMapSelectionPage();
    /// Rebuild the NEW GAME flow with the map list on top (used when
    /// returning from MATCH SETUP).
    void openMapSelectionPage();
    /// Push the map list over the open NEW GAME pages (ESC returns).
    void pushMapSelectionPage();
    /// Rebuild the map selection rows without resetting the menu selection.
    void refreshMapSelectionRows();
    /// Draw the connect-to-server screen (framework view + text fields).
    void renderServerConnect();

    // ── Pre-match team / bot setup ──────────────────────────────────────────
    /// Open the setup screen for the map selected in the map menu.
    void openTeamSetup();
    /// Rebuild the setup rows (bot pool / values may have changed).
    void refreshTeamSetupRows();
    /// Push the current setup (map, team, bots, accuracy, ready) to a connected
    /// server. `publishLobby` false only updates the match settings; it is used
    /// after the server started the match so the client does not rejoin.
    void sendLobbySetup(bool freshMatch = false, bool publishLobby = true);
    /// Leave the open pre-match setup (back to map selection / disconnect).
    void leaveLobby();
    /// Server published the roster / ready state of one map's setup.
    void handleLobbyState(const LobbyStatePacket& packet);
    /// Every player in our setup pressed READY: start the agreed match.
    void handleLobbyStart(const LobbyStartPacket& packet);
    /// Find the mirrored setup for a map file, or null when there is none.
    const LobbyView* findLobby(const std::string& mapFile) const;
    /// Local player's roster name (Discord username, or "playerX").
    std::string playerDisplayName() const;
    /// Start the pending map with the current setup.
    void beginMatch();
    /// Bot counts for the current mode. Deathmatch has one shared pool, so
    /// every bot is started on side A (the AI ignores teams there); team modes
    /// use the Team A / Team B split from the setup screen.
    int setupBotsTeamA() const;
    int setupBotsTeamB() const;
    /// The old startSelectedMap() body: install the map and enter PLAYING.
    void startMatchNow(const std::string& mapFile);
    /// Apply a lobby state received from the server.
    void applyLobbyState(uint8_t team, uint8_t pool, uint8_t botsA,
                         uint8_t botsB, uint8_t accuracy, uint8_t maxAccuracy,
                         uint8_t matchFormat);
    /// True when a local (single-player) bot host is running.
    bool localBotsActive() const { return localBots_ != nullptr; }
    /// Create the single-player bot host on the freshly installed map.
    void startLocalBots();
    void stopLocalBots();
    /// Advance the local bot AI, copy bodies to remotePlayers and update the
    /// mode's team kill counters.
    void updateLocalBots(float deltaTime);
    /// Resolve damage from the player's shot/blast against a local bot.
    bool damageLocalBot(uint32_t id, float damage);

    // ── Match length / win conditions ───────────────────────────────────────
    int matchKillTarget() const;
    int matchRoundTarget() const;
    /// True when the current mode/format combination is a team score mode.
    bool matchUsesTeamScore() const;
    /// Evaluate the win condition after a kill or a round result. Sets
    /// matchOver_/matchWinner_ once and freezes the final state.
    void checkMatchEnd();
    /// Restart the current map with a reset scoreboard.
    void restartMatch();
    /// True while the round/gameplay timers must stay frozen.
    bool matchFrozen() const { return matchOver_; }
    
    /// Projectile structure for bullets
    struct Projectile {
        glm::vec3 position;
        glm::vec3 velocity;
        float lifetime;
        bool active;
        bool detonated; // Prevents double detonation
        uint32_t owner; // 0 = local player, other = remote player ID
        int type; // 0=pistol bullet, 1=grenade, 2=flashbang, 3=shotgun pellet, 4=sniper, 5=rpg, 6=gatling, 7=ap mine, 8=smoke, 9=flame puff
        ammo::Type ammoType = ammo::FMJ; ///< round profile used on impact
        /// Remaining wall-penetration power (see weapon_defs::wallPowerForShot).
        float wallPower = 0.0f;
        /// Damage multiplier left after punching through cover.
        float damageScale = 1.0f;
        int wallsPenetrated = 0;
        bool isMine = false;   ///< true once a type-7 mine has settled on the floor
        float armTimer = 0.0f; ///< seconds until a settled mine becomes live
        float mineY = 0.0f;    ///< resting height the mine sticks to
        /// Metres flown since spawn: drives range-based damage falloff.
        float distanceTravelled = 0.0f;
        /// A shrapnel fragment: it can hurt, but never fragments or burns
        /// again (otherwise one round would cascade into an explosion).
        bool isFragment = false;
        /// Explosion shrapnel: a small projectile that carries its own damage
        /// and stops on the first body / wall hit.
        bool isShrapnel = false;
        float shrapnelDamage = 0.0f;
        /// Flame-puff state (type 9): age / total life, current radius, and a
        /// deterministic turbulence seed. hitMask prevents one puff hitting
        /// the same body every frame (enemy bits 0-9, remote bits 10-25,
        /// local player bit 26).
        float age = 0.0f;
        float flameLife = 0.0f;
        float radius = 0.0f;
        float seed = 0.0f;
        uint32_t hitMask = 0;
        /// Timed-fuse grenade: bounces off walls / slides on the floor and
        /// detonates when fuseTimer reaches zero instead of on impact.
        bool timeFused = false;
        float fuseTimer = 0.0f;
        float fuseDuration = 0.0f;
        bool grounded = false;
        int bounces = 0;
        int groundTextureId = -1; ///< MapBlock::textureId of the floor it rests on
    };
    
    /// Bullet hole structure for wall impacts
    struct BulletHole {
        glm::vec3 position;
        glm::vec3 normal;
        float size;
        float lifetime;
    };

    /// Enemy structure for AI opponents (practice targets / undead)
    struct Enemy {
        float x, y, z;  // feet position
        float health;
        bool active;
        bool alive;
        float yaw = 0.0f;               ///< facing direction (camera convention)
        float pitch = 0.0f;             ///< aim pitch (weapon points at the player)
        uint8_t weaponId = 0;           ///< held weapon (WeaponType index)
        float deathTimer = 0.0f;        ///< > 0: dead but still collapsing on screen
        humanoid::Anim anim;            ///< walk / flinch / attack animation
        /// Incendiary damage-over-time left on this target.
        float burnTime = 0.0f;
        float burnDps = 0.0f;
        /// Undead metadata (practice targets keep the defaults).
        undead::Kind undeadKind = undead::WALKER;
        /// True for enemies spawned as undead (Undead mode or /undead spawn),
        /// so they render and run the undead AI even in other modes.
        bool undeadActor = false;
        float maxHealth = 50.0f;
        float attackCooldown = 0.0f;
        // Undead navigation + vertical motion state.
        std::vector<glm::vec3> navPath;
        int navIndex = 0;
        glm::vec3 navGoal{0.0f};
        float navRepathTimer = 0.0f;
        float verticalVelocity = 0.0f;
        float stuckTimer = 0.0f;
        /// Stationary reveal tracker: position anchor, time spent near it and
        /// active blink clock (-1 when not blinking).
        glm::vec3 revealAnchor{0.0f};
        float revealStationaryTime = 0.0f;
        float revealBlinkTime = -1.0f;
        /// Pathless wander toward the player (when no route exists).
        float wanderTimer = 0.0f;
        float wanderSide = 1.0f;
        // Special ability / status state for the expanded undead roster.
        float specialTimer = 0.0f;   ///< leap / grab / raise / scream / charge cooldown
        float flashTimer = 0.0f;     ///< flashed / stunned by a shield-bang
        float fuseTimer = 0.0f;      ///< Screamer detonation fuse (>0 armed)
        /// Riot-shield Shielder upgrades (always includes the window bit).
        uint16_t shieldFeatures = weapon_defs::UPG_SHIELD_WINDOW;
        int shieldWindowHits = weapon_defs::kShieldWindowMaxHits;
        float shieldAbilityCooldown = 0.0f;
        float sprintTimer = 0.0f;    ///< Stalker / Behemoth speed burst window
        float forcedRevealTimer = 0.0f; ///< Banshee / Stalker reveal pulse
        float exposedTimer = 0.0f;   ///< Wraith made vulnerable by fire recently
        bool airborne = false;       ///< ballistic leap / thrown body
        bool thrownAirborne = false; ///< this body is the Thrower's projectile
        bool airHitUsed = false;     ///< one contact hit per leap / throw
        glm::vec3 airVelocity{0.0f};
        float airTime = 0.0f;
        // Ghost Lady wave-10 boss state / glTF animation playback.
        undead::BossAnim bossAnim = undead::BossAnim::Idle;
        float bossAnimTime = 0.0f;
        float bossActionTimer = 0.0f;
        float bossActionDuration = 0.0f;
        float bossActionCooldown = 0.0f;
        float bossTurnCooldown = 0.0f;
        uint8_t bossPhase = 0;       ///< 0 full health, 1 crawl phase, 2 enraged
        uint8_t bossMode = 0;        ///< 0 standing, 1 crawling
        uint8_t bossAction = 0;      ///< active one-shot clip + 1, 0 = none
        uint8_t bossPending = 0;     ///< queued one-shot clip + 1
        uint8_t bossFlags = 0;       ///< hit applied / intro / transition
        bool showBossBar = false;    ///< wave-5 Phil / wave-10 Ghost Lady boss bar
        float sizeScale = 1.0f;      ///< per-enemy size variation (Phil the Stick)
    };

    /// One node of the undead navigation grid. Nodes exist per walkable
    /// surface level in each 1 m cell, so stairs, ramps and multi-storey
    /// buildings are connected by real geometry tests.
    struct UndeadNavNode {
        glm::vec3 feet{0.0f};
        int component = -1;
        std::vector<int> neighbors;
    };
    struct UndeadNav {
        const Map* map = nullptr;
        bool ready = false;
        float cellSize = 1.0f;
        glm::vec3 origin{0.0f};
        int cellsX = 0;
        int cellsZ = 0;
        std::vector<UndeadNavNode> nodes;
        std::vector<std::vector<int>> cellNodes;   ///< cell -> node indices
    };
    std::unique_ptr<UndeadNav> undeadNav_;
    
    /// Explosion structure for grenade effects
    struct Explosion {
        glm::vec3 position{0.0f};
        float scale = 0.0f;
        float maxScale = 0.0f;
        float lifetime = 0.0f;
        bool active = false;
        glm::vec3 color{1.0f, 0.45f, 0.1f};
        /// Lifetime tracking for the particle fireball / smoke renderer.
        float age = 0.0f;
        float duration = 0.0f; ///< <=0: initialise from lifetime on first update
        float seed = 0.0f;
    };

    /// A bullet tunnel punched through a smoke cloud. It fades out so the
    /// cloud closes again after a short while.
    struct SmokeHole {
        glm::vec3 start{0.0f};
        glm::vec3 end{0.0f};
        float life = 0.0f;
        float maxLife = 1.0f;
    };

    /// One live smoke screen. The visible volume is built from many puffs at
    /// render time; gameplay only needs the centre, radius and the holes.
    struct SmokeCloud {
        static constexpr int kMaxHoles = 12;
        glm::vec3 position{0.0f};  ///< centre of the cloud (not the canister)
        glm::vec3 velocity{0.0f};  ///< blast push, decays over time
        float radius = 5.2f;
        float height = 4.2f;
        float age = 0.0f;
        float lifetime = 18.0f;
        float seed = 0.0f;
        bool active = false;
        SmokeHole holes[kMaxHoles];
        int nextHole = 0;
    };
    /// A freshly thrown canister smokes for this long.
    static constexpr float kSmokeCloudLifetime = 18.0f;
    static constexpr float kSmokeCloudRadius = 5.2f;
    static constexpr float kSmokeCloudHeight = 4.2f;
    static constexpr int MAX_SMOKE_CLOUDS = 6;
    SmokeCloud smokeClouds[MAX_SMOKE_CLOUDS];

    /// Lingering toxic gas cloud from a gas grenade shell.
    struct GasCloud {
        bool active = false;
        glm::vec3 position{0.0f};
        glm::vec3 velocity{0.0f};
        float radius = 4.2f;
        float height = 3.4f;
        float age = 0.0f;
        float lifetime = 9.0f;
        float tickTimer = 0.0f;
        float dps = 14.0f;
        float seed = 0.0f;
    };
    static constexpr int MAX_GAS_CLOUDS = 6;
    GasCloud gasClouds_[MAX_GAS_CLOUDS];

    /// A short-lived marker where a tracer round was fired from. The bright
    /// trace shows enemies (and the player's own tracers tell bots) where the
    /// shot originated, so tracer ammunition trades stealth for visibility.
    struct TracerReveal {
        glm::vec3 position{0.0f};
        float life = 0.0f;
        float maxLife = 1.0f;
        uint32_t owner = 0;
        uint8_t team = 0;
        bool active = false;
    };
    static constexpr int MAX_TRACER_REVEALS = 16;
    TracerReveal tracerReveals[MAX_TRACER_REVEALS];
    
    /// Bomb structure for bomb defusal mode
    struct Bomb {
        glm::vec3 position;
        bool planted;
        bool defused;
        float plantTime;
        float explodeTime; // 20 seconds after planting
        float defuseTime; // 4 seconds to defuse
        float defuseProgress; // Progress of defusing (0 to 4)
        int plantingTeam; // Which team planted it
        bool active;
    };
    
    /// Bomb site structure (plant locations)
    struct BombSite {
        glm::vec3 position;
        glm::vec3 size;
        bool active;
        char label; // 'A' or 'B'
    };
    
    /// Maximum number of projectiles
    static const int MAX_PROJECTILES = 320;
    /// Maximum number of bullet holes
    static const int MAX_BULLET_HOLES = 100;
    /// Maximum number of enemies
    static constexpr int MAX_ENEMIES = 10;
    /// Slot filled by the most recent spawnEnemy() call (tests).
    int lastSpawnedEnemy_ = -1;
    /// Burning fuel pooled on the floor after a flame jet hits a surface.
    struct FirePatch {
        glm::vec3 position{0.0f};
        float radius = 1.0f;
        float age = 0.0f;
        float lifetime = 3.8f;
        float dps = 9.0f;
        float seed = 0.0f;
        bool active = false;
    };
    static const int MAX_FIRE_PATCHES = 32;
    FirePatch firePatches[MAX_FIRE_PATCHES];
    /// Maximum number of explosions
    static const int MAX_EXPLOSIONS = 10;
    /// Maximum number of bomb sites
    static const int MAX_BOMB_SITES = 4;
    
    /// Array of active projectiles
    Projectile projectiles[MAX_PROJECTILES];
    /// Swept-collision tracking: previous position per slot (reset on create)
    glm::vec3 projectilePrevPos[MAX_PROJECTILES];
    /// Whether projectilePrevPos has been initialised for this slot
    bool projectilePrevPosInitialized[MAX_PROJECTILES];
    /// Array of bullet holes on walls
    BulletHole bulletHoles[MAX_BULLET_HOLES];
    /// Array of enemies
    Enemy enemies[MAX_ENEMIES];
    /// Array of explosions
    Explosion explosions[MAX_EXPLOSIONS];
    /// Placed anti-personnel mines waiting on the ground for a victim.
    struct PlacedMine {
        glm::vec3 position;
        float armTimer = 0.0f;   ///< > 0: still arming, will not trigger yet
        bool active = false;
        uint32_t owner = 0;
        bool abilityTrip = false; ///< Saboteur trip mine (role ability)
        float blastDamage = 65.0f;
        float blastRadius = 4.0f;
    };
    static const int MAX_PLACED_MINES = 16;
    PlacedMine placedMines[MAX_PLACED_MINES];

    /// A weapon lying on the ground after being dropped, waiting to be picked
    /// back up (E). It rests on the floor like a physics prop.
    struct DroppedWeapon {
        WeaponType weapon = PISTOL;
        glm::vec3 position{0.0f};
        glm::vec3 velocity{0.0f};  ///< thrown velocity while airborne
        float lifetime = 0.0f;     ///< seconds left before it despawns
        float yaw = 0.0f;          ///< shield wall facing (camera yaw convention)
        bool active = false;
        bool settled = false;      ///< true once resting on the ground
        bool shieldWall = false;   ///< dropped SHIELD standing upright as cover
    };
    static const int MAX_DROPPED_WEAPONS = 8;
    DroppedWeapon droppedWeapons[MAX_DROPPED_WEAPONS];

    /// A dropped ammo box / loose belt of rounds waiting to be picked up (E).
    /// Undead kills (especially bosses/heavies) and manual weapon drops can
    /// leave these on the floor; picking one up refills that weapon's reserve.
    struct DroppedAmmo {
        ammo::Type ammoType = ammo::FMJ;
        WeaponType weapon = PISTOL;
        int rounds = 0;
        glm::vec3 position{0.0f};
        glm::vec3 velocity{0.0f};
        float lifetime = 0.0f;
        bool active = false;
        bool settled = false;
    };
    static constexpr int MAX_DROPPED_AMMO = 16;
    DroppedAmmo droppedAmmo[MAX_DROPPED_AMMO];

    /// A purchased Undead order falling under a parachute. The crate drifts
    /// with linear drag, lands on the floor and waits there until the player
    /// walks up to it and opens it (E). Opening grants the payload once.
    struct SupplyDrop {
        enum PayloadKind : uint8_t { PAYLOAD_ITEM = 0, PAYLOAD_UPGRADE, PAYLOAD_AMMO };
        bool active = false;
        bool landed = false;
        bool delivered = false;
        glm::vec3 position{0.0f};   ///< crate centre (rests ~0.3 above floor)
        glm::vec3 velocity{0.0f};
        float life = 0.0f;          ///< idle time left / fade after opening
        PayloadKind payload = PAYLOAD_ITEM;
        economy::Item item = economy::ITEM_NONE;
        WeaponType weapon = PISTOL;
        uint16_t upgrade = weapon_defs::UPG_NONE;
    };
    static const int MAX_SUPPLY_DROPS = 4;
    SupplyDrop supplyDrops[MAX_SUPPLY_DROPS];

    /// Simple cargo plane fly-by visual triggered when an order is placed.
    struct SupplyPlane {
        bool active = false;
        glm::vec3 position{0.0f};
        glm::vec3 velocity{0.0f};
        float life = 0.0f;
    };
    SupplyPlane supplyPlane_;

    /// Enemy ranged projectile (Spitter acid / similar).
    struct EnemyProjectile {
        bool active = false;
        glm::vec3 position{0.0f};
        glm::vec3 velocity{0.0f};
        float damage = 0.0f;
        float radius = 0.20f;
        float lifetime = 0.0f;
        int kind = 0;   ///< 0 acid, 1 scream bolt
        glm::vec3 color{0.55f, 0.85f, 0.20f};
    };
    static constexpr int MAX_ENEMY_PROJECTILES = 32;
    EnemyProjectile enemyProjectiles[MAX_ENEMY_PROJECTILES];

    /// Lingering poison cloud (Gas Ghoul).
    struct UndeadHazard {
        bool active = false;
        glm::vec3 position{0.0f};
        float radius = 2.2f;
        float remaining = 0.0f;
        float tickTimer = 0.0f;
        float dps = 5.0f;
    };
    static constexpr int MAX_UNDEAD_HAZARDS = 16;
    UndeadHazard undeadHazards[MAX_UNDEAD_HAZARDS];

    /// Undead survival run state (local offline run or host-authoritative run).
    int undeadWave_ = 0;
    int undeadSpawnQueue_[undead::KIND_COUNT] = {0, 0, 0, 0};
    int undeadSpawnsRemaining_ = 0;
    int undeadWaveTotal_ = 0;
    int undeadWaveKilled_ = 0;
    float undeadSpawnTimer_ = 0.0f;
    float undeadIntermission_ = undead::firstWaveDelaySeconds();
    bool undeadWaveActive_ = false;
    /// Kinds first seen in the current wave, shown in the top-left callout.
    std::vector<undead::Kind> undeadIntroKinds_;
    float undeadWaveIntroTimer_ = 0.0f;
    static constexpr float kUndeadWaveIntroSeconds = 9.0f;
    /// Bitmask of every kind that has appeared in an earlier wave this run.
    uint32_t undeadSeenKindsMask_ = 0;
    mutable int undeadPathSearches_ = 0;
    int undeadPathBudget_ = 2;   ///< A* searches allowed per frame
    /// Co-op host snapshot timer and local hunt target (nearest living human).
    float undeadNetSendTimer_ = 0.0f;
    uint32_t undeadTargetId_ = 0;
    glm::vec3 undeadTargetPos_{0.0f};
    bool undeadTargetIsLocal_ = true;
    bool undeadTargetAlive_ = true;
    /// Suppress local kill credit while the host applies a peer's hit action.
    bool undeadApplyingRemoteDamage_ = false;
    /// Keep the survival run + loot alive across a network respawn.
    bool preserveUndeadOnRespawn_ = false;
    /// Ambient groan timer and supply-shop order flash for UI polish.
    float undeadGroanTimer_ = 0.0f;
    float undeadOrderFlash_ = 0.0f;
    /// Array of bomb sites
    BombSite bombSites[MAX_BOMB_SITES];
    /// Bomb for bomb defusal mode
    Bomb bomb;
    /// Number of active projectiles
    int activeProjectiles;
    /// Slot filled by the last createProjectile() call (-1 when it failed).
    int lastCreatedProjectile_ = -1;
    /// Number of bullet holes
    int bulletHoleCount;
    /// Number of active enemies
    int activeEnemies;
    /// Number of bomb sites
    int activeBombSites;
    
    /// Player health
    float playerHealth;
    float playerMaxHealth;
    float playerDamageCooldown;
    /// Incendiary damage-over-time currently burning the local player.
    float playerBurnTime_ = 0.0f;
    float playerBurnDps_ = 0.0f;
    /// Throttle repeated flame hit sounds while a stream is engulfing a body.
    float flameHitSoundCooldown_ = 0.0f;

    // ── Match statistics (HUD) ─────────────────────────────────────────────
    /// Kills credited to the local player: practice bots plus remote players
    /// this client finished off. Reset when a map/match is installed.
    int kills_ = 0;
    /// Deaths of the local player in the current match.
    int deaths_ = 0;
    /// Round currently being played (1-based) and round wins per team.
    /// In deathmatch modes the team scores are kill counters.
    int roundNumber_ = 1;
    int teamAScore_ = 0;
    int teamBScore_ = 0;

    // ── Match format / pre-match setup ─────────────────────────────────────
    MatchFormat matchFormat_ = MATCH_FREE_PLAY;
    bool matchOver_ = false;
    int matchWinner_ = -1;        ///< 0/1 team, or the local player (DM) when 2
    bool matchEnterHeld_ = false; ///< edge guard for ENTER on the result screen
    std::string pendingMapFile_;  ///< map chosen in the map menu
    /// Team / bot setup (also the last values sent to a server). Team modes
    /// split the bots, deathmatch uses one shared bot count.
    int botSetupTeamA_ = 2;
    int botSetupTeamB_ = 2;
    int botSetupBots_ = 4;        ///< bots in non-team modes
    int botSetupAccuracy_ = 70;   ///< percent
    int serverBotPool_ = 0;       ///< bots the server has available
    int serverBotMaxAccuracy_ = 100;
    bool lobbyDirty_ = false;     ///< rows need a refresh after a server state
    bool lobbyReady_ = false;     ///< local READY toggle in the setup screen
    /// Every open map setup published by the server (map file -> roster).
    std::unordered_map<std::string, LobbyView> lobbyViews_;
    /// Single-player bot host (null in multiplayer / when bots are off).
    std::unique_ptr<LocalBotHost> localBots_;
    bool localBotsPending_ = false; ///< start after the requested map loads

    // ── First-person weapon viewmodel ──────────────────────────────────────
    float weaponBobTime_ = 0.0f;     ///< walk-cycle phase
    float weaponBobAmount_ = 0.0f;   ///< 0..1, eased by movement speed
    float weaponRecoil_ = 0.0f;      ///< 0..1 kick that decays after a shot
    float weaponSwitch_ = 0.0f;      ///< 0..1 lower-the-gun switch animation
    /// Weapon control: 1 = perfectly steady, 0 = badly suppressed. Being hit
    /// or caught in a nearby blast lowers it; it recovers over a short delay.
    float weaponControl_ = 1.0f;
    float weaponControlDelay_ = 0.0f;
    /// 0..1 sprint bloom: moving fast costs accuracy until the player settles.
    float sprintBloom_ = 0.0f;

    /// Apply suppression from a hit / nearby blast.
    void registerSuppression(float amount);
    /// Current accuracy factor (1 = steady) used to widen local shots.
    float effectiveWeaponControl() const;
    /// Recover control and sprint bloom between frames.
    void updateWeaponControl(float deltaTime);
    /// Accumulated gatling barrel spin angle (radians), advanced while firing.
    float gatlingSpinAngle_ = 0.0f;
    float weaponSwayX_ = 0.0f;       ///< smoothed mouse-look sway
    float weaponSwayY_ = 0.0f;
    /// Seconds left in the "inspect weapon" viewmodel animation (0 = idle).
    /// Pressing the inspect binding starts it; shooting or switching weapons
    /// cancels it so it never delays gameplay.
    float weaponInspect_ = 0.0f;
    static constexpr float kWeaponInspectDuration = 2.4f;
    /// Knife / melee light-attack animation clock (seconds left, 0 = idle).
    float meleeLight_ = 0.0f;
    static constexpr float kMeleeLightDuration = 0.34f;
    /// Knife / melee heavy-attack animation clock (seconds left, 0 = idle).
    float meleeHeavy_ = 0.0f;
    static constexpr float kMeleeHeavyDuration = 0.52f;
    float lastViewYaw_ = 0.0f;       ///< previous frame's look direction
    float lastViewPitch_ = 0.0f;
    /// Tracks the reload state across frames so the swap sound starts once.
    bool weaponWasReloading_ = false;
    /// Riot shield state: viewport durability, broken flag, flash cooldown and
    /// short visual timers for the viewmodel/block feedback.
    int shieldWindowHits_ = weapon_defs::kShieldWindowMaxHits;
    bool shieldWindowBroken_ = false;
    float shieldFlashCooldown_ = 0.0f;
    float shieldFlashAnim_ = 0.0f;
    float shieldBlockFlash_ = 0.0f;

    // ── Player body ───────────────────────────────────────────────────────────
    // Player positions (local, remote, bots) are feet positions; the camera
    // sits eyeHeight above them and the body box spans the whole character.
    // Bodies and hit detection share these numbers so what you see is what
    // you can hit.
    static constexpr float eyeHeight   = 1.6f;   ///< standing camera / eye above the feet
    static constexpr float bodyWidth   = 0.8f;   ///< body box width and depth
    static constexpr float bodyHeight  = 1.8f;   ///< standing body box height
    static constexpr float crouchBodyHeight = 1.2f;
    static constexpr float proneBodyHeight  = 0.65f;
    static constexpr float crouchEyeHeight  = 1.05f;
    static constexpr float proneEyeHeight   = 0.35f;

    /// The local player's stance changes the body box, the eye height and the
    /// movement speed. Sneak is held (CTRL), lie/crawl (C) is a toggle.
    enum Stance {
        STANCE_STANDING,
        STANCE_CROUCHING,
        STANCE_PRONE
    };
    Stance stance_ = STANCE_STANDING;
    /// Smoothed camera height so crouching / lying down eases instead of
    /// snapping the view to the floor.
    float eyeHeightCurrent_ = eyeHeight;

    /// Eye / body dimensions for the current stance.
    float currentEyeHeight() const;
    float currentBodyHeight() const;
    float currentBodyCenterHeight() const;
    /// Dimensions for a networked actor's advertised stance (0/1/2).
    static float bodyHeightForStance(uint8_t stance);
    static float eyeHeightForStance(uint8_t stance);
    /// True when a body of `height` fits at `feet` (used to stand up).
    bool bodyFitsHeight(const glm::vec3& feet, float height) const;
    /// True when the local player may stand up here (no low ceiling).
    bool canStandAtPlayer() const;
    /// Distance from a shot projectile to the nearest body surface below which
    /// the shot counts as a hit.
    static constexpr float bodyHitSlack = 0.15f;
    /// Height above the feet at which a shot or explosion is aimed at a body
    /// (chest height), used for hits that carry no reliable height (grenades).
    static constexpr float bodyCenterHeight = bodyHeight * 0.5f;
    /// Grenade blast: damage falls off linearly to 0 at the radius. A body
    /// only half a block from the blast (eye-thrown grenades land mid-air)
    /// should still take most of it, so the radius is a bit larger than the
    /// visible fireball.
    float explosionRadius_ = 4.0f;
    float explosionDamage_ = 65.0f;

    /// Bomb defusal round clock in offline play. Multiplayer uses the
    /// server's authoritative ROUND_TIME instead.
    static constexpr float kLocalBombRoundTime = 115.0f;

    /// Upward speed of a jump (m/s). With gravity 9.8 that is a 0.8 m peak.
    static constexpr float kJumpSpeed = 4.0f;
    
    /// Screen damage effect
    float damageEffectTime; // Time remaining for damage screen effect

    // Footstep state (see updateFootsteps)
    float footstepTimer = 0.0f;      ///< time since the last step
    int   footstepIndex = 0;         ///< cycles footstep_1..4
    bool  wasOnGround = true;        ///< ground contact on the previous frame
    float fallTime = 0.0f;           ///< seconds spent falling (landing volume)
    float footstepPitch = 1.0f;      ///< slows down when wading in water
    bool  underwater = false;        ///< camera under the water surface
    /// Downhill momentum on slopes steeper than the walkable limit.
    glm::vec3 slopeSlideVelocity_{0.0f};
    /// Visual-only vertical offset that softens stair/kerb step snaps.
    float stepSmoothOffset_ = 0.0f;
    float gunshotPitch = 1.0f;       ///< random pitch per shot (not identical)
    std::string activeMusic_;        ///< music track requested last ("" none)
    
    /// Network multiplayer
    NetworkClient* networkClient;
    bool multiplayerMode;

    /// Connect-screen feedback: why the last attempt failed / session dropped.
    std::string serverConnectError_;
    /// Drop a live session that receives nothing for this long (seconds).
    static constexpr float kServerTimeoutSeconds = 5.0f;
    /// Report a lost server from the last network pump.
    void connectionLossDetected();
    /// Address/port of the current (or last attempted) session.
    bool hasServerSession() const;

    /// Background map loading + CPU task pool (sized from the hardware).
    MapLoader mapLoader_;
    ThreadPool threadPool_;

    // ── Map selection cover preview ───────────────────────────────────────
    // A separate map instance is loaded for the selected map so the cover
    // camera stored in its .map file can be rendered behind the map list.
    MapLoader previewMapLoader_;
    std::unique_ptr<Map> previewMap_;
    std::string previewRequestedFile_;
    std::string previewLoadedFile_;
    bool previewWorldInstalled_ = false;
    /// Poll the preview loader and swap the renderer world for the selected
    /// map's cover view (called once per frame while in the menus).
    void updateMapPreview();
    /// Put the game's own map back into the renderer after a cover preview.
    void restoreWorldAfterPreview();
    /// Cancel/drop the map preview when leaving the map-selection flow.
    void clearMapPreview();

    /// Performance profile. 0 = Low (minimal GPU/CPU work), 1 = Balanced
    /// (default), 2 = High (prepared on load, smaller CPU spikes).
    int perfLevel = 1;
    int playerCount; // Number of connected players including self
    
    /// Remote players (for multiplayer)
    struct RemotePlayer {
        uint32_t id;
        glm::vec3 position;
        glm::vec3 velocity;
        glm::vec3 renderPosition; // For smooth interpolation
        float yaw, pitch;
        float health;
        bool isDead;
        bool active;
        uint8_t team = 0; ///< server-assigned team (0 = Team A, 1 = Team B)
        uint8_t stance = 0; ///< 0 standing, 1 crouching, 2 prone
        uint8_t weaponId = 0; ///< held weapon (WeaponType index), from the server
        bool pilotingDrone = false; ///< body holds the FPV drone remote
        uint32_t stateSequence = 0; ///< newest applied PlayerState sequence
        humanoid::Anim anim; ///< walk / air / flinch / shooting animation
    };
    static const int MAX_REMOTE_PLAYERS = 16;
    RemotePlayer remotePlayers[MAX_REMOTE_PLAYERS];

    /// Burn bookkeeping for remote bodies / offline bots. The server owns
    /// online remote health, so damage-over-time is only applied locally to
    /// bodies this client simulates.
    struct RemoteBurn {
        float time = 0.0f;
        float dps = 0.0f;
        float tickAccum = 0.0f;
    };
    RemoteBurn remoteBurns_[MAX_REMOTE_PLAYERS];

    // ── glTF assets (player / bomb / first-person weapons) ──────────────────
    // Shared model data; each actor owns a GltfInstance with its own pose.
    std::unique_ptr<GltfModel> playerModel_;
    std::unique_ptr<GltfModel> undeadModels_[undead::KIND_COUNT];
    std::unique_ptr<GltfModel> bombModel_;
    std::unique_ptr<GltfModel> weaponModels_[weapon_defs::kWeaponCount];  ///< indexed by WeaponType
    GltfInstance remoteModelAnims[MAX_REMOTE_PLAYERS];
    GltfInstance localPlayerBodyAnim_;
    humanoid::Anim localPlayerBodyAnimState_;
    GltfInstance enemyModelAnims[MAX_ENEMIES];
    GltfInstance undeadModelAnims_[MAX_ENEMIES];
    int undeadModelAnimKind_[MAX_ENEMIES] = {};
    GltfInstance bombModelAnim_;
    // Free-play vehicles (models are shared; each placed vehicle has an instance).
    std::unique_ptr<GltfModel> vehicleModels_[vehicles::TYPE_COUNT];
    GltfInstance vehicleInstances_[vehicles::kMaxActive];
    std::unique_ptr<GltfModel> centauroInteriorModel_;
    GltfInstance centauroInteriorInstance_;
    vehicles::Vehicle vehicleList_[vehicles::kMaxActive];
    int vehicleCount_ = 0;
    int activeVehicle_ = -1;       ///< index of the vehicle the local player is in
    int vehicleSeat_ = 0;          ///< seat index (driver, gunner, commander, passengers)
    bool vehicleInteractPressed_ = false;
    bool vehicleSeatPressed_ = false;
    bool vehicleUpgradePressed_ = false;
    bool vehicleCupolaPressed_ = false;
    float vehicleThrottleInput_ = 0.0f;
    float vehicleSteerInput_ = 0.0f;
    float vehicleDriverLookYaw_ = 0.0f;
    float vehicleDriverLookPitch_ = 0.0f;
    float vehicleAuxLookYaw_ = 0.0f;   ///< commander/passenger look relative to hull
    float vehicleAuxLookPitch_ = 0.0f;
    float vehicleCamYawPrev_ = 0.0f;
    float vehicleCamPitchPrev_ = 0.0f;
    bool vehicleAmmoKeyHeld_[4] = {false, false, false, false};
    bool vehicleWeaponSlotHeld_[5] = {false, false, false, false, false};
    bool vehiclePassengerFireHeld_ = false;
    bool vehiclePassengerReloadHeld_ = false;
    bool vehicleCommanderFireHeld_ = false;
    std::string vehicleToast_;
    float vehicleToastTimer_ = 0.0f;
    PropLibrary propLibrary_;
    GltfInstance weaponModelAnims_[weapon_defs::kWeaponCount];
    /// Model-space bounds, used to fit each weapon into a buy-menu tile.
    glm::vec3 weaponModelMin_[weapon_defs::kWeaponCount]{};
    glm::vec3 weaponModelMax_[weapon_defs::kWeaponCount]{};
    bool weaponModelBounds_[weapon_defs::kWeaponCount]{};
    int playerIdleClip_ = -1;
    int playerWalkClip_ = -1;
    int playerShootClip_ = -1;
    int playerJumpClip_ = -1;
    int playerHitClip_ = -1;
    int playerDeathClip_ = -1;
    int bombBlinkClip_ = -1;
    /// Load assets/models/*.glb and bind the per-actor animation instances.
    void initModels();

    // ── Free-play vehicles ────────────────────────────────────────────────
    void initVehicleModels();
    void resetVehiclesForMap();
    void clearVehicleOccupancy();
    bool vehiclesAvailable() const;
    int nearestVehicleIndex(float maxDistance = 2.6f) const;
    bool enterVehicle(int index, int seat = 0);
    void exitVehicle();
    void switchVehicleSeat();
    void upgradeNearbyVehicle();
    bool processVehicleInput(float deltaTime);
    void updatePlayerVehicle(float deltaTime);
    void applyVehicleRunOver(const vehicles::Vehicle& v,
                             const vehicles::Spec& sp);
    void renderVehicles();
    void renderVehicleHUD();
    bool fireVehicleWeapon();
    bool fireCommanderMg();
    bool firePassengerWeapon();
    void cyclePassengerWeapon(int direction);
    void ensurePassengerWeaponAllowed();
    bool vehicleCurrentSeatCanAim() const;
    vehicles::SeatRole currentVehicleSeatRole() const;
    glm::vec3 computeVehicleAimPoint(const glm::vec3& origin,
                                     const glm::vec3& forward,
                                     float maxDistance) const;
    glm::vec3 rotateAroundTurret(const vehicles::Spec& spec, float turretYaw,
                                 const glm::vec3& point) const;
    glm::vec3 commanderMgMuzzleWorld(const vehicles::Vehicle& v,
                                     const vehicles::Spec& spec) const;
    bool vehiclePlacementBlocked(const glm::vec3& pos, float yaw,
                                 const vehicles::Spec& spec) const;
    bool vehicleGunSightActive() const;
    void renderVehicleGunSight();
    bool spawnVehicle(vehicles::Type type, const glm::vec3& position, float yaw);
    bool despawnVehicleByName(const std::string& name);
    // Detachable stationary M20 rifle (Vespa 150 TAP)
    struct DeployedRifle {
        bool active = false;
        glm::vec3 groundPos{0.0f};
        float yaw = 0.0f;
        float pitch = 0.0f;
        float cooldown = 0.0f;
        int ammoIndex = 0;
        float recoilKick = 0.0f;
        float recoilYawDir = 0.0f;
    };
    static constexpr int kMaxDeployedRifles = 8;
    static constexpr float kM20MountHeight = 0.95f;
    DeployedRifle deployedRifles_[kMaxDeployedRifles];
    int activeDeployedRifle_ = -1;
    float deployedAimYaw_ = 0.0f;
    float deployedAimPitch_ = 0.0f;
    float deployedPrevCamYaw_ = 0.0f;
    float deployedPrevCamPitch_ = 0.0f;
    std::unique_ptr<GltfModel> m20RifleModel_;
    GltfInstance deployedRifleInstances_[kMaxDeployedRifles];
    int nearestDeployedRifle(float maxDistance) const;
    bool deployRifleFromVehicle(int vehicleIndex);
    bool deployStationaryRifleAt(const glm::vec3& base, float yaw);
    bool enterDeployedRifle(int index);
    void exitDeployedRifle();
    bool processDeployedRifleInput(float deltaTime);
    void updateDeployedRifle(float deltaTime);
    bool fireDeployedRifle();
    void renderDeployedRifles();
    // Multiplayer vehicle sync
    void sendLocalNetworkVehicleState();
    void applyRemoteVehicleState(const VehicleStatePacket& packet);
    void applyRemoteVehicleDamage(const VehicleDamagePacket& packet);
    void flushPendingRemoteVehicleStates();
    std::map<int, VehicleStatePacket> pendingRemoteVehicleStates_;
    bool vehicleHasRemoteOccupant(const vehicles::Vehicle& v) const;
    bool remoteIdInVehicle(uint32_t id) const;
    int lastSentNetworkVehicle_ = -1;
    bool suppressVehicleDamageBroadcast_ = false;
    bool checkProjectileVehicleCollision(Projectile& projectile);
    void applyVehicleDamage(int index, float damage, ammo::Type ammoType,
                            const glm::vec3& sourcePos,
                            const glm::vec3& hitPoint,
                            const glm::vec3& impactDir,
                            bool explosion, int projectileType = -1);
    void damageVehicleModule(int index, int module, float amount);
    void destroyVehicle(int index);
    void applyExplosionToVehicles(const glm::vec3& position, float radius,
                                  float damage, ammo::Type ammoType);
    void updateVehicleModules(float deltaTime);
    glm::vec3 vehicleImpactPointFromSource(int index,
                                           const glm::vec3& sourcePos) const;
    /// Select and blend the player's idle/walk/shoot/death clips.
    void posePlayerInstance(GltfInstance& instance, const humanoid::Anim& anim,
                            uint8_t stance = 0);
    /// Bend the player skeleton into a crouch or prone pose on top of the
    /// active clip (the asset ships no stance clips).
    void applyPlayerStancePose(GltfInstance& instance, uint8_t stance);
    /// Bone node indices of playerModel_ (-1 when the asset is unavailable).
    int playerHipsNode_ = -1;
    int playerSpineNode_ = -1;
    int playerHeadNode_ = -1;
    int playerUpperLegLNode_ = -1;
    int playerUpperLegRNode_ = -1;
    int playerLowerLegLNode_ = -1;
    int playerLowerLegRNode_ = -1;
    int playerFootLNode_ = -1;
    int playerFootRNode_ = -1;
    int playerHandRNode_ = -1;  ///< right hand (the held weapon is anchored here)

    /// Upright body box of a player at `feet` (feet = bottom centre).
    /// `height` defaults to the standing body; pass currentBodyHeight() for
    /// the local player so crouching / lying down really lowers the hit box.
    static void bodyBox(const glm::vec3& feet, glm::vec3& boxMin, glm::vec3& boxMax,
                        float height = bodyHeight);
    /// Distance from `point` to a body box at `feet` (0 = inside).
    static float distanceToBody(const glm::vec3& point, const glm::vec3& feet,
                                float height = bodyHeight);
    /// True when `point` is inside (or within `slack` of) the body at `feet`.
    static bool pointHitsBody(const glm::vec3& point, const glm::vec3& feet, float slack,
                              float height = bodyHeight);

    /// Result of sweeping a projectile's frame segment against a body box.
    struct ProjectileSweepHit {
        bool hit = false;
        float t = 0.0f;         ///< 0..1 along the segment (0 = segment start)
        glm::vec3 point{0.0f};  ///< first contact on the (fattened) body box
    };
    /// Swept projectile-vs-body test. The body box is fattened by `radius`, so
    /// a fast shot cannot tunnel between two frames and grazes still connect.
    static ProjectileSweepHit sweepProjectileAgainstBody(const glm::vec3& from,
                                                         const glm::vec3& to,
                                                         const glm::vec3& feet,
                                                         float radius,
                                                         float height = bodyHeight);

    /// Stance-aware body box in the actor's local frame. Standing / crouching
    /// use a centred upright box; prone lies forward from the feet, matching
    /// the rotated model.
    static void stanceBodyLocalBox(uint8_t stance, glm::vec3& boxMin,
                                   glm::vec3& boxMax);
    static glm::vec3 worldToBodyLocal(const glm::vec3& point, const glm::vec3& feet,
                                      float yawDeg);
    static glm::vec3 bodyLocalToWorld(const glm::vec3& local, const glm::vec3& feet,
                                      float yawDeg);
    /// Distance from `point` to a ranged player's stance-aware body box.
    static float distanceToStanceBody(const glm::vec3& point, const glm::vec3& feet,
                                      float yawDeg, uint8_t stance);
    /// Swept shot against the stance-aware, yaw-oriented remote body box.
    static ProjectileSweepHit sweepProjectileAgainstStanceBody(
        const glm::vec3& from, const glm::vec3& to, const glm::vec3& feet,
        float yawDeg, float radius, uint8_t stance);

    /// Start of a projectile's current frame segment: its last checked
    /// position (seeded with the spawn position on creation).
    glm::vec3 projectileSegmentStart(const Projectile& projectile) const;
    /// Move `feet` to the nearest position where the body does not overlap
    /// geometry and rests on a floor. Returns false if no such spot was found.
    bool placeAtSafePosition(glm::vec3& feet, float searchRadius = 1.5f) const;
    /// World-space AABB of the player body standing at `feet`.
    void bodyBounds(const glm::vec3& feet, glm::vec3& mn, glm::vec3& mx) const;
    /// True when the body standing at `feet` overlaps solid geometry.
    bool bodyBlockedAt(const glm::vec3& feet) const;
    /// True when an axis-aligned body box overlaps any active vehicle hull.
    bool bodyBoxOverlapsVehicle(const glm::vec3& mn, const glm::vec3& mx) const;
    /// Nudge a body horizontally out of a small wall/side overlap. Keeps the
    /// current height and returns false when no nearby horizontal spot clears.
    bool resolveBodyPenetration(glm::vec3& feet) const;
    /// Move the body for one frame: `horizontalSpeed` * dt along X/Z, and
    /// playerVelocity.y * dt vertically, colliding as a rigid box.
    void movePlayerBody(float dt, const glm::vec3& horizontalSpeed);
    /// One frame's horizontal step (X then Z), sliding along blocked axes.
    void horizontalSweep(glm::vec3& feet, glm::vec3& mn, glm::vec3& mx, float dx, float dz);
    /// One frame's vertical step, resting on / stopping at surfaces.
    void verticalSweep(glm::vec3& feet, glm::vec3& mn, glm::vec3& mx, float dy, bool falling);
    /// Highest real (possibly sloped) surface under the body footprint at
    /// `min.y`. `maxRise` looks above the feet, `maxDrop` below it.
    bool groundSurfaceUnderBox(const glm::vec3& min, const glm::vec3& max,
                               float maxDrop, float maxRise,
                               float& height, glm::vec3& normal) const;
    /// True for floors the player can walk up (normal within 40 deg of up).
    static bool isWalkableSlope(const glm::vec3& normal);
    /// Floor support: a surface at most kGroundSnap below the feet.
    bool isSupportedAt(const glm::vec3& feet) const;
    /// Strict floor contact for jump take-off: within a few centimetres of the
    /// surface. isOnGround() allows the walking ground snap (0.35 m), which
    /// would let a falling body jump again while still visibly in the air.
    bool isTouchingFloor() const;
    /// Can the player start a jump right now? (standing, not already rising)
    bool isOnGround() const;
    /// Largest step up/down that still counts as standing on a surface.
    static constexpr float kGroundSnap = 0.35f;
    /// Stairs/kerbs can be climbed up to this height, and followed down while
    /// walking. Larger than kGroundSnap so continuous staircases stay smooth.
    static constexpr float kStepHeight = 0.6f;
    /// Walkable slope limit: 40 degrees from vertical (cos 40 deg).
    static constexpr float kMaxWalkableSlopeCos = 0.7660444f;
    /// World position of the remote player `id` (feet), false when unknown.
    bool getRemotePlayerFeet(uint32_t id, glm::vec3& feet) const;

    /// Connection time of each local shot that may still be in flight.
    std::chrono::steady_clock::time_point lastLocalShot_;

    /// Remote-player PVP bookkeeping, indexed like remotePlayers.
    struct PvpRemote {
        float lastHitTime = 0.0f;   ///< timestamp of the last bullet/pellet hit
        float health = 100.0f;      ///< health as this client believes it
        int   damageSent = 0;       ///< damage reported but not yet confirmed
        bool  pending = false;      ///< damageSent still in flight
        bool  killSoundPlayed = false; ///< kill "bling" already played for this life
        std::chrono::steady_clock::time_point sentAt; ///< when it was sent
    };
    PvpRemote pvpRemotes_[MAX_REMOTE_PLAYERS];
    /// Time windows (seconds) of the client-side PVP checks.
    static constexpr float pvpDuplicateHitWindow = 0.05f;
    static constexpr float pvpReportReconcileWindow = 1.0f;
    static constexpr float pvpShotTravelTime = 2.0f;

    /// Player damage that is not tied to a projectile (explosions, falling).
    /// Applies the damage and resolves death on both ends of the session.
    void applyPlayerDamage(float damage, ammo::Type ammoType = ammo::FMJ);
    /// Tell the server about damage this client applied to itself (own
    /// grenade, fall, round explosion), so the authoritative death matches.
    void reportLocalDamage(float damage, uint8_t weaponId = 0);
    /// Local death: stop the player and tell the server (it respawns us).
    void dieLocally();
    /// Respawn outside of a round cycle (multiplayer hit ENTER).
    void respawnLocally();
    /// Bots are local practice targets: they do not exist in multiplayer.
    void clearBots();
    void updateRemotePlayerDeath(float deltaTime);
    /// Resolve our own shot against remote players' bodies; true on a hit.
    bool checkProjectileRemoteCollision(Projectile& projectile);

    void checkExplosionRemoteCollision(const glm::vec3& position, float radius,
                                       float damage, ammo::Type ammoType = ammo::FMJ);
    void renderRemotePlayers();
    /// Advance remote players' walk / air / hit / shooting animation state.
    void updateRemoteAnimations(float deltaTime);
    
    /// Server connection
    std::string serverAddress;
    uint16_t serverPort;
    bool enteringServerAddress;
    int serverConnectSelection;

    /// LAN server discovery (UDP broadcast)
    struct DiscoveredServer {
        std::string name;
        std::string ip;
        uint16_t port;
        float lastSeenSeconds;
    };
    socket_t discoverySocketFd;
    float discoveryTimeSeconds;
    float discoverySendCooldown;
    std::vector<DiscoveredServer> discoveredServers;
    int discoveredSelection;
    bool focusServerList;
    std::unordered_map<std::string, size_t> discoveredIndexByKey;

    /// Map Editor
    float editorSpeed = 15.0f;
    glm::vec3 editorGridPos = glm::vec3(0.0f);
    glm::vec3 editorBlockSize = glm::vec3(2.0f, 2.0f, 2.0f);
    int editorSelectedTexture = 1;
    int editorPropIndex = 0;      ///< selected prop model in the current filter
    int editorPropScroll = 0;     ///< first visible row in the prop list
    std::string editorPropCategory = "forest";  ///< selected prop main type
    std::string editorRockVariation = "plain";  ///< rocks material variation
    std::string editorRockKind = "small";       ///< rocks size/type
    bool editorShowGrid = true;
    float editorGridSize = 1.0f;
    float editorBlockOffset = 5.0f;  // Distance in front of player for block placement
    float editorBlockRotation = 0.0f;  // Y-axis rotation for blocks
    float editorBlockPitch = 0.0f;      // X-axis rotation (pitch) for blocks

    /// Editor tool: what the left mouse button does in the 3D view.
    enum class EditorTool {
        Build,   ///< place a block (the brush)
        Paint,   ///< recolor the aimed block with the selected texture
        Erase,   ///< delete the aimed block / spawn point / prop
        Pick,    ///< copy the aimed block into the brush
        Spawn,   ///< place spawn points / bomb sites
        Prop     ///< place a glTF prop model from the catalog
    };
    EditorTool editorTool = EditorTool::Build;

    /// Modal panels of the editor UI.
    enum class EditorModal {
        None,
        Save,      ///< name the map and save it
        NewMap,    ///< blank map: name, size and starter room
        OpenMap,   ///< pick an existing map file to edit
        Confirm,   ///< unsaved-changes prompt
        Help       ///< controls reference
    };
    EditorModal editorModal = EditorModal::None;

    /// Action waiting for the unsaved-changes prompt.
    enum class EditorPending { None, NewMap, OpenMap, Exit };
    EditorPending editorPending = EditorPending::None;

    // Editor UI state (the panels are drawn in game_editor.cpp).
    bool editorDirty = false;            ///< changed since the last save
    bool editorSnapToGrid = true;        ///< snap free placement to the grid
    bool editorShowSpawns = true;        ///< draw spawn markers
    std::string editorMapName = "UNTITLED";
    std::string editorFileName = "untitled";   ///< file stem, no .map
    std::string editorNameInput = "UNTITLED";  ///< text field in Save/New dialogs
    std::string activeMapFile_;          ///< file currently installed (menu/editor)
    std::string editorToast;             ///< transient message at the bottom
    double editorToastUntil = 0.0;
    double editorBlink = 0.0;
    int editorOpenSelection = 0;         ///< highlighted row in the OPEN dialog
    int editorNewSize = 1;               ///< 0=small, 1=medium, 2=large
    bool editorNewStarter = true;        ///< add floor/walls/spawns
    std::string editorNewName = "NEW MAP";
    /// Wheel notches queued by scrollCallback() for the editor.
    int pendingEditorScroll_ = 0;
    /// True while the right mouse button drives the editor camera.
    bool editorLookActive_ = false;
    /// True when the left button started on a panel (must not paint).
    bool editorUiCapture_ = false;
    /// Undo is pushed once per stroke, not once per held brush stamp.
    bool editorStrokeActive_ = false;
    double editorLastBrushTime_ = 0.0;
    /// Result of the aim ray for the current frame.
    bool editorAimValid_ = false;
    bool editorAimHit_ = false;
    int editorAimBlock_ = -1;
    int editorAimProp_ = -1;
    glm::vec3 editorAimPoint_{0.0f};
    glm::vec3 editorAimNormal_{0.0f, 1.0f, 0.0f};
    /// True while the editor has dropped into the map for a quick playtest.
    bool editorPlaytesting_ = false;
    GameMode editorPlaytestMode_ = DEATHMATCH;
    glm::vec3 editorPlaytestCamPos_{0.0f};
    float editorPlaytestYaw_ = 0.0f;
    float editorPlaytestPitch_ = 0.0f;
    /// Key-edge bookkeeping for the editor (one full keyboard scan per frame,
    /// so text input and shortcuts cannot leak pressed keys between screens).
    bool editorKeyCur_[GLFW_KEY_LAST + 1] = {};
    bool editorKeyPrev_[GLFW_KEY_LAST + 1] = {};
    std::string editorNameBeforeEdit_;

    /// A complete, restorable copy of the editable map data.
    struct EditorSnapshot {
        std::vector<MapBlock> blocks;
        std::vector<MapProp> props;
        std::vector<SpawnPoint> spawnPoints;
        std::vector<TeamSpawn> teamSpawns;
        std::vector<BombSiteData> bombSites;
        glm::vec3 dimensions{20.0f, 5.0f, 20.0f};
        bool hasCover = false;
        glm::vec3 coverPosition{0.0f};
        float coverYaw = 0.0f;
        float coverPitch = 0.0f;
    };
    std::vector<EditorSnapshot> editorUndo_;
    std::vector<EditorSnapshot> editorRedo_;
    static constexpr size_t kEditorUndoLimit = 40;

    /// Open the editor on the current map.
    void enterEditor();
    /// Leave the editor for the main menu (cursor restored).
    void leaveEditor();
    /// Save the editor map under a display name / file stem.
    bool saveEditorMap(const std::string& name);
    /// Load `assets/maps/<file>` into the editor (no match reset).
    bool editorOpenMapFile(const std::string& file);
    /// Build a blank/starter map from the New Map dialog.
    void editorCreateNewMap();
    /// Ask for a destructive action, prompting when there are unsaved edits.
    void editorRequestNew();
    void editorRequestOpen();
    void editorRequestExit();
    void editorResolvePending(bool discard);
    /// Transient toast message (seconds).
    void editorShowToast(const std::string& text, double seconds = 2.5);
    /// Snapshot / restore for undo+redo.
    EditorSnapshot editorCaptureState() const;
    void editorRestoreState(const EditorSnapshot& snapshot);
    void editorPushUndo();
    void editorUndo();
    void editorRedo();
    /// Rebuild the GPU world batch after geometry edits.
    void editorRebuildWorld();
    /// Queue the glTF props of `map` for this frame.
    void renderMapProps(Map* map);
    /// True on the frame `key` went down (editor input).
    bool editorKeyPressed(int key) const;
    /// True while `key` is held.
    bool editorKeyDown(int key) const;
    /// Copy the current keyboard state into the edge tracker.
    void syncEditorKeyEdges();
    /// Apply the current tool to the aim result.
    void editorApplyTool();
    /// Drop into the map as a player from the aimed spot / editor camera.
    void editorStartPlaytest();
    /// Return from a playtest to the editor (camera restored).
    void editorStopPlaytest();

    /// Editor spawn point placement mode
    enum EditorSpawnMode {
        SPAWN_NONE,          // Normal block placement
        SPAWN_DEATHMATCH,     // Place DM spawn points
        SPAWN_TEAM_A,        // Place Team A (Red) spawn points
        SPAWN_TEAM_B,        // Place Team B (Blue) spawn points
        SPAWN_BOMB_SITE_A,   // Place Bomb Site A
        SPAWN_BOMB_SITE_B    // Place Bomb Site B
    };
    EditorSpawnMode editorSpawnMode = SPAWN_NONE;
    
    /// Bomb Defusal Mode
    bool bombDefusalMode; // Whether bomb defusal mode is active
    int attackingTeam; // Which team is planting (0 = Team A, 1 = Team B)
    bool roundActive; // Whether a round is currently in progress
    float roundTime; // Time elapsed in current round
    float roundEndTimer; // Countdown before next round starts after bomb explodes
    int teamADeaths; // Number of deaths for Team A
    int teamBDeaths; // Number of deaths for Team B
    bool spectatorMode; // Whether player is in spectator mode
    int spectatorTarget; // Index of player being spectated (-1 = free cam)
    bool isPlanting; // Whether player is currently planting
    bool isDefusing; // Whether player is currently defusing
    float plantProgress; // Progress of planting (0 to 3)
    float defuseProgress; // Progress of defusing (0 to 4)
    /// Server-owned round results are applied once per round (client HUD /
    /// effects must not fire endRound() again for every periodic state packet).
    bool serverRoundEnded;
    uint32_t serverBombRoundId_ = 0; ///< last server round id applied
    uint32_t lastLocalStateSequence_ = 0; ///< ignore stale own death/respawn
    /// Seconds of invulnerability left after spawning. PvP damage is blocked
    /// by the server's own copy; this covers local damage sources (bots,
    /// blasts, falls) and the client-side death handling.
    float spawnProtectionTimer_ = 0.0f;
    static constexpr float kSpawnProtectionSeconds = 1.0f;
    /// The server already put us back on our feet while a menu was open. The
    /// local respawn waits until the player returns to the round.
    bool respawnPending_ = false;
    /// A round finished while a menu was open: its next round (which respawns
    /// everyone) starts as soon as the player is back in the match.
    bool pendingRoundStart_ = false;
    /// The pending round was already started by the server; on return only
    /// the local reset is missing (no round-start packet may be sent again).
    bool pendingRoundStartFromServer_ = false;
    int roundWinner;
    RoundEndReason roundEndReason;
    /// Authoritative seconds left to plant (from BombStatePacket).
    float roundTimeLeft;

    /// Shooting cooldown
    float shootCooldown;
    
    /// Weapon system
    float pistolCooldown;
    float shotgunCooldown;
    
    /// Ammo system
    int pistolAmmo;
    int shotgunAmmo;
    int grenadeCount;
    int flashbangCount;
    int apMineCount;
    int smokeGrenadeCount;
    
    /// Simple grenade system (using projectile array)
    float grenadeCooldown;
    float flashbangCooldown;
    
    /// Flashbang effect system
    float flashEffectTime;
    bool isFlashed;
    
    /// Game modes
    bool infiniteAmmoMode;
    bool showFps;
    int  maxFps;
    bool vsyncEnabled;
    int  fpsFrameCount;
    float fpsTimer;
    int  fpsDisplayValue;
    GameMode currentGameMode;
    int playerTeam; // 0 = Team A/Red, 1 = Team B/Blue (team-based modes)

    // ── Role selection (pre-round class screen in team modes) ──────────────
    roles::Role localRole_ = roles::NONE;                  ///< local player's pick
    std::unordered_map<uint32_t, roles::Role> remoteRoles_; ///< id -> role
    /// Role id highlighted in the selection overlay.
    int classSelectIndex_ = 1;
    /// Seconds left to pick before the game auto-locks a free role.
    float classSelectTimer_ = 0.0f;
    /// False while humans are still picking; true once bots may fill in.
    bool classSelectBotsFilled_ = false;
    /// True while the board was opened to switch classes mid-match.
    bool classSelectSwitch_ = false;
    /// Role held before a mid-match switch (restored when the board is cancelled).
    roles::Role roleBeforeSwitch_ = roles::NONE;
    /// Edge tracking for the overlay's raw key handling.
    bool classSelectEnterHeld_ = false;
    /// True once the player confirmed (ENTER) and is waiting for the clock.
    bool classSelectLocked_ = false;
    /// One-shot guard: the match-start class board only opens once per map.
    bool roleSelectShownForMatch_ = false;

    // ── Economy / buy menu (paid in bomb defusal + undead) ──────────────────
    /// True when money, the buy phase and round loadouts are active.
    bool isEconomyMode() const { return economy::isEconomicMode(static_cast<int>(currentGameMode)); }
    /// True when the current mode is the survival Undead mode.
    bool isUndeadMode() const { return currentGameMode == UNDEAD; }
    /// True when purchases cost money (Bomb Defusal and Undead).
    bool isPaidMode() const { return isEconomyMode() || isUndeadMode(); }
    int money_ = economy::kStartingMoney;
    int armor_ = 0;                 ///< 0..100 kevlar vest
    bool defuseKit_ = false;
    int lossStreak_ = 0;            ///< consecutive losses (loss bonus)
    /// Owned loadout. In non-economic modes every weapon is always owned.
    bool hasPrimaryShotgun_ = true;
    bool hasPrimarySniper_ = false;
    bool hasPrimaryRpg_ = false;
    bool hasPrimaryGatling_ = false;
    bool hasPrimaryFlamethrower_ = false;
    bool hasPrimaryGrenadeLauncher_ = false;
    bool hasHEGrenade_ = true;
    bool hasFlashbang_ = true;
    bool hasAPMine_ = false;
    bool hasSmokeGrenade_ = false;
    /// The sidearm slot carries exactly one pistol: the starter PISTOL or the
    /// bought PRO_PISTOL. Acquiring the pro pistol replaces the starter pistol
    /// (and swapping back replaces it in turn) instead of holding both.
    bool hasProPistol_ = false;
    /// The melee slot holds exactly one weapon (knife by default). Buying an
    /// axe / mace / lunge mine replaces it, like the primary slot.
    WeaponType meleeWeapon_ = KNIFE;
    /// The first round of a fresh economic match hands out grenades.
    bool firstEconomyRound_ = true;
    /// Seconds left in the current round's buy window.
    float buyTimeLeft_ = economy::kSinglePlayerFreezeTime + economy::kBuyGraceSeconds;
    /// Freeze duration before a round starts (server-configured online, 10 s
    /// offline).
    float freezeTime_ = economy::kSinglePlayerFreezeTime;
    /// Seconds since the current round started (server-authoritative online).
    float roundAge_ = 0.0f;
    /// The player moved after the freeze period: the buy window is closed for
    /// the rest of the round.
    bool buyWindowClosed_ = false;
    /// True while the round-start freeze blocks movement / jumping.
    bool isRoundFrozen() const {
        return isEconomyMode() && roundActive && roundAge_ < freezeTime_;
    }
    /// Last weapon held in the primary slot (key 1 cycles owned primaries).
    WeaponType lastPrimary_ = PUMP_SHOTGUN;
    /// Last weapon held in the sidearm slot (key 2 toggles pistol / pro pistol).
    WeaponType lastSidearm_ = PISTOL;
    /// Last grenade-type throwable held (HE / Flashbang / AP Mine). Key 4
    /// re-equips it instead of falling back to HE when only other types exist.
    WeaponType lastGrenade_ = GRENADE;

    /// Selected ammunition per weapon id. Each weapon has its own list (a
    /// sniper buys rifle rounds, an RPG buys warheads).
    ammo::Type weaponAmmo_[weapon_defs::kWeaponCount] = {};
    /// Bought upgrades, indexed by WeaponType (weapon_defs::Upgrade bits).
    uint16_t weaponUpgrades_[weapon_defs::kWeaponCount] = {};
    /// True once this life died; the next economic round starts without the
    /// bought loadout. Survival keeps it (CS-style).
    bool diedThisRound_ = false;
    /// Ammunition selected for one weapon.
    ammo::Type weaponAmmo(WeaponType weapon) const;
    /// Select a compatible round / warhead for one weapon.
    void setWeaponAmmo(WeaponType weapon, ammo::Type type);
    /// Push every stored selection onto its live weapon instance.
    void applyWeaponAmmo();
    /// Match-start / loadout-loss reset: FMJ for guns, HE for the RPG.
    void resetWeaponAmmo();
    /// Weight of the currently carried gear (primary, sidearm, melee, grenades,
    /// armour). Drives the movement and jump penalties.
    float loadoutWeight() const;
    float loadoutMovementScale() const;
    float loadoutJumpScale() const;
    /// Push the stored upgrade masks onto the live weapon instances.
    void applyWeaponUpgrades();
    void clearWeaponUpgrades();
    void setWeaponUpgrade(WeaponType weapon, uint16_t upgrade, bool owned);
    uint16_t weaponUpgradeMask(WeaponType weapon) const;

    /// True when the held / requested weapon belongs to the player loadout.
    bool weaponOwned(WeaponType weapon) const;
    /// Live infinite-ammo flag for the current mode (forced off when economic).
    void refreshWeaponInfiniteAmmo();
    /// Refill every weapon to the ammo a fresh round starts with.
    void refillAllAmmo();
    /// Reset the per-round loadout (pistol + knife, plus round-1 grenades).
    void resetRoundLoadout();
    /// Reset money / ownership for a brand-new match or mode change.
    void resetEconomyForMatch();

    // ── Role selection ─────────────────────────────────────────────────────
    /// True when the ROLE SELECT setting is on (all modes have classes; only
    /// the team modes enforce one unique class per team).
    bool roleSelectionEnabled() const {
        return gameSettings_.roleSelect && !isUndeadMode();
    }
    /// Clear this round's picks so the menu opens with a fresh board.
    void resetRoleRound();
    /// Open the timed class-selection overlay (only in role-enabled matches).
    void openClassSelect();
    /// Reopen the picker during a match to switch classes (non-round modes at
    /// any time, round-based modes only in the buy phase).
    void openClassSelectForSwitch();
    /// True when the current mode/time allows a mid-match class change.
    bool canChangeRoleNow() const;
    /// True when the role is enabled in SETTINGS > ROLES.
    bool roleAllowed(int role) const;
    /// Finish selection: apply the local role and hand control back.
    void closeClassSelect();
    /// Timer, auto-pick on expiry, and bot filling after humans locked.
    void updateClassSelect(float deltaTime);
    /// Keyboard / mouse input for the overlay.
    void processClassSelectInput(float deltaTime);
    /// Draw the overlay (world is rendered behind it).
    void renderClassSelect();
    /// Card rectangle in virtual UI coordinates.
    void classSelectCardRect(int role, float& x, float& y, float& w, float& h) const;
    /// Lock `role` for the local player if it is still free on their team.
    bool pickLocalRole(roles::Role role);
    /// Fill every team's remaining slots with bots (after the humans picked).
    void fillBotRoles();
    /// True when every human on the local team has locked a role.
    bool localTeamHumansLocked() const;
    /// True when `role` is already held by someone else on `team`.
    bool teamRoleTaken(int team, int role, uint32_t ignoreId = 0) const;
    /// Apply the local role's passives / free gear to the current life.
    void applyRoleLoadout();
    /// Mid-match switch: health limits follow the new role, but no round
    /// stipend / free armor / free gear is handed out (no switching exploit).
    void applyRoleSwitchLoadout();
    /// Grenade-type limit for the local role (economy::kMaxGrenadeTypes when
    /// roles are off).
    int roleGrenadeTypeLimit() const;
    /// Movement multiplier for the local role (1.0 when no role is active).
    float roleMovementScale() const;
    /// Lifetime multiplier for enemy tracer reveals (RECON sees them longer).
    float roleTracerRevealScale() const;
    /// Handle an authoritative / relayed role pick from the server.
    void applyRemoteRolePick(uint32_t playerId, int role);

    // ── Class signature abilities + role shop ──────────────────────────────
    struct AbilityGadget {
        enum Kind : uint8_t {
            AIRSTRIKE = 0,
            HEAL_STATION,
            MOTION_SENSOR,
            SCOUT_DRONE,
            KAMIKAZE_DRONE,
            EMP_DRONE,
            BREACH_CHARGE,
            DECOY
        };
        bool active = false;
        Kind kind = AIRSTRIKE;
        glm::vec3 position{0.0f};
        glm::vec3 velocity{0.0f};
        float timer = 0.0f;      ///< fuse / remaining lifetime
        float interval = 0.0f;   ///< pulse / multi-blast spacing
        float radius = 0.0f;
        float strength = 0.0f;
        float phase = 0.0f;      ///< animation / collision phase
        float yaw = 0.0f;        ///< drone FPV heading
        float pitch = 0.0f;      ///< drone FPV pitch
        float health = 0.0f;
        float maxHealth = 0.0f;
        float eventTimer = 0.0f; ///< collision / network staleness timer
        float humTimer = 0.0f;   ///< next positional rotor hum tick
        uint32_t owner = 0;
        uint8_t team = 0;
        bool remote = false;     ///< replicated from another player
        int blasts = 0;          ///< remaining air-strike impacts
        bool strong = false;
        bool shaped = false;
    };
    static constexpr int MAX_ABILITY_GADGETS = 24;
    AbilityGadget abilityGadgets_[MAX_ABILITY_GADGETS];

    struct DynamicWall {
        bool active = false;
        glm::vec3 position{0.0f};
        glm::vec3 scale{0.0f};
        float rotation = 0.0f;
        float health = 0.0f;
        float lifetime = 0.0f;
    };
    static constexpr int MAX_DYNAMIC_WALLS = 8;
    DynamicWall dynamicWalls_[MAX_DYNAMIC_WALLS];

    /// Bitset of purchased role-shop items (roles::roleItemMask).
    uint16_t roleItems_ = 0;
    /// Upgrades granted temporarily by the current class passive (e.g. the
    /// Assaulter's free extended magazines) so switching class can remove them.
    uint16_t roleGrantedUpgrades_[weapon_defs::kWeaponCount] = {};
    int roleItemsRole_ = 0;      ///< role the purchased items belong to
    float abilityCooldown_ = 0.0f;
    float abilityBuffTime_ = 0.0f;   ///< generic timed buff (rush/bulwark/steady)
    float periscopeTime_ = 0.0f;
    float grenadeLauncherCooldown_ = 0.0f;
    bool grenadeAimArc_ = true;
    int strongAirstrikeUsed_ = 0;
    int engineer50calUsed_ = 0;
    int reviveStimUsed_ = 0;
    int reconDesignatorUsed_ = 0;
    int breachChargesUsed_ = 0;
    int saboteurTrapsUsed_ = 0;
    int saboteurDecoysUsed_ = 0;
    int kamikazeUsed_ = 0;
    int empUsed_ = 0;
    /// FPV drone piloting state (local player's drone + camera).
    int localDroneIndex_ = -1;
    int pilotedGadget_ = -1;
    float preDroneYaw_ = 0.0f;
    float preDronePitch_ = 0.0f;
    float droneNetSendTimer_ = 0.0f;
    int lastSpawnedGadget_ = -1;
    // Drone Operator remote selector overlay.
    bool droneRemoteOpen_ = false;
    int droneRemoteSelection_ = 0;
    bool droneRemoteUpHeld_ = false;
    bool droneRemoteDownHeld_ = false;
    bool droneRemoteLeftHeld_ = false;
    bool droneRemoteRightHeld_ = false;
    bool droneRemoteConfirmHeld_ = false;
    bool droneRemoteCancelHeld_ = false;

    bool roleAbilityAvailable() const;
    /// Reset per-life/per-round ability state (gadgets, walls, cooldowns).
    /// `clearPurchases` also clears role-shop ownership (new match).
    void resetRoleAbilityState(bool clearPurchases);
    void updateRoleAbilities(float deltaTime);
    void updateRoleGadgets(float deltaTime);
    bool activateRoleAbility();
    void renderRoleGadgets();
    void renderRoleAimArc();
    bool roleAbilityHudText(std::string& text, glm::vec3& color) const;
    bool periscopeActive() const;
    bool roleSteadyAimActive() const;
    bool pilotingDrone() const;
    bool roleAbilityKeyDown() const;
    bool processDroneInput(float deltaTime);
    void enterDronePilot(int gadgetIndex);
    void exitDronePilot();
    void detonateDrone(int gadgetIndex, bool fromImpact);
    void destroyDrone(int gadgetIndex, bool explode);
    void damageDrone(int gadgetIndex, float damage, uint32_t attackerId);
    void spawnDroneBangFx(const glm::vec3& position, int kind, bool empPulse);
    bool checkProjectileDroneCollision(Projectile& projectile, const glm::vec3& from);
    void sendDroneStateForGadget(const AbilityGadget& gadget, bool active,
                                 bool detonated);
    void sendLocalDroneNetworkState();
    void applyRemoteDroneState(const DroneStatePacket& packet);
    void applyRemoteDroneDamage(const DroneDamagePacket& packet);
    void renderDroneHud();
    void openDroneRemote();
    void closeDroneRemote();
    void processDroneRemoteInput();
    void renderDroneRemote();
    bool launchRoleDroneKind(int kind);
    bool droneOptionAvailable(int option) const;
    void debugDroneRemoteRowRect(int index, float& x, float& y, float& w,
                                 float& h) const;
    bool roleHasSecondaryAbility() const;
    bool activateSecondaryAbility();
    bool roleSecondaryHudText(std::string& text, glm::vec3& color) const;
    void renderLocalPilotBody();
    void renderActorDroneRemote(const glm::mat4& actorRoot,
                                GltfInstance& actorPose, float yaw, float pitch,
                                const glm::vec3& tint, bool viewmodelPass = false);
    float roleIncomingDamageScale() const;
    float roleExplosiveSelfDamageScale() const;
    int roleAbilityUsesLeft() const;

    bool hasRoleItem(economy::Item item) const {
        return (roleItems_ & roles::roleItemMask(item)) != 0;
    }
    void grantRoleItem(economy::Item item) {
        roleItems_ = static_cast<uint16_t>(roleItems_ | roles::roleItemMask(item));
    }
    bool applyRoleShopItem(economy::Item item, bool free);
    void applyRolePassiveWeapons(bool refill);
    bool applyRoleShopUpgrade(economy::Item item);
    void clearRoleItemsForNewMatch();

    /// Build the aimed ground target (or camera hit point) for placement.
    glm::vec3 abilityAimPoint(float maxDistance) const;
    void spawnAbilityBlast(const glm::vec3& position, float radius,
                           float damage, float selfScale, bool shaped = false);
    bool spawnAbilityGadget(const AbilityGadget& gadget);
    bool placeDynamicWall(const glm::vec3& position, float yaw);
    void removeDynamicWall(int index);
    void clearDynamicWalls();
    void markReconTarget(const glm::vec3& position);
    bool deployStationaryRifle();
    void healLocalPlayer(float amount);
    /// Open / close the buy screen.
    bool canOpenBuyMenu() const;
    void openBuyMenu();
    void closeBuyMenu();
    /// Buy one item (free in every non-economic mode). Online economic buys
    /// are validated by the server: the request is sent and the authoritative
    /// EconomyStatePacket updates the local state.
    void buyItem(economy::Item item);
    /// Sell an owned item (right-click in the buy menu). Refunds the full
    /// price. The equipment rows (pistol/knife) and the starter grenades are
    /// not sellable. Returns true when something was actually sold.
    bool sellItem(economy::Item item);
    /// Server-authoritative apply of a sell (money refund + loadout removal).
    bool applySellItem(economy::Item item, bool free);

    /// One tile of the Counter-Strike-style buy screen.
    struct BuyEntry {
        economy::Item item = economy::ITEM_NONE;
        std::string label;
        std::string value;      ///< "$1500", "OWNED", "FREE"
        bool owned = false;
        bool available = true;
        int column = 0;
        int row = 0;
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;  ///< screen rect
    };
    /// One row of the right-click weapon upgrade panel.
    struct UpgradeEntry {
        uint16_t upgrade = weapon_defs::UPG_NONE;
        std::string label;
        std::string value;
        bool owned = false;
        bool available = false;
        /// Ammunition rows appear in their own block below the attachments.
        bool ammoRow = false;
        bool ammoHeader = false;
        ammo::Type ammoType = ammo::FMJ;
        economy::Item ammoItem = economy::ITEM_NONE;
        float x = 0.0f, y = 0.0f, w = 0.0f, h = 0.0f;
    };
    /// Recompute the grid entries (prices / owned flags / tile rects).
    void buildBuyMenuEntries();
    /// Move the selection within the grid (column / row steps).
    void moveBuySelection(int deltaColumn, int deltaRow);
    /// Draw the buy screen (call with the UI projection active).
    void renderBuyMenu();
    /// Keyboard / mouse input while the buy screen is open.
    void processBuyMenuInput(float deltaTime);

    /// Queue the 3D weapon thumbnails for the buy-grid tiles. They are drawn
    /// in the viewmodel pass, before the menu panels, so the tile layout leaves
    /// a transparent preview window for each model.
    void renderBuyMenuWeaponPreviews();
    /// Right-click upgrade panel for the hovered weapon.
    bool openUpgradePanel(economy::Item item);
    void closeUpgradePanel();
    void buildUpgradeEntries();
    void moveUpgradeSelection(int delta);
    void renderUpgradePanel();
    void buyUpgrade(uint16_t upgrade);
    bool applyWeaponUpgrade(WeaponType weapon, uint16_t upgrade, bool free);
    /// Buy / select one compatible ammunition type for `weapon`.
    bool applyAmmoPurchase(WeaponType weapon, economy::Item item, bool free);
    void buyAmmo(WeaponType weapon, economy::Item item);

    std::vector<BuyEntry> buyEntries_;
    int buySelection_ = 0;
    std::vector<UpgradeEntry> upgradeEntries_;
    bool upgradePanelOpen_ = false;
    WeaponType upgradeWeapon_ = PISTOL;
    int upgradeSelection_ = 0;
    float upgradePanelTop_ = 0.0f;
    float upgradePanelHeight_ = 0.0f;

    /// Apply a purchase locally (offline / free mode). False when it is not
    /// possible (not owned money, buy phase over, already owned).
    bool applyBuyItem(economy::Item item, bool free);
    /// Credit a kill / round result to the local economy (offline only).
    void awardKillMoney();
    void awardRoundMoney(int winner);
    /// Apply kevlar to incoming damage (damage is reduced in place).
    void absorbArmor(float& damage, ammo::Type ammoType = ammo::FMJ);
    
    /**
     * @brief Update player physics including gravity and collisions
     * 
     * @param deltaTime Time since last frame
     */
    void updatePlayerPhysics(float deltaTime);

    /// Build the optional rigid-body sandbox from the current map.
    void initPhysicsProps();
    /// Step the sandbox and recycle props that fell out of the world.
    void updatePhysicsProps(float deltaTime);
    /// Draw the dynamic props as oriented boxes.
    void renderPhysicsProps();
    /// Toggle the sandbox (F8) and throw a first burst when enabling it.
    void togglePhysicsProps();
    /// Drop one box above the player, aimed slightly forward.
    void spawnPhysicsProp(const glm::vec3& position, const glm::vec3& velocity);
    /// Throw a handful of boxes in front of the camera (F9).
    void throwPhysicsProps();
    
    /**
     * @brief Handle player jumping
     * 
     * Sets upward velocity when player is on ground and not already jumping
     */
    void handleJump();
    
    /**
     * @brief Shoot projectile from current weapon
     */
    void shoot();
    /// True for the melee slot weapons (knife, axe, mace, lunge mine).
    static bool isMeleeWeapon(WeaponType weapon) {
        return weapon == KNIFE || weapon == BATTLE_AXE ||
               weapon == MACE || weapon == LUNGE_MINE || weapon == SHIELD;
    }
    /// Resolve one melee attack against bodies/bots in front of the player.
    /// `heavy` picks the slower, harder right-mouse attack (and its animation).
    void meleeAttack(float damage, float range, float facingDot, bool heavy);
    /// One-use lunge mine: forward blast that hurts the user a little.
    void lungeMineAttack();
    // ── Riot shield ─────────────────────────────────────────────────────────
    /// Left-click shield kick/bashes with `damage` (15, or 50 with spikes).
    void shieldKick(float damage);
    /// Right-click flash stripes: flashbang burst that never blinds the user.
    void shieldFlash();
    /// Fire the carried sidearm while the shield is up (Sidearm Carrier).
    bool shieldFireSidearm();
    /// True while the carried sidearm still has any ammunition.
    bool shieldSidearmHasAmmo() const;
    /// Sidearm weapon instance according to the owned sidearm.
    Weapon* shieldSidearm() const;
    /// True while the shield protects the player from the front.
    bool shieldProtectionActive() const;
    /// Reduce/absorb an incoming frontal hit; returns remaining damage.
    float shieldApplyIncomingDamage(float damage, ammo::Type ammoType,
                                    const glm::vec3* sourcePos,
                                    const glm::vec3* hitPoint, bool melee);
    /// Place the dropped shield upright as cover (returns false if pool full).
    bool spawnShieldWall(const glm::vec3& position, float yaw);
    /// Stop a projectile on a deployed shield wall. Returns true when blocked.
    bool checkShieldWallProjectile(Projectile& projectile,
                                   const glm::vec3& from, const glm::vec3& to);
    /// Select one of the five number-key slots (0 = primary ... 4 = flash).
    void selectWeaponSlot(int slot);
    
    /**
     * @brief Switch to the given weapon (no-op if already holding it)
     */
    void switchWeapon(WeaponType weapon);
    /// Cycle to the next (+1) / previous (-1) weapon with the mouse wheel.
    void cycleWeapon(int direction);
    /// Wheel notches accumulated by scrollCallback(), consumed in gameplay.
    int pendingWeaponScroll_ = 0;
    /// Re-send an active plant / defuse request so a dropped UDP packet does
    /// not silently cancel the interaction (multiplayer is server-owned).
    float bombInteractResend_ = 0.0f;
    /// Last server-reported plant/defuse actor (0 = none). While another
    /// player or bot owns the interaction, the local client must not restart
    /// its own request (which would replay the start sound every frame).
    uint32_t serverPlantActor_ = 0;
    uint32_t serverDefuseActor_ = 0;
    
    /**
     * @brief Shoot specific weapon types
     */
    void shootPistol();
    void shootShotgun();
    void throwGrenade();
    void throwFlashbang();
    /// Place an armed anti-personnel mine at `near` (snapped to the ground).
    /// Returns false when the placed-mine pool is full.
    bool placeApMine(const glm::vec3& nearPos);
    /// Grenade types the player currently owns, in slot-4 then slot-5 order.
    /// (HE / Flashbang / AP Mine / Smoke, at most economy::kMaxGrenadeTypes.)
    void ownedGrenadeTypes(WeaponType out[4], int& count) const;
    /// Tick placed mines: arm delay, proximity trigger, and blast on contact.
    void updatePlacedMines(float deltaTime);
    /// Draw the placed mines lying on the ground.
    void renderPlacedMines();
    /// Drop the held weapon onto the ground as a visible prop (G).
    void dropWeapon();
    /// Pick up the nearest dropped weapon on the ground (E).
    void pickupWeapon();
    /// Primary weapon currently in the loadout, or -1 when the slot is empty.
    int ownedPrimaryWeapon() const;
    /// Drop one owned weapon type onto the ground as a physics pickup.
    bool spawnDroppedWeaponPickup(WeaponType weapon, const glm::vec3& position,
                                  const glm::vec3& velocity, float lifetime = 30.0f);
    /// Drop a weapon that was replaced from the loadout just in front of the
    /// player.
    void dropReplacedWeapon(WeaponType weapon);
    /// Put a weapon in its inventory slot, keeping the slot rules: one
    /// primary, one sidearm, one melee and at most two distinct grenade
    /// types. When the slot is already taken the previous weapon is dropped
    /// on the ground instead of being silently kept. Returns true when the
    /// loadout changed; `autoEquip` switches to the new weapon.
    bool acquireWeapon(WeaponType weapon, bool dropReplaced, bool autoEquip = true);
    /// Switch to the always-present fallback sidearm (pro pistol if owned,
    /// otherwise the starter pistol).
    void equipFallbackSidearm();
    /// Follow how many different grenade types the player owns (max 2).
    int grenadeTypeCount() const {
        return (hasHEGrenade_ ? 1 : 0) + (hasFlashbang_ ? 1 : 0) +
               (hasAPMine_ ? 1 : 0) + (hasSmokeGrenade_ ? 1 : 0);
    }
    /// True when buying the given grenade would exceed the 2-type limit.
    bool grenadePurchaseBlocked(WeaponType weapon) const;
    /// Age dropped weapons (fade / despawn) and draw them on the ground.
    void updateDroppedWeapons(float deltaTime);
    void renderDroppedWeapons();
    /// Spawn / age / render / collect dropped ammo pickups.
    bool spawnAmmoDrop(const glm::vec3& position, WeaponType weapon,
                       ammo::Type ammoType, int rounds,
                       const glm::vec3& launch = glm::vec3(0.0f));
    void maybeDropUndeadAmmo(const Enemy& enemy);
    bool pickupAmmo();
    void updateDroppedAmmo(float deltaTime);
    void renderDroppedAmmo();
    /// Live weapon instance for a WeaponType (nullptr when not allocated).
    Weapon* weaponInstance(WeaponType weapon) const;
    
    /**
     * @brief Create simple explosion at position
     *
     * @param position Blast position (drawn and heard there)
     * @param source The projectile that exploded, when there is one: only
     *               the local player's own grenade damages the local player
     *               (relayed blasts are resolved by the network code)
     */
    void createSimpleExplosion(glm::vec3 position, const Projectile* source = nullptr);
    
    /**
     * @brief Create flashbang effect at position
     */
    void createFlashbangEffect(glm::vec3 position, bool blindLocal = true);

    /// Pop a smoke canister and start a new smoke screen there.
    void spawnSmokeCloud(const glm::vec3& position);
    /// Spawn a lingering toxic gas cloud from a gas grenade shell.
    void spawnGasCloud(const glm::vec3& position);
    /// Advance gas cloud ages and periodic damage ticks.
    void updateGasClouds(float deltaTime);
    /// Draw the gas clouds.
    void renderGasClouds();
    /// Detonate an EMP grenade: blue pulse, stun enemies / bots in radius.
    void detonateEmpGrenade(const glm::vec3& position);
    /// Advance cloud ages, drift and close bullet holes again.
    void updateSmokeClouds(float deltaTime);
    /// Draw the smoke volume as many soft, semi-transparent puffs.
    void renderSmokeClouds();
    /// Punch a bullet tunnel through every cloud the segment crosses.
    void carveSmokeHoles(const glm::vec3& from, const glm::vec3& to,
                         float holeRadius);
    /// Push nearby smoke away from an explosion.
    void pushSmokeFromBlast(const glm::vec3& position, float radius,
                            float strength);

    // ── Ammunition effects ───────────────────────────────────────────────────
    /// Damage a hit deals after range falloff, used by both the practice and
    /// remote hit paths.
    float ammoDamage(const Projectile& projectile, float zoneMultiplier) const;
    /// Spray fragments around a shrapnel / frangible impact. Damages other
    /// bodies in a forward cone and leaves a short visible fragment burst.
    /// The directly hit enemy/remote index can be excluded so the primary
    /// target does not take a second cone hit on top of the bullet damage.
    void applyFragmentationCone(Projectile& projectile, const glm::vec3& impact,
                                const glm::vec3& direction,
                                int excludeEnemy = -1,
                                int excludeRemote = -1);
    /// Apply or refresh an incendiary burn on a practice target.
    void applyBurnToEnemy(Enemy& enemy, float dps, float duration);
    /// Start a burn on the local player (incendiary rounds).
    void applyBurnToPlayer(float dps, float duration);
    /// Tick every burn (enemies, remote bodies this client owns, local player).
    void updateBurns(float deltaTime);
    /// Register a tracer reveal marker where a tracer round was fired.
    void addTracerReveal(const glm::vec3& origin, uint32_t owner, uint8_t team,
                         float lifetime = 1.8f);
    /// Age tracer markers and draw them as thin glowing beams.
    void updateTracerReveals(float deltaTime);
    void renderTracerReveals();

    // ── Flamethrower ────────────────────────────────────────────────────────
    /// Emit one fuel tick (main jet + secondary wisp) from the camera muzzle.
    /// Returns true when at least one burning puff was created.
    bool emitFlamethrowerJet(float spreadScale);
    /// Advance one burning fuel puff: drag, buoyancy, turbulence, swept body
    /// hits, wall/floor collisions and fuel pooling.
    void updateFlameParticle(int index, float deltaTime);
    /// Turn a surface impact into a short-lived ground fire patch, merging
    /// with an existing nearby patch so a continuous stream does not stack
    /// dozens of overlapping damage zones.
    void spawnFirePatch(const glm::vec3& position, float radius);
    /// Age ground fire, apply fire damage / burn refresh to bodies in it.
    void updateFirePatches(float deltaTime);
    /// Draw burning puffs / pooled ground fire with alpha-blended volumes.
    void renderFlameProjectiles();
    void renderFirePatches();
    
    /**
     * @brief Update flashbang effect
     */
    void updateFlashbangEffect(float deltaTime);
    
    /**
     * @brief Stop a relayed bullet on our own body (damage comes from the
     *        shooter).
     *
     * @param projectile The relayed projectile to check
     * @return true if it hit our body and was deactivated
     */
    bool checkProjectilePlayerBody(Projectile& projectile);
    
    /**
     * @brief Damage local player
     */
    void damagePlayer(float damage, ammo::Type ammoType = ammo::FMJ,
                      const glm::vec3* sourcePos = nullptr,
                      const glm::vec3* hitPoint = nullptr,
                      bool melee = false, bool shieldBlockable = true,
                      int projectileType = -1);
    
    /**
     * @brief Render flashbang effect
     */
    void renderFlashbangEffect();
    
    /**
     * @brief Update all active explosions
     * 
     * @param deltaTime Time since last frame
     */
    void updateExplosions(float deltaTime);
    
    /**
     * @brief Render all active explosions
     */
    void renderExplosions();
    
    /**
     * @brief Update all active projectiles
     * 
     * @param deltaTime Time since last frame
     */
    void updateProjectiles(float deltaTime);
    
    /**
     * @brief Check projectile collision with walls
     * 
     * @param projectile The projectile to check
     * @return true if hit wall, false otherwise
     */
    bool checkProjectileCollision(Projectile& projectile);
    /// True when a wall between the segment start and `to` stops the bullet.
    /// Successful penetration consumes power / damage and returns false.
    bool projectileWallBetween(Projectile& projectile, const glm::vec3& from,
                               const glm::vec3& to);
    /// Total solid-wall path length between two points (thermal occlusion).
    float wallThicknessBetween(const glm::vec3& from, const glm::vec3& to) const;

    /// Draw the actual enemy / remote-player models as white heat silhouettes
    /// through the scope; their brightness fades with wall thickness.
    void renderThermalEnemies(const glm::mat4& view, const glm::mat4& projection);
    /// Draw screen-space thermal-style silhouettes for stationary undead while
    /// their 3-flash reveal blip is active (visible through all geometry).
    void renderUndeadReveals(const glm::mat4& view, const glm::mat4& projection);
    /// Top-left callout for undead kinds appearing for the first time this wave.
    void renderUndeadWaveIntro();
    
    /**
     * @brief Create a bullet hole on a wall
     * 
     * @param position Impact position
     * @param normal Wall normal vector
     */
    void createBulletHole(const glm::vec3& position, const glm::vec3& normal);
    
    /**
     * @brief Render all bullet holes
     */
    void renderBulletHoles();
    
    /**
     * @brief Spawn an enemy at the given position
     *
     * @param position Spawn position
     */
    void spawnEnemy(const glm::vec3& position);
    // ── Undead mode ────────────────────────────────────────────────────────
    /// Spawn one typed undead actor with wave-scaled stats.
    void spawnUndead(undead::Kind kind, const glm::vec3& position);
    /// Pick an authored spawn point away from the player (falls back to a ring).
    glm::vec3 pickUndeadSpawnPosition() const;
    /// Reset the wave director for a fresh run (called from resetGame).
    void resetUndeadRun();
    /// Begin the next wave from undead::composition(wave).
    void startUndeadWave();
    /// Advance wave spawning / intermission / rewards and supply drops.
    void updateUndeadMode(float deltaTime);
    /// Track stationary undead and drive the 3-blink reveal timer.
    void updateUndeadReveals(float deltaTime);
    /// Undead movement + melee AI (called instead of practice-target movement).
    void updateUndeadEnemies(float deltaTime);
    /// Build / refresh the navigation graph when the map changes.
    void ensureUndeadNavigation();
    void buildUndeadNavigation();
    /// Nearest node to a surface position (searching nearby cells).
    int nearestUndeadNavNode(const glm::vec3& position, float maxHorizontal = 1.8f,
                             float maxVertical = 2.6f) const;
    /// A* path on the undead navigation graph. Output excludes the start node.
    bool findUndeadPath(const glm::vec3& from, const glm::vec3& to,
                        std::vector<glm::vec3>& outPath) const;
    /// True when `feet` is on the same connected walkable area as the player.
    bool undeadSameAreaAsPlayer(const glm::vec3& feet) const;
    /// Move one undead body with oriented-map collision, step-up and slope follow.
    void moveUndeadBody(Enemy& enemy, const glm::vec3& step, float deltaTime);
    // ── Expanded undead abilities ───────────────────────────────────────────
    enum UndeadDamageSource { UNDEAD_DMG_BULLET = 0, UNDEAD_DMG_FIRE,
                              UNDEAD_DMG_EXPLOSION, UNDEAD_DMG_MELEE,
                              UNDEAD_DMG_OTHER };
    /// Ghost Lady boss: clip durations, state/action updates and boss bar.
    float undeadBossClipDuration(undead::BossAnim anim) const;
    float undeadBossClipSpeed(undead::BossAnim anim) const;
    void startUndeadBossAction(Enemy& enemy, undead::BossAnim anim);
    void updateGhostLadyBoss(Enemy& enemy, float deltaTime, bool canHunt,
                             float dist, const glm::vec3& targetPos,
                             float damageMult, bool& locked, bool& holdYaw,
                             float& speedMult);
    float undeadStickClipDuration(undead::StickAnim anim) const;
    float undeadStickClipSpeed(undead::StickAnim anim) const;
    void startUndeadStickAction(Enemy& enemy, undead::StickAnim anim);
    void updatePhilStickEnemy(Enemy& enemy, float deltaTime, bool canHunt,
                              float dist, const glm::vec3& targetPos,
                              float damageMult, bool& locked, bool& holdYaw,
                              float& speedMult);
    const Enemy* activeUndeadBoss() const;
    void renderUndeadBossBar();

    /// Type-specific incoming damage rules (Shielder front shield, Wraith
    /// resistance). `incomingDir` is the shot/attack travel direction.
    float undeadIncomingDamageScale(const Enemy& enemy, UndeadDamageSource source,
                                    const glm::vec3& incomingDir,
                                    bool headshot = false,
                                    const glm::vec3* hitPoint = nullptr,
                                    ammo::Type ammoType = ammo::FMJ);
    /// Per-kind undead voice / attack cue / volume lookup.
    const char* undeadVoiceSound(undead::Kind kind) const;
    const char* undeadAttackSound(undead::Kind kind) const;
    float undeadVoiceVolume(undead::Kind kind) const;
    /// Advance ballistic leaps/throws, enemy projectiles and poison clouds.
    void updateUndeadEffects(float deltaTime);
    void renderUndeadEffects();
    /// Launch one enemy projectile from `from` with `velocity`.
    void spawnEnemyProjectile(const glm::vec3& from, const glm::vec3& velocity,
                              float damage, int kind,
                              const glm::vec3& color = glm::vec3(0.55f, 0.85f, 0.20f));
    /// Spawn a lingering gas cloud (Gas Ghoul death/attack).
    void spawnUndeadGasCloud(const glm::vec3& position, float radius,
                             float duration, float dps);
    /// Area blast used by Bloater/Screamer self-detonations.
    void detonateUndeadBlast(const Enemy& source, float radius, float damage,
                             bool hurtUndead);
    /// True when a live Howler is close enough to enrage this enemy.
    bool undeadEnragedByHowler(const Enemy& enemy) const;
    /// Start a Crawler leap toward the player (ballistic).
    void launchCrawlerLeap(Enemy& enemy);
    /// Thrower grabs `targetIndex` and hurls it toward the player.
    void launchThrownUndead(int throwerIndex, int targetIndex);
    /// Necromancer revives a nearby fallen Walker/Runner.
    void tryNecromancerRaise(Enemy& necromancer);
    /// True when the cargo drop can accept another order.
    bool canQueueSupplyDrop() const;
    /// Queue one paid cargo order (payload waits in the crate when it lands).
    bool queueSupplyDrop(SupplyDrop drop);
    /// Validate an Undead shop order (returns false for owned/invalid items).
    bool canOrderSupplyItem(economy::Item item) const;
    bool canOrderSupplyAmmo(WeaponType weapon, economy::Item item) const;
    /// Tick crates, parachute drag, landing and the plane fly-by.
    void updateSupplyDrops(float deltaTime);
    /// True when a landed, unopened crate is close enough to open with E.
    bool hasNearbySupplyCrate() const;
    /// Player opens the nearest landed crate (E): applies its payload once.
    bool openNearbySupplyCrate();
    /// Draw crates + parachutes + the cargo plane.
    void renderSupplyDrops();
    /// Shared enemy death path: start the collapse animation, credit the kill
    /// and play the kill feedback.
    void killEnemy(Enemy& enemy);
    /// Apply damage to an enemy through the active mode's authority: on a
    /// co-op peer the hit is sent to the host; locally it is applied at once.
    void applyEnemyDamage(Enemy& enemy, float damage);

    // ── Undead co-op / network sync ─────────────────────────────────────────
    /// True when a live server session is running Undead mode.
    bool undeadNetworkActive() const;
    /// Client id of the simulation host (lowest human id on this map).
    uint32_t undeadHostId() const;
    /// True when this client owns the authoritative Undead simulation (and
    /// always true offline).
    bool undeadIsHost() const;
    /// Pick the nearest living human as the AI's hunt target (local or peer).
    void updateUndeadHuntTarget(const Enemy& enemy);
    /// Apply direct enemy damage to the currently selected hunt target.
    void damageUndeadHuntTarget(float damage, const glm::vec3& sourcePos,
                                bool melee = true);
    /// Per-frame host snapshot / FX publishing and timer bookkeeping.
    void updateUndeadNetwork(float deltaTime);
    /// Publish a full wave + enemy snapshot (host only).
    void sendUndeadNetworkSnapshot();
    /// Apply a host snapshot on a peer / the host's authoritative hit action.
    void applyUndeadNetworkState(const UndeadStatePacket& packet);
    void applyUndeadNetworkAction(const UndeadActionPacket& packet);
    void applyUndeadNetworkFx(const UndeadFxPacket& packet);
    
    /**
     * @brief Update all active enemies
     *
     * @param deltaTime Time since last frame
     */
    void updateEnemies(float deltaTime);
    
    /**
     * @brief Check if projectile hits an enemy
     *
     * @param projectile The projectile to check
     * @return true if hit enemy, false otherwise
     */
    bool checkProjectileEnemyCollision(Projectile& projectile);
    
    /**
     * @brief Damage an enemy
     *
     * @param enemyIndex Index of enemy to damage
     * @param damage Amount of damage to deal
     */
    void damageEnemy(int enemyIndex, float damage);
    
    /**
     * @brief Render all enemies
     */
    void renderEnemies();
    
    /**
     * @brief Render crosshair in center of screen
     */
    void renderCrosshair();

    /**
     * @brief Render the sniper scope mask, reticle and mil-dot tick marks
     */
    void renderScopeOverlay();

    /**
     * @brief Update the sniper scope (held scope binding) and FOV transition
     */
    void updateScope(float deltaTime);
    /// Play a queued bolt-action cycle sound when its delay elapsed.
    void updateSniperBolt(float deltaTime);
    
    /**
     * @brief Build/clear bomb sites from the current map and game mode.
     *
     * Called when a map is installed and when the mode is changed from the
     * menu, so leaving bomb defusal removes the sites immediately.
     */
    void refreshBombSitesForMode();

    /**
     * @brief Render bomb sites and bomb
     */
    void renderBombSites();

    /**
     * @brief Render the always-on gameplay HUD.
     *
     * Health panel, weapon + ammo, round details and the local kill/death
     * counter. Drawn in every gameplay mode; the bomb-defusal HUD on top only
     * adds mode-specific elements.
     */
    void renderGameHUD();

    /**
     * @brief Render the first-person weapon viewmodel.
     *
     * The weapon is built from a handful of boxes in camera space and drawn in
     * its own pass (after the world, with a fresh depth buffer), so it never
     * clips into walls and keeps a consistent size on screen.
     */
    void renderWeaponViewmodel();

    /**
     * @brief Draw the weapon held by another actor (remote player / bot /
     *        practice enemy) at its right-hand bone.
     *
     * The weapon is oriented along the actor's yaw + pitch, so you can read
     * where they are aiming from the barrel direction.
     */
    void renderActorWeapon(const glm::mat4& actorRoot, GltfInstance& actorPose,
                           uint8_t weaponId, float yaw, float pitch,
                           const glm::vec3& tint = glm::vec3(1.0f),
                           bool viewmodelPass = false);

    /**
     * @brief Draw the magazine fitted to a weapon.
     *
     * `weaponTransform` is the weapon-local frame (same space as the glTF
     * assets). `upgrades` selects the normal / extended / drum silhouette and
     * `ammoType` selects the coloured stripe. `drop` (0..1) pulls the magazine
     * out of the well for the reload animation.
     */
    void drawWeaponMagazine(const glm::mat4& weaponTransform, int weaponId,
                            uint16_t upgrades, ammo::Type ammoType,
                            float drop = 0.0f, bool viewmodel = true);

    /// Advance weapon bob/sway/recoil and the weapon-switch animation.
    void updateWeaponViewmodel(float deltaTime);

    /**
     * @brief Render bomb defusal HUD (team, bomb status, progress)
     */
    void renderBombDefusalHUD();
    
    /**
     * @brief Update bomb state (timer, explosion, etc.)
     * @param deltaTime Time since last frame
     */
    void updateBomb(float deltaTime);
    /// Offline bomb round: elimination and (no-plant) time-out outcome.
    void checkLocalBombRoundOutcome();
    
    /**
     * @brief Start planting bomb at current location
     */
    void startPlanting();
    
    /**
     * @brief Start defusing bomb
     */
    void startDefusing();
    
    /**
     * @brief Check if player is near a bomb site
     * @return Index of bomb site, -1 if not near any
     */
    int getNearbyBombSite();
    
    /**
     * @brief Check if player is near the planted bomb
     * @return true if near bomb, false otherwise
     */
    bool isNearBomb();
    
    /**
     * @brief End current round and prepare for next
     * @param winner Winning team (0 = Team A, 1 = Team B, -1 = draw)
     */
    void endRound(int winner, RoundEndReason reason = ROUND_END_NONE);
    
    /**
     * @brief Start a new round
     */
    void startRound();
    /// Apply a round the server already started (BombState): respawn locally
    /// without asking the server to start it again.
    void beginServerRound();
    
    /**
     * @brief Update spectator camera (free-flying, like the map editor)
     */
    void updateSpectator(float deltaTime);
    
    /**
     * @brief Update round end timer (delay before next round)
     * @param deltaTime Time since last frame
     */
    void updateRoundEndTimer(float deltaTime);
    
    /**
     * @brief Render damage screen effect when player takes damage
     */
    void renderDamageEffect();
    
    /**
     * @brief Render death screen when player dies
     */
    void renderDeathScreen();
    
    /**
     * @brief Reset game to initial state after death
     */
    void resetGame();
    
    /**
     * @brief GLFW framebuffer size callback
     * 
     * @param window GLFW window pointer
     * @param width New framebuffer width
     * @param height New framebuffer height
     */
    
    /**
     * @brief GLFW mouse position callback
     * 
     * @param window GLFW window pointer
     * @param xpos Mouse X position
     * @param ypos Mouse Y position
     */
    static void mouseCallback(GLFWwindow* window, double xpos, double ypos);
    
    /**
     * @brief GLFW scroll callback
     * 
     * @param window GLFW window pointer
     * @param xoffset Scroll X offset
     * @param yoffset Scroll Y offset
     */
    static void scrollCallback(GLFWwindow* window, double xoffset, double yoffset);
    /// Text input for the in-game console (printable characters).
    static void charCallback(GLFWwindow* window, unsigned int codepoint);

    // ── In-game console / chat ───────────────────────────────────────────────
    static constexpr size_t kConsoleMaxLength = 160;
    bool consoleOpen_ = false;
    std::string consoleInput_;
    std::vector<std::string> consoleLines_;
    float consoleMessageTimer_ = 0.0f;
    bool consoleEnterHeld_ = false;
    bool consoleEscapeHeld_ = false;
    bool consoleTabHeld_ = false;
    bool consoleBackspaceHeld_ = false;
    /// Operator / developer cheats available through the console.
    bool opInfiniteAmmo_ = false;
    bool opInfiniteHealth_ = false;
    bool opThermal_ = false;
    /// True when the console can be opened in the current screen.
    bool canOpenConsole() const;
    void openConsole();
    void closeConsole();
    /// Per-frame key handling while the console is open.
    void processConsoleInput(float deltaTime);
    /// Run / send whatever is typed in the console input.
    void submitConsoleInput();
    /// Execute one slash command (returns false when the command was unknown).
    bool executeConsoleCommand(const std::string& command);
    /// Complete the current word (Tab); returns true when something changed.
    bool consoleAutocomplete();
    void addConsoleLine(const std::string& text);
    void renderConsoleOverlay();
    
    /**
     * @brief Process game-specific input (WASD movement)
     * 
     * @param deltaTime Time delta for frame-independent movement
     */
    void processGameInput(float deltaTime);
    
    /**
     * @brief Check for collectible collisions
     */
    void checkCollectibles();
    
    /**
     * @brief Spawn a new collectible at a random position
     */
    void spawnCollectible();
    
    /**
     * @brief Initialize key bindings to defaults
     */
    void initKeyBindings();
    
    /**
     * @brief Draw the active menu (main menu, settings, maps, server list)
     */
    void menu();

    /**
     * @brief Route one frame of input to the active menu
     */
    void processMenuInput();

    /**
     * @brief Open the main menu (rebuilds its rows for the current state)
     */
    void openMainMenu();

    /**
     * @brief Open the "connect to server" screen
     */
    void openServerConnect();

    /**
     * @brief Close the current menu back to the game (ESC on a menu page
     *        that was opened from the game).
     */
    void closeMenuToGame();

    /**
     * @brief True while a menu page is open over a running match.
     *
     * The match keeps running on the server. A death that happens here must
     * not replace the menu with the death screen, and the pending respawn is
     * only performed when the player returns to the round.
     */
    bool isInMatchMenu() const;

    /**
     * @brief Return from a menu to the match, respawning first when the player
     *        died while the menu was open.
     */
    void resumeGameFromMenu();
    
    /**
     * @brief Render map editor
     */
    void renderEditor();
    
    /**
     * @brief Process map editor input
     */
    void processEditorInput(float deltaTime);
    
    /**
     * @brief Save current map to file
     *
     * @param filename File name inside assets/maps (".map" is appended when missing)
     * @param mapName Display name written to the map header
     * @return true when the file was written
     */
    bool saveMap(const std::string& filename, const std::string& mapName = "Custom");
    
    /**
     * @brief Load the settings file (creating it with defaults when missing)
     * and apply it to the engine.
     */
    void loadSettings();

    /**
     * @brief Scan assets/maps folder for .map files and populate map lists
     */
    void scanMapsFolder();

    /**
     * @brief Format a map filename for display (e.g., "simple.map" -> "Simple")
     */
    std::string formatMapDisplayName(const std::string& filename);
};

#endif