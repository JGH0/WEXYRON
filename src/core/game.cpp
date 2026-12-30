/**
 * @file game.cpp
 * @brief Core Game lifecycle: constructor, destructor, init, map loading,
 *        resetGame, key-binding init, and GLFW callbacks.
 *        All other methods live in the split files:
 *          game_input.cpp   – processInput, processGameInput
 *          game_loop.cpp    – update, render, cleanup, shouldClose
 *          game_gameplay.cpp– physics, weapons, projectiles, enemies
 *          game_hud.cpp     – crosshair, damage/flashbang overlays, death screen
 *          game_menus.cpp   – menu / settings / map-selection render+input
 *          game_server.cpp  – server connect render+input, connectToServer, disconnect
 *          game_editor.cpp  – map editor render+input, saveMap
 */

#define GLFW_INCLUDE_NONE
#include "game.hpp"
#include "brand.hpp"
#include "discord_presence.hpp"
#include "../game/local_bots.hpp"
#include "network/network.hpp"
#include <iostream>
#include <cstdlib>
#include <cstring>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>
#include <filesystem>
#include <algorithm>
#include <cctype>
#include <cmath>
#if defined(_WIN32)
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

// ---------------------------------------------------------------------------
// Startup failure diagnostics
// ---------------------------------------------------------------------------
// A Windows release is launched by double-click, which opens a console window
// that vanishes as soon as the process exits: any error printed there is lost.
// Pause before exiting so the message can actually be read.
namespace {
void waitForEnterOnFailure() {
#if defined(_WIN32)
    std::cerr << "Press Enter to close..." << std::endl;
    std::cerr.flush();
    std::fflush(stdout);
    (void)std::getchar();
#endif
}

#if defined(_WIN32)
// Software-rendering fallback.
//
// The release ships Mesa's opengl32.dll renamed to opengl32_sw.dll. A DLL
// next to the exe would be loaded *instead of* the system one on every
// machine, so Mesa is only used as a fallback: when WGL cannot create any
// context (no GPU driver — virtual machines with qxl/basic display adapters),
// the game copies it to opengl32.dll and restarts itself with a marker
// variable set. Re-exec is needed because Windows has already mapped the
// system opengl32.dll into the current process by then.
//
// "auto" (the default) = GPU when available, Mesa otherwise.
// CUBE_RENDERER=gpu     = never use Mesa (fail like before)
// CUBE_RENDERER=software = always use Mesa (useful for slower GPUs)
//
// The Mesa loader DLL needs libgallium_wgl.dll (and, for completeness,
// libdlclose-skip.dll) sitting next to it. The packaging step ships those
// with their original names; only opengl32.dll is renamed to opengl32_sw.dll.
// After the copy below, the sibling DLLs are already next to the new
// opengl32.dll, so Windows resolves them without extra work.
//
// Uses the plain <windows.h> declarations (already included above) — the
// previous hand-written dllimport prototypes duplicated those and made the
// [[noreturn]] relaunch path warn on some toolchains.
constexpr const char* kMesaActiveVar = "CUBE_SOFTWARE_GL";
constexpr const char* kRendererVar = "CUBE_RENDERER";

std::filesystem::path exeDirectory() {
    char path[MAX_PATH] = {};
    const DWORD len = ::GetModuleFileNameA(nullptr, path, MAX_PATH);
    if (len == 0) return std::filesystem::current_path();
    return std::filesystem::path(std::string(path, len)).parent_path();
}

// Copy Mesa into place if it is not there yet. Returns false when it cannot be
// installed (already active, disabled, or not shipped).
bool enableMesaFallback(const std::filesystem::path& dir) {
    char active[8] = {0};
    if (::GetEnvironmentVariableA(kMesaActiveVar, active, sizeof(active)) > 0) return false;

    char mode[16] = {0};
    if (::GetEnvironmentVariableA(kRendererVar, mode, sizeof(mode)) > 0 && std::strcmp(mode, "gpu") == 0) {
        return false;
    }

    const auto software = dir / "opengl32_sw.dll";
    const auto target = dir / "opengl32.dll";
    const auto gallium = dir / "libgallium_wgl.dll";
    if (!std::filesystem::exists(software)) return false;
    if (!std::filesystem::exists(gallium)) {
        std::cerr << "Software renderer disabled: " << gallium.string()
                  << " is missing (only opengl32_sw.dll was shipped)."
                  << std::endl;
        return false;
    }
    if (!::CopyFileA(software.string().c_str(), target.string().c_str(), FALSE)) return false;
    return true;
}

// Point Mesa at llvmpipe (CPU) instead of its D3D12 backend. See
// relaunchWithMesa for why D3D12 is unusable on GPU-less VMs. Called before
// any context is created, so a second launch that already finds
// opengl32.dll next to the exe (no relaunch) still gets the stable backend.
void forceMesaLlvmpipe() {
    if (::GetEnvironmentVariableA("GALLIUM_DRIVER", nullptr, 0) == 0) {
        ::SetEnvironmentVariableA("GALLIUM_DRIVER", "llvmpipe");
    }
    if (::GetEnvironmentVariableA("LIBGL_ALWAYS_SOFTWARE", nullptr, 0) == 0) {
        ::SetEnvironmentVariableA("LIBGL_ALWAYS_SOFTWARE", "1");
    }
}

[[noreturn]] void relaunchWithMesa(const std::filesystem::path& dir) {
    std::cerr << "No hardware OpenGL available; restarting with the bundled "
                 "software renderer (Mesa). This is slower but works without a "
                 "GPU driver."
              << std::endl;

    ::SetEnvironmentVariableA(kMesaActiveVar, "1");
    // Force Mesa's CPU rasterizer (llvmpipe), not its D3D12 backend. The D3D12
    // backend on GPU-less Windows (Microsoft Basic Render Driver / WARP)
    // creates a context but then exits with 0x80070057 on the second
    // glTexImage2D / first glDrawArrays / glfwTerminate — the window flashes
    // and closes instantly. llvmpipe (pure CPU, no D3D) runs the whole game
    // stably. The env vars only affect the restarted child process.
    forceMesaLlvmpipe();
    // Re-run this executable in a new process, then exit. The new process
    // resolves opengl32.dll to the Mesa copy next to the exe. Keep the
    // caller's working directory (nullptr) so the relative assets/ lookup
    // finds the same files the parent process did; passing the exe directory
    // here previously made the child look for build/bin/assets/ when the
    // parent ran from the project root (and vice versa).
    std::string cmd = "\"" + (dir / "game.exe").string() + "\"";
    std::vector<char> mutableCmd(cmd.begin(), cmd.end());
    mutableCmd.push_back('\0');
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (::CreateProcessA(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE, 0, nullptr,
                         nullptr, &si, &pi)) {
        ::CloseHandle(pi.hProcess);
        ::CloseHandle(pi.hThread);
        ::ExitProcess(0);
    }
    std::cerr << "Could not restart with the software renderer." << std::endl;
    waitForEnterOnFailure();
    ::ExitProcess(1);
    // The compiler cannot see that ExitProcess never returns on every
    // toolchain (MinGW declares it, MSVC's declaration is not marked
    // noreturn), so keep the no-return contract explicit.
    std::abort();
}
#else
// Linux (and macOS): the Mesa restart path does not exist here. Linux always
// has Mesa/llvmpipe in the system OpenGL stack (LIBGL_ALWAYS_SOFTWARE /
// LIBGL software paths), so a failed context creation is a real error.
std::filesystem::path exeDirectory() {
#if defined(__linux__)
    std::error_code ec;
    const auto self = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (!ec) return self.parent_path();
#endif
    return std::filesystem::current_path();
}
#endif

// Make the relative "assets/..." lookups used everywhere (shaders, maps,
// textures, audio, settings) find their files no matter how the game was
// started: double-click from Explorer (cwd = exe folder), run.bat from the
// project root, a launcher script, or the Mesa restart above.
//
// Preference order (first hit wins, so normal Linux runs never change):
//   1. ./assets                 (project root / cwd — Linux run.sh, run.bat)
//   2. <exe dir>/assets         (CMake install / build/bin layout)
//   3. <exe dir>/../assets      (exe in build/bin, assets in the repo root)
//   4. <exe dir>/../../assets   (exe in a deeper build tree)
// When a later candidate wins we change the working directory to its parent
// (the folder that holds assets/); everything else keeps its behaviour.
void ensureAssetsVisible() {
    std::error_code ec;
    auto isAssetsDir = [&ec](const std::filesystem::path& p) {
        ec.clear();
        return std::filesystem::is_directory(p, ec);
    };
    if (isAssetsDir("assets")) return; // normal case, including Linux

    const auto exeDir = exeDirectory();
    const std::filesystem::path candidates[] = {
        exeDir / "assets",
        exeDir / ".." / "assets",
        exeDir / ".." / ".." / "assets",
    };
    for (const auto& candidate : candidates) {
        if (!isAssetsDir(candidate)) continue;
        const auto parent = candidate.parent_path();
        if (!parent.empty()) {
            std::filesystem::current_path(parent, ec);
        }
        std::cerr << "assets: using " << std::filesystem::absolute(
            std::filesystem::path("assets"), ec) << " (working directory "
            << std::filesystem::current_path(ec) << ")" << std::endl;
        return;
    }
    // No assets/ found anywhere: keep the cwd so the shader/map loaders
    // print their usual "file not found" diagnostics instead of failing
    // silently. The game already degrades to flat colours in that case.
}
} // namespace

// ---------------------------------------------------------------------------
// Constructor
// ---------------------------------------------------------------------------
Game::Game(int width, int height)
    : currentMap(nullptr),
      window(nullptr),
      camera(glm::vec3(0.0f, 0.0f, 3.0f)),
      currentWeaponInstance(nullptr),
      pistol(nullptr),
      proPistol(nullptr),
      shotgun(nullptr),
      sniper(nullptr),
      grenade(nullptr),
      flashbang(nullptr),
      physics(),
      playerPos(glm::vec3(0.0f, 2.0f, 0.0f)),
      playerVelocity(glm::vec3(0.0f, 0.0f, 0.0f)),
      isJumping(false),
      score(0),
      lastFrame(0.0f),
      firstMouse(true),
      lastX(400.0f),
      lastY(300.0f),
      handCursor(nullptr),
      gameState(MENU),
      currentWeapon(PISTOL),
      menuSelection(0),
      isDead(false),
      mapSelection(0),
      gameModeSelection(0),
      menuJustEntered(true),
      inp(),
      keyBindings(),
      editorBlockRotation(0.0f),
      editorBlockPitch(0.0f),
      editorSpawnMode(SPAWN_NONE),
      bombDefusalMode(false),
      attackingTeam(0),
      roundActive(false),
      roundTime(0.0f),
      roundEndTimer(0.0f),
      teamADeaths(0),
      teamBDeaths(0),
      spectatorMode(false),
      spectatorTarget(-1),
      isPlanting(false),
      isDefusing(false),
      plantProgress(0.0f),
      defuseProgress(0.0f),
      serverRoundEnded(false),
      roundWinner(-1),
      roundEndReason(ROUND_END_NONE),
      roundTimeLeft(0.0f),
      shootCooldown(0.0f),
      pistolCooldown(0.0f),
      shotgunCooldown(0.0f),
      pistolAmmo(1000),
      shotgunAmmo(25),
      grenadeCount(economy::kMaxGrenadePieces),
      flashbangCount(economy::kMaxGrenadePieces),
      apMineCount(0),
      smokeGrenadeCount(0),
      grenadeCooldown(0.0f),
      flashbangCooldown(0.0f),
      flashEffectTime(0.0f),
      isFlashed(false),
      infiniteAmmoMode(false),
      showFps(false),
      maxFps(144),
      vsyncEnabled(true),
      fpsFrameCount(0),
      fpsTimer(0.0f),
      fpsDisplayValue(0),
      currentGameMode(DEATHMATCH),
      playerTeam(0),
      playerHealth(100),
      playerMaxHealth(100),
      playerDamageCooldown(0.0f),
      damageEffectTime(0.0f),
      networkClient(nullptr),
      multiplayerMode(false),
      playerCount(0),
      serverAddress("127.0.0.1"),
      serverPort(7777),
      enteringServerAddress(false),
      serverConnectSelection(0),
      discoverySocketFd(SOCKET_INVALID),
      discoveryTimeSeconds(0.0f),
      discoverySendCooldown(0.0f),
      discoveredSelection(0),
      focusServerList(false),
      activeProjectiles(0),
      bulletHoleCount(0),
      activeEnemies(0),
      mouseGUIPosX(0.0f),
      mouseGUIPosY(0.0f),
      mouseClicked(false),
      prevMouseDown(false)
{
    std::cout << "Game initializing..." << std::endl;

    // Find assets/ before anything reads it (settings.cfg, audio, maps,
    // shaders). On Linux with ./assets present this is a no-op; on Windows
    // double-click / Mesa restarts it picks the folder that actually holds
    // the files. See ensureAssetsVisible() for the search order.
    ensureAssetsVisible();

    // Remote players
    for (int i = 0; i < MAX_REMOTE_PLAYERS; i++)
        remotePlayers[i].active = false;

    // Settings: read assets/settings.cfg (created with the defaults on the
    // first launch) and apply them. vsync is applied again once the window
    // exists, see init().
    loadSettings();

    // Projectiles
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        projectiles[i].active = false;
        projectiles[i].type = 0; // Initialize type field
        projectiles[i].detonated = false; // Initialize detonated field
        projectilePrevPosInitialized[i] = false;
        projectilePrevPos[i] = glm::vec3(0.0f);
    }

    // Bullet holes
    for (int i = 0; i < MAX_BULLET_HOLES; i++)
        bulletHoles[i].lifetime = 0.0f;

    // Bomb initialization
    bomb.position = glm::vec3(0.0f);
    bomb.planted = false;
    bomb.defused = false;
    bomb.plantTime = 0.0f;
    bomb.explodeTime = 20.0f;
    bomb.defuseTime = 4.0f;
    bomb.defuseProgress = 0.0f;
    bomb.plantingTeam = 0;
    bomb.active = false;

    // Bomb sites initialization
    for (int i = 0; i < MAX_BOMB_SITES; i++) {
        bombSites[i].active = false;
        bombSites[i].position = glm::vec3(0.0f);
        bombSites[i].size = glm::vec3(0.0f);
        bombSites[i].label = 'A';
    }
    activeBombSites = 0;

    // Editor initialization (remaining editor vars not in init list)
    editorSpeed = 15.0f;
    editorGridPos = glm::vec3(0.0f);
    editorBlockSize = glm::vec3(2.0f, 2.0f, 2.0f);
    editorSelectedTexture = 1;
    editorShowGrid = true;
    editorGridSize = 1.0f;
    editorBlockOffset = 5.0f;

    // Weapons
    pistol    = new Pistol(infiniteAmmoMode);
    proPistol = new ProPistol(infiniteAmmoMode);
    shotgun   = new PumpShotgun(infiniteAmmoMode);
    sniper    = new Sniper(infiniteAmmoMode);
    grenade   = new Grenade(3, infiniteAmmoMode);
    flashbang = new Flashbang(2, infiniteAmmoMode);
    smokeGrenade = new SmokeGrenade(2, infiniteAmmoMode);
    knife     = new Knife();
    battleAxe = new BattleAxe();
    mace      = new Mace();
    lungeMine = new LungeMine();
    shield    = new RiotShield();
    rpg       = new Rpg();
    gatlingGun = new GatlingGun();
    apMine    = new AntiPersonnelMine();
    flamethrower = new Flamethrower(infiniteAmmoMode);
    grenadeLauncher = new GrenadeLauncher();
    currentWeaponInstance = pistol;

    // Physics
    physics.setPlayerPosition(playerPos);
    physics.setPlayerVelocity(playerVelocity);

    // Enemies
    for (int i = 0; i < MAX_ENEMIES; i++) {
        enemies[i].active = false;
        enemies[i].alive  = false;
    }
    activeEnemies = 0;

    // ── GLFW / OpenGL window setup ──────────────────────────────────────────
    // Prefer X11 when it is available (it is on every Linux desktop under
    // XWayland too). The menu framework needs an active window for keyboard
    // input, and GLFW's X11 backend delivers that reliably under Xvfb/remote
    // setups, where the native Wayland backend does not report the window as
    // focused. Other platforms pick their default backend.
#if defined(__linux__) && !defined(_WIN32) && !defined(__APPLE__)
    // GLFW_PLATFORM hints exist since 3.4; older distro packages (e.g. Debian
    // bookworm ships 3.3) pick X11 by default on their own.
#if GLFW_VERSION_MAJOR > 3 || (GLFW_VERSION_MAJOR == 3 && GLFW_VERSION_MINOR >= 4)
    glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
#endif
#endif
    // Surface GLFW's own error text (driver, WGL, platform errors) instead of
    // a bare "Failed to create window": on Windows a double-clicked exe also
    // opens a console that closes immediately, so wait for a key on failure.
    glfwSetErrorCallback([](int code, const char* desc) {
        std::cerr << "GLFW error " << code << ": " << (desc ? desc : "(no description)")
                  << std::endl;
    });
    if (!glfwInit()) {
        std::cerr << "Failed to initialize GLFW" << std::endl;
        waitForEnterOnFailure();
        exit(-1);
    }
#ifdef _WIN32
    // If Mesa is already the WGL implementation (opengl32.dll next to the
    // exe from a previous fallback), force it to llvmpipe now — before the
    // first context — so second and later launches get the stable CPU
    // rasterizer instead of the crashy D3D12 backend. First launches (no
    // opengl32.dll yet) take the relaunch path below, which sets the same
    // vars for the child. CUBE_RENDERER=gpu opts out explicitly.
    {
        char mode[16] = {0};
        const bool gpuLocked = ::GetEnvironmentVariableA(kRendererVar, mode, sizeof(mode)) > 0 &&
                               std::strcmp(mode, "gpu") == 0;
        if (!gpuLocked) {
            const std::filesystem::path dir = exeDirectory();
            if (std::filesystem::exists(dir / "opengl32.dll") &&
                std::filesystem::exists(dir / "opengl32_sw.dll")) {
                forceMesaLlvmpipe();
            }
        }
    }
    // CUBE_RENDERER=software forces the Mesa path even on machines with a
    // working GPU (useful to test the VM path, or when a GPU driver is
    // present but broken for OpenGL 3.3). CUBE_RENDERER=gpu disables the
    // fallback; unset/"auto" tries the GPU first and falls back on failure.
    {
        char mode[16] = {0};
        if (::GetEnvironmentVariableA(kRendererVar, mode, sizeof(mode)) > 0 &&
            std::strcmp(mode, "software") == 0) {
            const std::filesystem::path dir = exeDirectory();
            if (enableMesaFallback(dir)) {
                glfwTerminate();
                relaunchWithMesa(dir);
            }
            // No Mesa shipped: fall through and try the GPU as usual.
        }
    }
#endif

    // The engine sets the window hints for the graphics API and, for OpenGL,
    // creates and loads the context (3.3 core, compatibility as a fallback).
    // RENDERER setting, overridable with CUBE_RENDER_API=opengl|vulkan. Vulkan
    // needs its own window (no GL context) and a working driver; anything
    // missing falls back to OpenGL below, so the game always starts.
    window = nullptr;
    bool wantVulkan = gameSettings_.renderApi == settings::RENDER_API_VULKAN;
    if (const char* forced = std::getenv("CUBE_RENDER_API")) {
        renderApiForcedByEnv_ = true;
        const std::string api = forced;
        if (api == "vulkan" || api == "vk") wantVulkan = true;
        else if (api == "opengl" || api == "gl") wantVulkan = false;
    }
    if (wantVulkan) {
        if (!vulkanBackendCompiledIn()) {
            std::cerr << "Vulkan renderer not part of this build - using OpenGL" << std::endl;
            vulkanFallback_ = true;
        } else if ((window = createRenderWindow(RenderApi::Vulkan, width, height, brand::kFullName))) {
            std::unique_ptr<IRenderBackend> vulkan = createVulkanRenderBackend(window);
            if (vulkan && vulkan->init()) {
                renderer.setBackend(std::move(vulkan), true);
            } else {
                if (vulkan) vulkan->shutdown();
                glfwDestroyWindow(window);
                window = nullptr;
                vulkanFallback_ = true;
            }
        } else {
            vulkanFallback_ = true;
        }
        if (!window) std::cerr << "Vulkan renderer unavailable - falling back to OpenGL" << std::endl;
    }
    if (!window) window = createRenderWindow(RenderApi::OpenGL, width, height, brand::kFullName);
    if (!window) {
#ifdef _WIN32
        // No OpenGL from the GPU driver at all (typical for a VM with a
        // qxl/basic adapter). Switch to the bundled Mesa renderer and restart.
        // Honours CUBE_RENDERER=gpu (never), =software (always), unset (auto).
        const std::filesystem::path dir = exeDirectory();
        if (enableMesaFallback(dir)) {
            glfwTerminate();
            relaunchWithMesa(dir);
        }
#endif
        std::cerr << "Failed to create GLFW window" << std::endl;
        glfwTerminate();
        waitForEnterOnFailure();
        exit(-1);
    }
    glfwSetWindowUserPointer(window, this);
    glfwSetCursorPosCallback(window, mouseCallback);
    glfwSetScrollCallback(window, scrollCallback);
    glfwSetCharCallback(window, charCallback);
    // Start in the menu (NORMAL in init()); enable raw motion now so the
    // first capture does not need a restart, and focus the game window so
    // the console does not steal the first click.
    if (glfwRawMouseMotionSupported()) {
        glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
    }
    glfwFocusWindow(window);
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    handCursor = glfwCreateStandardCursor(GLFW_HAND_CURSOR);

    // Sound engine: open the device and load assets/audio (never fatal).
    initAudio();

    std::cout << "Game constructor complete." << std::endl;
}

// ---------------------------------------------------------------------------
// Destructor
// ---------------------------------------------------------------------------
Game::~Game() {
    // Stop the audio device before the GLFW window goes away (the mixer runs
    // on its own thread; joining it here keeps shutdown deterministic).
    discord_presence::shutdown();
    audio.shutdown();
    if (handCursor) glfwDestroyCursor(handCursor);
    disconnectFromServer();
    if (discoverySocketFd != SOCKET_INVALID) {
        CLOSE_SOCKET(discoverySocketFd);
        discoverySocketFd = SOCKET_INVALID;
    }
    delete pistol;
    delete proPistol;
    delete shotgun;
    delete sniper;
    delete grenade;
    delete flashbang;
    delete smokeGrenade;
    delete knife;
    delete battleAxe;
    delete mace;
    delete lungeMine;
    delete flamethrower;
    delete shield;
    delete grenadeLauncher;
    if (currentMap) delete currentMap;

    // glTF models own GPU buffers/textures (via the render backend): release
    // them while the device/context still exists, before glfwTerminate().
    playerModel_.reset();
    bombModel_.reset();
    for (auto& weapon : weaponModels_) weapon.reset();
    renderer.shutdown();

    glfwTerminate();
}

// ---------------------------------------------------------------------------
// init – called after constructor; sets up renderer and opens the main menu
// ---------------------------------------------------------------------------
void Game::init() {
    std::cout << "Initializing renderer..." << std::endl;
    renderer.init(window);

    // Report which implementation is actually in use: on a GPU-less Windows
    // install this must say "Mesa" (llvmpipe), otherwise the fallback did not
    // take effect.
    if (const IRenderBackend* backend = renderer.backend()) {
        const RenderBackendInfo info = backend->describe();
        std::cout << info.api << ": " << info.version << "\n"
                  << "  renderer: " << info.renderer << "\n"
                  << "  vendor:   " << info.vendor << std::endl;
    }

    // Re-apply the video settings now that a GL context exists (swap interval).
    applySettings();
    std::cout << "Renderer initialized." << std::endl;

    initModels();
    initVehicleModels();
    propLibrary_.loadCatalog("assets/models/props/catalog.txt");

    // Scan maps folder for available maps
    scanMapsFolder();

    // Start the first map in the background; init() finishes before it is ready
    // and the game shows the menu meanwhile. Simpler and just as fast: load the
    // first map up front so the menu immediately has something to show.
    std::cout << "[init] loadMap" << std::endl;
    if (!currentMap && !mapFiles.empty())
        loadMap(mapFiles[0]);

    // The startup map is only there so the menu has a scene behind it: the
    // game opens on the main menu, not in a match. Build the menu page before
    // the first frame - a menu state without a page draws nothing.
    gameInProgress_ = false;
    std::cout << "[init] openMainMenu" << std::endl;
    openMainMenu();
    gameState = MENU;
    glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);

    // The startup map was loaded before the texture array existed; build it now
    // so the map renders with its real materials.
    std::cout << "[init] refreshTextures" << std::endl;
    renderer.refreshTextures(currentMap);
    std::cout << "[init] buildWorld" << std::endl;
    renderer.buildWorld(currentMap);

    // Now that weapons, window and renderer exist, apply the settings loaded
    // in the constructor (vsync, FPS cap, performance, infinite ammo,
    // bindings) - no restart needed to see them take effect.
    applySettings();

    playerVelocity = glm::vec3(0.0f);
    isJumping = false;

    std::cout << "[init] done" << std::endl;
    std::cout << "Game initialization complete." << std::endl;
}

void Game::renderMapProps(Map* map) {
    if (!map) return;
    propLibrary_.submit(renderer, *map);
}

void Game::initModels() {
    // Player / enemies / remote players share one skinned humanoid asset.
    playerModel_ = std::make_unique<GltfModel>();
    if (!playerModel_->load("assets/models/player.glb")) {
        std::cerr << "[models] player.glb: " << playerModel_->error()
                  << " (falling back to procedural humanoid)" << std::endl;
        playerModel_.reset();
    } else {
        playerIdleClip_ = playerModel_->findAnimation("Idle");
        playerWalkClip_ = playerModel_->findAnimation("Walk");
        playerShootClip_ = playerModel_->findAnimation("Shoot");
        playerJumpClip_ = playerModel_->findAnimation("Jump");
        playerHitClip_ = playerModel_->findAnimation("Hit");
        playerDeathClip_ = playerModel_->findAnimation("Death");
        playerHipsNode_ = playerModel_->findNode("hips");
        playerSpineNode_ = playerModel_->findNode("spine");
        playerHeadNode_ = playerModel_->findNode("head");
        playerUpperLegLNode_ = playerModel_->findNode("upper_leg_l");
        playerUpperLegRNode_ = playerModel_->findNode("upper_leg_r");
        playerLowerLegLNode_ = playerModel_->findNode("lower_leg_l");
        playerLowerLegRNode_ = playerModel_->findNode("lower_leg_r");
        playerFootLNode_ = playerModel_->findNode("foot_l");
        playerFootRNode_ = playerModel_->findNode("foot_r");
        playerHandRNode_ = playerModel_->findNode("hand_r");
        for (int i = 0; i < MAX_REMOTE_PLAYERS; ++i) remoteModelAnims[i].init(playerModel_.get());
        localPlayerBodyAnim_.init(playerModel_.get());
        for (int i = 0; i < MAX_ENEMIES; ++i) enemyModelAnims[i].init(playerModel_.get());
        std::cout << "[models] player.glb (" << playerModel_->animationCount()
                  << " clips)" << std::endl;
    }

    // Bespoke undead / boss models, one baked glTF per archetype.
    for (int i = 0; i < undead::KIND_COUNT; ++i) {
        const std::string path = std::string("assets/models/undead_") +
                                 undead::modelStem(static_cast<undead::Kind>(i)) +
                                 ".glb";
        undeadModels_[i] = std::make_unique<GltfModel>();
        if (!undeadModels_[i]->load(path)) {
            std::cerr << "[models] " << path << ": " << undeadModels_[i]->error()
                      << " (falling back to layered humanoid)" << std::endl;
            undeadModels_[i].reset();
        } else {
            std::cout << "[models] " << path << std::endl;
        }
    }
    for (int i = 0; i < MAX_ENEMIES; ++i) undeadModelAnimKind_[i] = -1;

    // Bomb prop with a baked blinking-light clip.
    bombModel_ = std::make_unique<GltfModel>();
    if (!bombModel_->load("assets/models/bomb.glb")) {
        std::cerr << "[models] bomb.glb: " << bombModel_->error()
                  << " (falling back to box bomb)" << std::endl;
        bombModel_.reset();
    } else {
        bombBlinkClip_ = bombModel_->findAnimation("Blink");
        bombModelAnim_.init(bombModel_.get());
        std::cout << "[models] bomb.glb" << std::endl;
    }

    // First-person weapon viewmodels, indexed like WeaponType.
    static const char* const kFiles[weapon_defs::kWeaponCount] = {
        "assets/models/weapon_pistol.glb",
        "assets/models/weapon_shotgun.glb",
        "assets/models/weapon_sniper.glb",
        "assets/models/weapon_grenade.glb",
        "assets/models/weapon_flashbang.glb",
        nullptr,    // KNIFE (procedural fallback)
        nullptr,    // BATTLE_AXE (procedural fallback)
        nullptr,    // MACE (procedural fallback)
        nullptr,    // LUNGE_MINE (procedural fallback)
        nullptr,    // PRO_PISTOL (shares pistol model)
        "assets/models/weapon_rpg.glb",
        "assets/models/weapon_gatling.glb",
        "assets/models/weapon_ap_mine.glb",
        nullptr,    // SMOKE_GRENADE (procedural fallback)
        "assets/models/weapon_flamethrower.glb",
        nullptr,    // SHIELD (procedural fallback)
        nullptr,    // GRENADE_LAUNCHER (procedural short break-action tube)
    };
    for (int i = 0; i < weapon_defs::kWeaponCount; ++i) {
        if (!kFiles[i]) continue;
        weaponModels_[i] = std::make_unique<GltfModel>();
        if (!weaponModels_[i]->load(kFiles[i])) {
            std::cerr << "[models] " << kFiles[i] << ": " << weaponModels_[i]->error()
                      << " (falling back to box viewmodel)" << std::endl;
            weaponModels_[i].reset();
            continue;
        }
        weaponModelAnims_[i].init(weaponModels_[i].get());
        weaponModelAnims_[i].setPose(-1, 0.0f, 0.0f);
        weaponModelAnims_[i].update();

        // Model-space bounds for the buy-menu thumbnails.
        glm::vec3 mn(1.0e30f), mx(-1.0e30f);
        bool anyVertex = false;
        for (const GltfMesh& mesh : weaponModels_[i]->meshes()) {
            for (const GltfPrimitive& prim : mesh.primitives) {
                for (const GltfVertex& vertex : prim.vertices) {
                    mn = glm::min(mn, vertex.position);
                    mx = glm::max(mx, vertex.position);
                    anyVertex = true;
                }
            }
        }
        weaponModelBounds_[i] = anyVertex;
        weaponModelMin_[i] = mn;
        weaponModelMax_[i] = mx;
        if (i == static_cast<int>(GATLING_GUN) &&
            weaponModels_[i]->findAnimation("Spin") < 0) {
            std::cerr << "[models] " << kFiles[i]
                      << ": missing 'Spin' animation clip; barrels will stay static"
                      << std::endl;
        }
        std::cout << "[models] " << kFiles[i] << std::endl;
    }
}

void Game::applyPlayerStancePose(GltfInstance& instance, uint8_t stance) {
    instance.clearNodeOverrides();
    if (stance == 0 || !playerModel_ || !instance.valid()) return;

    auto rotate = [&](int node, float degrees) {
        if (node < 0) return;
        instance.setNodeRotationOffset(
            node, glm::angleAxis(glm::radians(degrees), glm::vec3(1.0f, 0.0f, 0.0f)));
    };
    auto translate = [&](int node, const glm::vec3& delta) {
        if (node < 0) return;
        instance.setNodeTranslationOffset(node, delta);
    };

    if (stance == 1) {
        // Crouch: drop the hips, bend the knees ~125 degrees and lean the
        // torso forward. This keeps the feet on the floor instead of scaling
        // the whole character down.
        translate(playerHipsNode_, glm::vec3(0.0f, -0.48f, 0.0f));
        rotate(playerSpineNode_, 30.0f);
        rotate(playerHeadNode_, -20.0f);
        rotate(playerUpperLegLNode_, -65.0f);
        rotate(playerUpperLegRNode_, -65.0f);
        rotate(playerLowerLegLNode_, 125.0f);
        rotate(playerLowerLegRNode_, 125.0f);
        rotate(playerFootLNode_, -60.0f);
        rotate(playerFootRNode_, -60.0f);
    } else if (stance == 2) {
        // Prone: hips near the floor, torso horizontal forward, legs trailing
        // behind. The head lifts so the face is not buried in the ground.
        translate(playerHipsNode_, glm::vec3(0.0f, -0.55f, 0.0f));
        rotate(playerSpineNode_, 90.0f);
        rotate(playerHeadNode_, -25.0f);
        rotate(playerUpperLegLNode_, 90.0f);
        rotate(playerUpperLegRNode_, 90.0f);
        rotate(playerFootLNode_, -90.0f);
        rotate(playerFootRNode_, -90.0f);
    }
}

void Game::posePlayerInstance(GltfInstance& instance, const humanoid::Anim& anim,
                              uint8_t stance) {
    if (!playerModel_ || !instance.valid()) return;

    // Dead bodies use the death clip only; a stance override would fight it.
    if (anim.death > 0.001f) stance = 0;
    const bool stanceLocked = stance != 0;

    const float twoPi = 6.28318530718f;
    const float idleDuration = playerModel_->animationDuration(playerIdleClip_);
    const float walkDuration = playerModel_->animationDuration(playerWalkClip_);
    const float shootDuration = playerModel_->animationDuration(playerShootClip_);
    const float hitDuration = playerModel_->animationDuration(playerHitClip_);
    const float deathDuration = playerModel_->animationDuration(playerDeathClip_);

    const float idleTime = idleDuration > 0.0f
                               ? std::fmod(static_cast<float>(glfwGetTime()), idleDuration)
                               : 0.0f;
    const float walkTime = walkDuration > 0.0f
                               ? std::fmod(anim.walkPhase / twoPi * walkDuration, walkDuration)
                               : 0.0f;

    if (anim.death > 0.001f) {
        // The clip itself falls around the model's feet, so no extra root
        // rotation is applied here.
        instance.setPose(playerDeathClip_, anim.death * deathDuration, 1.0f);
    } else if (!anim.onGround && playerJumpClip_ >= 0) {
        instance.setPose(playerJumpClip_, 0.0f, 1.0f);
    } else if (anim.shoot > 0.01f) {
        const bool walking = anim.walkBlend > 0.5f && !stanceLocked;
        instance.setPose(playerShootClip_,
                         (1.0f - anim.shoot) * shootDuration, anim.shoot,
                         walking ? playerWalkClip_ : playerIdleClip_,
                         walking ? walkTime : idleTime,
                         1.0f - anim.shoot);
    } else if (anim.damage > 0.01f && playerHitClip_ >= 0) {
        const bool walking = anim.walkBlend > 0.5f && !stanceLocked;
        instance.setPose(playerHitClip_,
                         (1.0f - anim.damage) * hitDuration, anim.damage,
                         walking ? playerWalkClip_ : playerIdleClip_,
                         walking ? walkTime : idleTime,
                         1.0f - anim.damage);
    } else {
        const float walkWeight = stanceLocked ? 0.0f : anim.walkBlend;
        // Armed actors keep their arms in a ready-to-fire pose even when the
        // idle/walk clips would let them hang down: this is what keeps the
        // held weapon visibly in their hands (and readable at a distance).
        const float armedBlend = 0.82f;
        if (walkWeight > 0.01f) {
            instance.setPose(playerShootClip_, 0.0f, armedBlend,
                             playerWalkClip_, walkTime, 1.0f - armedBlend);
        } else {
            instance.setPose(playerShootClip_, 0.0f, armedBlend,
                             playerIdleClip_, idleTime, 1.0f - armedBlend);
        }
    }
    applyPlayerStancePose(instance, stance);
    instance.update();
}

// ---------------------------------------------------------------------------
// setPerformanceLevel – how hard the game is allowed to work
// ---------------------------------------------------------------------------
void Game::setPerformanceLevel(int level) {
    perfLevel = std::max(0, std::min(level, 2));
    static const char* const names[] = {"Low", "Balanced", "High"};
    std::cout << "Performance: " << names[perfLevel] << std::endl;
    // The renderer batches either way (identical picture); the profile decides
    // how much is prepared ahead of time and whether worker threads are used.
    if (perfLevel == 1 && threadPool_.threadCount() > 0) {
        // Balanced: leave the worker pool idle unless a load starts.
    }
}

// ---------------------------------------------------------------------------
// loadMap
// ---------------------------------------------------------------------------
bool Game::loadMap(const std::string& mapFile) {
    // Blocking path (startup, editor): parse + texture decode on this thread.
    activeMapFile_ = mapFile;
    std::unique_ptr<Map> loaded = MapLoader::loadBlocking(mapFile);
    if (!loaded) return false;
    installMap(std::move(loaded));
    return currentMap != nullptr;
}

void Game::requestMapLoad(const std::string& mapFile) {
    // Keep the current map on screen while the new one is parsed and its
    // textures are decoded on a worker thread.
    activeMapFile_ = mapFile;
    mapLoader_.start(mapFile);
}

void Game::pollMapLoad() {
    if (!mapLoader_.isLoading()) return;
    std::unique_ptr<Map> loaded = mapLoader_.pollFinished();
    if (loaded) {
        installMap(std::move(loaded));
    }
}

void Game::installMap(std::unique_ptr<Map> loaded) {
    renderer.markCameraCut();   // new world: no motion history
    if (currentMap) delete currentMap;
    currentMap = loaded.release();
    if (!currentMap) return;

    // Old-map class gadgets/walls are gone with the map; do not try to delete
    // their blocks from the freshly installed map.
    for (AbilityGadget& gadget : abilityGadgets_) gadget = AbilityGadget{};
    for (DynamicWall& wall : dynamicWalls_) wall = DynamicWall{};

    stopLocalBots();
    undeadNav_.reset();   // map geometry changed: rebuild lazily for Undead

    // Setup (or clear) bomb defusal state for the current mode. This is also
    // re-run when the menu changes the mode so stale sites disappear at once,
    // and it re-arms the server-round guards for a fresh match.
    refreshBombSitesForMode();
    resetVehiclesForMap();

    resetGame();

    // (Re)build the optional rigid-body sandbox for this map. It stays
    // disabled unless WEXYRON_PHYSICS_PROPS=1 or the player presses F8.
    initPhysicsProps();

    // A single-player match requested bots: the map is now available, so the
    // AI can load its collision/navigation copy of the same file.
    if (localBotsPending_) {
        localBotsPending_ = false;
        startLocalBots();
    }

    // Rebuild GPU-side state for the new map: the texture array (one bind for
    // every block texture) and the instanced world geometry.
    renderer.setThermalWorld(false);
    thermalWorldActive_ = false;
    renderer.refreshTextures(currentMap);
    renderer.buildWorld(currentMap);

    // A new map is a new match: the class board may open once more.
    roleSelectShownForMatch_ = false;

    // Now that weapons, window and renderer exist, apply the settings loaded
    // in the constructor (vsync, FPS cap, performance, infinite ammo,
    // bindings) - no restart needed to see them take effect.
    applySettings();
}

void Game::refreshBombSitesForMode() {
    // A mode change (or a freshly installed map) starts a fresh match: clear
    // every mode's survival bookkeeping as well as the bomb state.
    resetUndeadRun();
    kills_ = 0;
    deaths_ = 0;
    roundNumber_ = 1;
    teamAScore_ = 0;
    teamBScore_ = 0;
    roundTime = 0.0f;
    serverBombRoundId_ = 0;

    // Changing mode must not leave a planted/defusing bomb or its sites behind.
    isPlanting = false;
    isDefusing = false;
    plantProgress = 0.0f;
    defuseProgress = 0.0f;
    bomb.planted = false;
    bomb.defused = false;
    bomb.active = false;
    bomb.plantTime = 0.0f;
    bomb.defuseProgress = 0.0f;
    bomb.plantingTeam = 0;
    activeBombSites = 0;
    serverRoundEnded = false;
    serverPlantActor_ = 0;
    serverDefuseActor_ = 0;
    roundWinner = -1;
    roundEndReason = ROUND_END_NONE;
    roundTimeLeft = 0.0f;
    roundEndTimer = 0.0f;
    attackingTeam = 0;
    matchOver_ = false;
    matchWinner_ = -1;
    matchEnterHeld_ = false;

    // A new map / mode is a new economy: fresh money, clean loadout and the
    // round-1 grenades. Also forces infinite ammo off in economic modes.
    resetEconomyForMatch();

    // Only bomb defusal is round-based. Team vs team is a team deathmatch:
    // it uses the normal respawn flow and never owns bomb sites.
    const bool roundBased = currentGameMode == BOMB_DEFUSAL;
    bombDefusalMode = currentMap != nullptr && roundBased;
    if (!bombDefusalMode) {
        roundActive = false;
        roundEndTimer = 0.0f;
        return;
    }

    // Local bomb defusal has no server sending the round clock. Start the
    // round here so the countdown runs and round end -> next round works. On a
    // live server the authoritative BombStatePacket decides instead.
    if (!(networkClient && networkClient->isConnected())) {
        roundActive = true;
        roundTimeLeft = kLocalBombRoundTime;
    }

    // Load the current map's authored bomb sites.
    const auto& mapBombSites = currentMap->getBombSites();
    for (const auto& site : mapBombSites) {
        if (activeBombSites >= MAX_BOMB_SITES) break;
        bombSites[activeBombSites] = {
            site.position,
            glm::vec3(2.0f, 0.2f, 2.0f),  // default size
            true,
            site.label
        };
        activeBombSites++;
    }

    // Fallback for maps without authored sites.
    if (activeBombSites == 0) {
        bombSites[0] = {glm::vec3(5.0f, 0.1f, 5.0f), glm::vec3(2.0f, 0.2f, 2.0f), true, 'A'};
        bombSites[1] = {glm::vec3(-5.0f, 0.1f, -5.0f), glm::vec3(2.0f, 0.2f, 2.0f), true, 'B'};
        activeBombSites = 2;
    }
}

Map* Game::getCurrentMap() {
    return currentMap;
}

// ---------------------------------------------------------------------------
// formatMapDisplayName – Convert filename to display name
// ---------------------------------------------------------------------------
std::string Game::formatMapDisplayName(const std::string& filename) {
    // Remove .map extension
    std::string name = filename;
    size_t extPos = name.find(".map");
    if (extPos != std::string::npos) {
        name = name.substr(0, extPos);
    }

    // Replace underscores with spaces
    std::replace(name.begin(), name.end(), '_', ' ');

    // Capitalize first letter of each word
    bool capitalizeNext = true;
    for (char& c : name) {
        if (capitalizeNext && c >= 'a' && c <= 'z') {
            c = std::toupper(c);
            capitalizeNext = false;
        } else if (c == ' ') {
            capitalizeNext = true;
        }
    }

    return name;
}

// ---------------------------------------------------------------------------
// scanMapsFolder – Scan assets/maps folder for .map files
// ---------------------------------------------------------------------------
void Game::scanMapsFolder() {
    mapFiles.clear();
    mapDisplayNames.clear();
    mapPlayerCounts.clear();

    std::string mapsPath = "assets/maps";

    try {
        if (std::filesystem::exists(mapsPath) && std::filesystem::is_directory(mapsPath)) {
            for (const auto& entry : std::filesystem::directory_iterator(mapsPath)) {
                if (entry.is_regular_file()) {
                    std::string filename = entry.path().filename().string();
                    // Check if it's a .map file
                    if (filename.size() >= 4 && filename.substr(filename.size() - 4) == ".map") {
                        mapFiles.push_back(filename);
                        mapDisplayNames.push_back(formatMapDisplayName(filename));
                        mapPlayerCounts.push_back(0);
                    }
                }
            }
        }

        // Sort maps alphabetically by display name
        std::vector<size_t> indices(mapFiles.size());
        for (size_t i = 0; i < indices.size(); i++) indices[i] = i;
        std::sort(indices.begin(), indices.end(), [this](size_t a, size_t b) {
            return mapDisplayNames[a] < mapDisplayNames[b];
        });

        // Reorder vectors based on sorted indices
        std::vector<std::string> sortedFiles = mapFiles;
        std::vector<std::string> sortedNames = mapDisplayNames;
        std::vector<int> sortedCounts = mapPlayerCounts;

        for (size_t i = 0; i < indices.size(); i++) {
            mapFiles[i] = sortedFiles[indices[i]];
            mapDisplayNames[i] = sortedNames[indices[i]];
            mapPlayerCounts[i] = sortedCounts[indices[i]];
        }

        std::cout << "Loaded " << mapFiles.size() << " maps from " << mapsPath << std::endl;
        for (size_t i = 0; i < mapFiles.size(); i++) {
            std::cout << "  " << mapDisplayNames[i] << " (" << mapFiles[i] << ")" << std::endl;
        }
    } catch (const std::filesystem::filesystem_error& e) {
        std::cerr << "Error scanning maps folder: " << e.what() << std::endl;
        // Fallback to hardcoded maps if scanning fails
        mapFiles = {"simple.map", "large.map", "arena.map", "sniper.map", "complex.map", "team_arena.map"};
        mapDisplayNames = {"Simple", "Large", "Arena", "Sniper", "Complex", "Team Arena"};
        mapPlayerCounts = {0, 0, 0, 0, 0, 0};
    }
}



// ---------------------------------------------------------------------------
// resetGame – spawn player, reset health/ammo/weapons
// ---------------------------------------------------------------------------
void Game::resetGame() {
    renderer.markCameraCut();   // respawn moves the camera
    if (activeVehicle_ >= 0) {
        clearVehicleOccupancy();
        camera.Zoom = kDefaultFov;
    }
    // Base health, plus the chosen role's bonus when classes are active.
    // Roles are reset when the selection screen opens, so a fresh round picks
    // the right value in closeClassSelect()->applyRoleLoadout().
    playerMaxHealth = 100.0f +
        ((roleSelectionEnabled() && roles::valid(localRole_))
             ? static_cast<float>(roles::def(localRole_).maxHealthBonus)
             : 0.0f);
    playerHealth         = playerMaxHealth;
    playerDamageCooldown = 0.0f;
    damageEffectTime     = 0.0f;
    // A fresh life is never on fire and a new round starts with a clean slate
    // of tracer markers / remote burns.
    playerBurnTime_      = 0.0f;
    playerBurnDps_       = 0.0f;
    for (RemoteBurn& burn : remoteBurns_) burn = RemoteBurn{};
    for (TracerReveal& reveal : tracerReveals) reveal.active = false;
    isDead               = false;
    respawnPending_      = false;
    pendingRoundStart_   = false;
    pendingRoundStartFromServer_ = false;
    spawnProtectionTimer_ = 0.0f;
    spectatorMode        = false;
    spectatorTarget      = -1;
    isPlanting           = false;
    isDefusing           = false;
    plantProgress        = 0.0f;
    defuseProgress       = 0.0f;

    // Reset bomb state. The server-event guards are cleared from the next
    // authoritative "bomb reset" state packet, not here: a stale explosion
    // packet from the round that just ended must not trigger endRound() again.
    bomb.planted = false;
    bomb.defused = false;
    bomb.active = false;
    bomb.defuseProgress = 0.0f;

    // Spawn checks use the standing body box: a fresh life is never placed
    // in a spot that only fits while crouched or prone.
    stance_ = STANCE_STANDING;
    eyeHeightCurrent_ = eyeHeight;

    // Spawn at map spawn point
    if (currentMap) {
        // Every map spawn is checked for clearance: spawn points are authored
        // at arbitrary x/z (often the map centre), and maps without spawns
        // fall back to the middle platform (simple.map). A body placed inside
        // a block is what caused the constant "UNSTUCK" climbing.
        float yaw = camera.Yaw, pitch = camera.Pitch;
        auto trySpawn = [&](const glm::vec3& candidate) {
            glm::vec3 feet = candidate;
            if (!placeAtSafePosition(feet)) return false;
            playerPos = feet;
            return true;
        };

        bool placed = false;
        if (currentGameMode == TEAM_VS_TEAM || currentGameMode == BOMB_DEFUSAL) {
            // Bomb Defusal spawns follow the attacker/defender role. XOR with
            // attackingTeam makes every team spawn on the opposite side of
            // the map after the half-time role switch.
            int spawnSide = playerTeam & 1;
            if (currentGameMode == BOMB_DEFUSAL) spawnSide ^= attackingTeam & 1;
            TeamSpawn spawn = currentMap->getRandomTeamSpawn(spawnSide);
            yaw = spawn.yaw; pitch = spawn.pitch;
            placed = trySpawn(spawn.position);
        } else {
            SpawnPoint spawn = currentMap->getRandomSpawnPoint();
            yaw = spawn.yaw; pitch = spawn.pitch;
            placed = trySpawn(spawn.position);
        }

        // No usable spawn point: pick any authored one that has room.
        for (const SpawnPoint& spawn : currentMap->getSpawnPoints()) {
            if (placed) break;
            placed = trySpawn(spawn.position);
        }

        // Deterministic fallback (maps without spawns, or as a last resort):
        // search rings around the map centre, low spots first. A centre-only
        // spot high up (a rooftop) is kept as a last resort.
        if (!placed) {
            glm::vec3 best(0.0f);
            bool found = false;
            bool foundAway = false;
            for (float d = 0.0f; d <= 6.0f && !foundAway; d += 1.0f) {
                for (float y = 1.0f; y <= 9.0f && !foundAway; y += 1.0f) {
                    for (int i = 0; i < 8 && !foundAway; ++i) {
                        const float a = d == 0.0f ? 0.0f : static_cast<float>(i) * glm::pi<float>() * 0.25f;
                        glm::vec3 feet(std::cos(a) * d, y, std::sin(a) * d);
                        if (!placeAtSafePosition(feet)) continue;
                        if (!found) { best = feet; found = true; }
                        if (d > 0.0f || feet.y <= 2.5f) {
                            best = feet;
                            foundAway = true;
                        }
                    }
                }
            }
            if (found) {
                playerPos = best;
                placed = true;
            }
        }
        camera.Yaw = yaw;
        camera.Pitch = pitch;
    } else {
        playerPos    = glm::vec3(0.0f, 2.0f, 0.0f);
        camera.Yaw   = 0.0f;
        camera.Pitch = 0.0f;
    }

    std::cout << "Spawned at (" << playerPos.x << ", " << playerPos.y << ", " << playerPos.z << ")"
              << (bodyBlockedAt(playerPos) ? " - BLOCKED" : " - clear")
              << std::endl;

    playerVelocity = glm::vec3(0.0f);
    slopeSlideVelocity_ = glm::vec3(0.0f);
    stepSmoothOffset_ = 0.0f;
    camera.Position = glm::vec3(playerPos.x, playerPos.y + eyeHeight, playerPos.z);
    camera.updateCameraVectors();

    // Projectiles
    activeProjectiles = 0;
    for (int i = 0; i < MAX_PROJECTILES; i++) {
        projectiles[i].active = false;
        projectiles[i].type = 0; // Initialize type field
        projectiles[i].detonated = false; // Initialize detonated field
        projectilePrevPosInitialized[i] = false;
        projectilePrevPos[i] = glm::vec3(0.0f);
    }

    // Bullet holes
    bulletHoleCount = 0;
    for (int i = 0; i < MAX_BULLET_HOLES; i++)
        bulletHoles[i].lifetime = 0.0f;

    const bool preserveUndead = isUndeadMode() && preserveUndeadOnRespawn_;
    // Placed mines, dropped weapons and dropped ammo do not survive a reset,
    // except that a co-op Undead respawn preserves nearby floor loot.
    for (int i = 0; i < MAX_PLACED_MINES; ++i) placedMines[i].active = false;
    if (!preserveUndead) {
        for (int i = 0; i < MAX_DROPPED_WEAPONS; ++i) droppedWeapons[i].active = false;
        for (int i = 0; i < MAX_DROPPED_AMMO; ++i) droppedAmmo[i] = DroppedAmmo{};
    }
    // Smoke / gas clouds are tied to the map/round as well.
    for (SmokeCloud& cloud : smokeClouds) cloud.active = false;
    for (GasCloud& cloud : gasClouds_) cloud = GasCloud{};
    // Burning ground / pooled fuel does not survive a respawn or new round.
    for (FirePatch& patch : firePatches) patch.active = false;
    flameHitSoundCooldown_ = 0.0f;

    // Enemies (and clear any falling Undead supply crates on respawn).
    if (!preserveUndead) {
        activeEnemies = 0;
        for (int i = 0; i < MAX_ENEMIES; i++) {
            enemies[i].active = false;
            enemies[i].alive  = false;
            enemies[i].undeadKind = undead::WALKER;
            enemies[i].undeadActor = false;
            enemies[i].maxHealth = 50.0f;
            enemies[i].attackCooldown = 0.0f;
            enemies[i].navPath.clear();
            enemies[i].navIndex = 0;
            enemies[i].verticalVelocity = 0.0f;
            enemies[i].stuckTimer = 0.0f;
            enemies[i].revealStationaryTime = 0.0f;
            enemies[i].revealBlinkTime = -1.0f;
            enemies[i].wanderTimer = 0.0f;
            enemies[i].wanderSide = 1.0f;
        }
        for (SupplyDrop& drop : supplyDrops) drop = SupplyDrop{};
        supplyPlane_ = SupplyPlane{};
        if (isUndeadMode()) resetUndeadRun();
    }

    // Weapons
    currentWeapon    = PISTOL;
    currentWeaponInstance = pistol;
    sniperBoltSoundPending_ = false;
    sniperScoped_    = false;
    camera.Zoom      = kDefaultFov;
    pistolCooldown   = 0.0f;
    shotgunCooldown  = 0.0f;
    grenadeCooldown  = 0.0f;
    flashbangCooldown= 0.0f;
    // Fresh viewmodel pose: a spawn is not a weapon switch mid-aim.
    weaponRecoil_    = 0.0f;
    weaponSwitch_    = 1.0f;
    weaponBobAmount_ = 0.0f;
    weaponControl_   = 1.0f;
    weaponControlDelay_ = 0.0f;
    sprintBloom_     = 0.0f;
    weaponSwayX_     = 0.0f;
    weaponSwayY_     = 0.0f;
    meleeLight_      = 0.0f;
    meleeHeavy_       = 0.0f;

    // Ammo: every round starts with full magazines. Economic rounds keep the
    // pistol/knife and whatever was bought; other modes own everything.
    shieldWindowHits_ = weapon_defs::kShieldWindowMaxHits;
    shieldWindowBroken_ = false;
    shieldFlashCooldown_ = 0.0f;
    shieldFlashAnim_ = 0.0f;
    shieldBlockFlash_ = 0.0f;
    refillAllAmmo();
    resetRoundLoadout();
    // Fresh life / round: clear deployables, timed buffs and per-round use
    // counters while keeping the class-shop items already purchased. Then
    // re-apply the role's weapon passives (free Assaulter mags / Marksman
    // reload) in case the round reset cleared/created weapons.
    resetRoleAbilityState(false);
    if (roleSelectionEnabled() && roles::valid(localRole_)) {
        applyRolePassiveWeapons(false);
    }

    // Effects
    flashEffectTime = 0.0f;
    isFlashed       = false;

    // Audio: fresh footstep state (no phantom landing on spawn) and the
    // magazine being loaded before the round starts.
    wasOnGround  = true;
    footstepTimer = 0.0f;
    fallTime     = 0.0f;
    playUiSound("reload");

    // Opponents are server-driven bots only; the old local practice targets that
    // walked straight at the player are gone. Multiplayer still resets its bot
    // state so a new life starts clean.
    if (multiplayerMode)
        clearBots();

    // Remote PVP bookkeeping: a new life starts from a clean slate.
    for (int i = 0; i < MAX_REMOTE_PLAYERS; i++) {
        pvpRemotes_[i] = PvpRemote{};
    }

    gameState = PLAYING;
    capturePlayCursor(true);

    std::cout << "Game reset. HP=" << playerHealth << "/" << playerMaxHealth << std::endl;
}

// ---------------------------------------------------------------------------
// Economy, loadouts and ammo
// ---------------------------------------------------------------------------

Weapon* Game::weaponInstance(WeaponType weapon) const {
    switch (weapon) {
        case PISTOL:       return pistol;
        case PRO_PISTOL:   return proPistol;
        case PUMP_SHOTGUN: return shotgun;
        case SNIPER:       return sniper;
        case GRENADE:      return grenade;
        case FLASHBANG:    return flashbang;
        case KNIFE:        return knife;
        case BATTLE_AXE:   return battleAxe;
        case MACE:         return mace;
        case LUNGE_MINE:   return lungeMine;
        case RPG:          return rpg;
        case GATLING_GUN:  return gatlingGun;
        case AP_MINE:      return apMine;
        case SMOKE_GRENADE:return smokeGrenade;
        case FLAMETHROWER: return flamethrower;
        case SHIELD:       return shield;
        case GRENADE_LAUNCHER: return grenadeLauncher;
        default:           return nullptr;
    }
}

bool Game::weaponOwned(WeaponType weapon) const {
    switch (weapon) {
        case PUMP_SHOTGUN: return hasPrimaryShotgun_;
        case SNIPER:       return hasPrimarySniper_;
        case RPG:          return hasPrimaryRpg_;
        case GATLING_GUN:  return hasPrimaryGatling_;
        case FLAMETHROWER: return hasPrimaryFlamethrower_;
        case GRENADE_LAUNCHER: return hasPrimaryGrenadeLauncher_;
        case GRENADE:      return hasHEGrenade_;
        case FLASHBANG:    return hasFlashbang_;
        case AP_MINE:      return hasAPMine_;
        case SMOKE_GRENADE:return hasSmokeGrenade_;
        case BATTLE_AXE:   return meleeWeapon_ == BATTLE_AXE;
        case MACE:         return meleeWeapon_ == MACE;
        case LUNGE_MINE:   return meleeWeapon_ == LUNGE_MINE;
        case SHIELD:       return meleeWeapon_ == SHIELD;
        case KNIFE:        return meleeWeapon_ == KNIFE;
        case PRO_PISTOL:   return hasProPistol_;
        case PISTOL:       return !hasProPistol_;   // one sidearm at a time
        default:           return false;
    }
}

int Game::ownedPrimaryWeapon() const {
    if (hasPrimaryShotgun_)      return PUMP_SHOTGUN;
    if (hasPrimarySniper_)       return SNIPER;
    if (hasPrimaryRpg_)          return RPG;
    if (hasPrimaryGatling_)      return GATLING_GUN;
    if (hasPrimaryFlamethrower_) return FLAMETHROWER;
    if (hasPrimaryGrenadeLauncher_) return GRENADE_LAUNCHER;
    return -1;
}

bool Game::spawnDroppedWeaponPickup(WeaponType weapon, const glm::vec3& position,
                                    const glm::vec3& velocity, float lifetime) {
    for (int i = 0; i < MAX_DROPPED_WEAPONS; ++i) {
        if (droppedWeapons[i].active) continue;
        DroppedWeapon& slot = droppedWeapons[i];
        slot.weapon = weapon;
        slot.position = position;
        slot.velocity = velocity;
        slot.settled = false;
        slot.lifetime = lifetime;
        slot.active = true;
        slot.shieldWall = false;
        slot.yaw = 0.0f;
        return true;
    }
    return false;
}

void Game::dropReplacedWeapon(WeaponType weapon) {
    // Replaced shields are set down as cover, like manually dropping one.
    if (weapon == SHIELD) {
        const float yawRad = glm::radians(camera.Yaw);
        glm::vec3 forward(std::cos(yawRad), 0.0f, std::sin(yawRad));
        glm::vec3 pos = playerPos + forward * 0.9f;
        pos.y = playerPos.y;
        spawnShieldWall(pos, camera.Yaw);
        return;
    }
    // Toss the replaced item a little in front of the player so it lands as a
    // real pickup they can swap back to later (instead of silently vanishing).
    const float yaw = glm::radians(camera.Yaw);
    const float pitch = glm::radians(camera.Pitch);
    const glm::vec3 forward(std::cos(pitch) * std::cos(yaw),
                            std::sin(pitch),
                            std::cos(pitch) * std::sin(yaw));
    const glm::vec3 eye(playerPos.x, playerPos.y + eyeHeight, playerPos.z);
    glm::vec3 origin = eye + forward * 0.65f;
    origin.y = std::max(playerPos.y + 0.25f, origin.y);
    const glm::vec3 launch = forward * 1.8f + glm::vec3(0.0f, 1.1f, 0.0f);
    spawnDroppedWeaponPickup(weapon, origin, launch, 45.0f);
}

void Game::equipFallbackSidearm() {
    currentWeapon = hasProPistol_ ? PRO_PISTOL : PISTOL;
    currentWeaponInstance = hasProPistol_
                                ? static_cast<Weapon*>(proPistol)
                                : static_cast<Weapon*>(pistol);
    weaponSwitch_ = 1.0f;
    weaponInspect_ = 0.0f;
}

bool Game::acquireWeapon(WeaponType weapon, bool dropReplaced, bool autoEquip) {
    const int slot = weapon_defs::slotForWeaponId(static_cast<int>(weapon));
    if (slot == 1) {   // sidearm: exactly one pistol (starter vs pro)
        if (weapon == PRO_PISTOL) {
            if (hasProPistol_) {
                if (autoEquip) switchWeapon(PRO_PISTOL);
                return false;
            }
            if (dropReplaced) dropReplacedWeapon(PISTOL);
            hasProPistol_ = true;
            lastSidearm_ = PRO_PISTOL;
            if (autoEquip) switchWeapon(PRO_PISTOL);
            return true;
        }
        if (weapon == PISTOL) {
            if (!hasProPistol_) {
                if (autoEquip) switchWeapon(PISTOL);
                return false;
            }
            if (dropReplaced) dropReplacedWeapon(PRO_PISTOL);
            hasProPistol_ = false;
            lastSidearm_ = PISTOL;
            if (autoEquip) switchWeapon(PISTOL);
            return true;
        }
        return false;
    }

    if (slot == 0) {   // primary: one long gun carrying the whole slot
        const int current = ownedPrimaryWeapon();
        if (current == static_cast<int>(weapon)) {
            if (autoEquip) switchWeapon(weapon);
            return false;
        }
        if (current >= 0 && dropReplaced) {
            dropReplacedWeapon(static_cast<WeaponType>(current));
        }
        hasPrimaryShotgun_ = false;
        hasPrimarySniper_ = false;
        hasPrimaryRpg_ = false;
        hasPrimaryGatling_ = false;
        hasPrimaryFlamethrower_ = false;
        hasPrimaryGrenadeLauncher_ = false;
        switch (weapon) {
            case PUMP_SHOTGUN:      hasPrimaryShotgun_ = true;      break;
            case SNIPER:            hasPrimarySniper_ = true;       break;
            case RPG:               hasPrimaryRpg_ = true;          break;
            case GATLING_GUN:       hasPrimaryGatling_ = true;      break;
            case FLAMETHROWER:      hasPrimaryFlamethrower_ = true; break;
            case GRENADE_LAUNCHER:  hasPrimaryGrenadeLauncher_ = true; break;
            default: return false;
        }
        lastPrimary_ = weapon;
        if (autoEquip) switchWeapon(weapon);
        return true;
    }

    if (slot == 2) {   // melee: exactly one blade / blunt / charge
        if (meleeWeapon_ == weapon) {
            if (autoEquip) switchWeapon(weapon);
            return false;
        }
        // The starter knife is the fallback melee gear: never drop it as clutter
        // when a bought melee weapon takes the slot.
        if (dropReplaced && meleeWeapon_ != KNIFE) dropReplacedWeapon(meleeWeapon_);
        meleeWeapon_ = weapon;
        if (weapon == LUNGE_MINE && lungeMine && lungeMine->getAmmo() <= 0) {
            lungeMine->setAmmo(1);
        }
        if (autoEquip) switchWeapon(weapon);
        return true;
    }

    if (slot == 3) {   // grenades: at most two distinct types
        WeaponType owned[4];
        int count = 0;
        ownedGrenadeTypes(owned, count);
        for (int i = 0; i < count; ++i) {
            if (owned[i] == weapon) {
                if (autoEquip) switchWeapon(weapon);
                return false;
            }
        }
        const int limit = std::max(1, roleGrenadeTypeLimit());
        while (grenadeTypeCount() >= limit) {
            WeaponType dropType = weapon;
            bool found = false;
            if (lastGrenade_ != weapon &&
                Weapon::isGrenadeType(static_cast<Weapon::WeaponType>(lastGrenade_)) &&
                weaponOwned(lastGrenade_)) {
                dropType = lastGrenade_;
                found = true;
            } else {
                ownedGrenadeTypes(owned, count);
                for (int i = 0; i < count; ++i) {
                    if (owned[i] != weapon) {
                        dropType = owned[i];
                        found = true;
                        break;
                    }
                }
            }
            if (!found) break;
            if (dropReplaced) dropReplacedWeapon(dropType);
            switch (dropType) {
                case GRENADE:       hasHEGrenade_ = false;    break;
                case FLASHBANG:     hasFlashbang_ = false;    break;
                case AP_MINE:       hasAPMine_ = false;       break;
                case SMOKE_GRENADE: hasSmokeGrenade_ = false; break;
                default: break;
            }
        }
        switch (weapon) {
            case GRENADE:       hasHEGrenade_ = true;    break;
            case FLASHBANG:     hasFlashbang_ = true;    break;
            case AP_MINE:       hasAPMine_ = true;       break;
            case SMOKE_GRENADE: hasSmokeGrenade_ = true; break;
            default: return false;
        }
        // Replacing the grenade currently in hand must not leave a stale
        // currentWeapon behind.
        if (!weaponOwned(currentWeapon)) equipFallbackSidearm();
        if (autoEquip) switchWeapon(weapon);
        return true;
    }

    return false;
}

void Game::refreshWeaponInfiniteAmmo() {
    // Paid modes own their ammo economy: the infinite-ammo option must never
    // turn them into a sandbox. Everywhere else the option applies.
    infiniteAmmoMode = opInfiniteAmmo_ ||
                       (gameSettings_.infiniteAmmo && !isPaidMode());
    if (pistol)    pistol->setInfiniteAmmo(infiniteAmmoMode);
    if (proPistol) proPistol->setInfiniteAmmo(infiniteAmmoMode);
    if (shotgun)   shotgun->setInfiniteAmmo(infiniteAmmoMode);
    if (sniper)    sniper->setInfiniteAmmo(infiniteAmmoMode);
    if (grenade)   grenade->setInfiniteAmmo(infiniteAmmoMode);
    if (flashbang) flashbang->setInfiniteAmmo(infiniteAmmoMode);
    if (smokeGrenade) smokeGrenade->setInfiniteAmmo(infiniteAmmoMode);
    if (rpg)       rpg->setInfiniteAmmo(infiniteAmmoMode);
    if (gatlingGun) gatlingGun->setInfiniteAmmo(infiniteAmmoMode);
    if (flamethrower) flamethrower->setInfiniteAmmo(infiniteAmmoMode);
    if (grenadeLauncher) grenadeLauncher->setInfiniteAmmo(infiniteAmmoMode);
    if (apMine)    apMine->setInfiniteAmmo(infiniteAmmoMode);
    if (knife)     knife->setInfiniteAmmo(true);   // melee has no ammo
    if (battleAxe) battleAxe->setInfiniteAmmo(true);
    if (mace)      mace->setInfiniteAmmo(true);
    if (shield)    shield->setInfiniteAmmo(true);
    // The lunge mine is a one-use item: never infinite.
    if (lungeMine) lungeMine->setInfiniteAmmo(false);
}

ammo::Type Game::weaponAmmo(WeaponType weapon) const {
    const int id = static_cast<int>(weapon);
    if (id < 0 || id >= weapon_defs::kWeaponCount) return ammo::FMJ;
    return weaponAmmo_[id];
}

void Game::setWeaponAmmo(WeaponType weapon, ammo::Type type) {
    const int id = static_cast<int>(weapon);
    if (id < 0 || id >= weapon_defs::kWeaponCount) return;
    if (!weapon_defs::ammoAllowedForWeapon(id, type)) return;
    weaponAmmo_[id] = ammo::valid(type) ? type : ammo::FMJ;

    Weapon* target = nullptr;
    switch (weapon) {
        case PISTOL:      target = pistol; break;
        case PRO_PISTOL:  target = proPistol; break;
        case PUMP_SHOTGUN:target = shotgun; break;
        case SNIPER:      target = sniper; break;
        case RPG:         target = rpg; break;
        case GATLING_GUN: target = gatlingGun; break;
        case GRENADE_LAUNCHER: target = grenadeLauncher; break;
        default: break;
    }
    if (target) target->setAmmoType(weaponAmmo_[id]);
}

void Game::applyWeaponAmmo() {
    auto apply = [this](Weapon* w) {
        if (!w) return;
        w->setAmmoType(weaponAmmo_[static_cast<int>(w->getType())]);
    };
    apply(pistol);
    apply(proPistol);
    apply(shotgun);
    apply(sniper);
    apply(rpg);
    apply(gatlingGun);
    apply(grenadeLauncher);
}

void Game::resetWeaponAmmo() {
    for (int i = 0; i < weapon_defs::kWeaponCount; ++i) {
        weaponAmmo_[i] = static_cast<ammo::Type>(weapon_defs::defaultAmmoForWeapon(i));
    }
    applyWeaponAmmo();
}

float Game::loadoutWeight() const {
    int primary = -1;
    if (hasPrimarySniper_)       primary = SNIPER;
    else if (hasPrimaryShotgun_) primary = PUMP_SHOTGUN;
    else if (hasPrimaryRpg_)     primary = RPG;
    else if (hasPrimaryGatling_) primary = GATLING_GUN;
    else if (hasPrimaryFlamethrower_) primary = FLAMETHROWER;
    else if (hasPrimaryGrenadeLauncher_) primary = GRENADE_LAUNCHER;
    const int sidearm = hasProPistol_ ? PRO_PISTOL : PISTOL;
    return weapon_defs::loadoutWeight(primary, sidearm,
                                      static_cast<int>(meleeWeapon_),
                                      hasHEGrenade_, hasFlashbang_, hasAPMine_,
                                      hasSmokeGrenade_, armor_);
}

float Game::loadoutMovementScale() const {
    return weapon_defs::movementScale(loadoutWeight());
}

float Game::loadoutJumpScale() const {
    return weapon_defs::jumpScale(loadoutWeight());
}

uint16_t Game::weaponUpgradeMask(WeaponType weapon) const {
    const int id = static_cast<int>(weapon);
    if (id < 0 || id >= weapon_defs::kWeaponCount) return weapon_defs::UPG_NONE;
    return weaponUpgrades_[id];
}

void Game::setWeaponUpgrade(WeaponType weapon, uint16_t upgrade, bool owned) {
    const int id = static_cast<int>(weapon);
    if (id < 0 || id >= weapon_defs::kWeaponCount) return;
    if (owned) {
        weaponUpgrades_[id] |= upgrade;
    } else {
        weaponUpgrades_[id] = static_cast<uint16_t>(weaponUpgrades_[id] & ~upgrade);
    }
    applyWeaponUpgrades();
}

void Game::applyWeaponUpgrades() {
    auto apply = [this](Weapon* w) {
        if (!w) return;
        w->setUpgrades(weaponUpgrades_[static_cast<int>(w->getType())]);
    };
    apply(pistol);
    apply(proPistol);
    apply(shotgun);
    apply(sniper);
    apply(rpg);
    apply(gatlingGun);
    apply(flamethrower);
    apply(shield);
    apply(grenadeLauncher);
}

void Game::clearWeaponUpgrades() {
    for (uint16_t& mask : weaponUpgrades_) mask = weapon_defs::UPG_NONE;
    for (uint16_t& mask : roleGrantedUpgrades_) mask = 0;
    shieldWindowHits_ = weapon_defs::kShieldWindowMaxHits;
    shieldWindowBroken_ = false;
    applyWeaponUpgrades();
}

void Game::refillAllAmmo() {
    if (pistol)    pistol->refill();
    if (proPistol) proPistol->refill();
    if (shotgun)   shotgun->refill();
    if (sniper)    sniper->refill();
    if (grenade)   grenade->refill();
    if (flashbang) flashbang->refill();
    if (smokeGrenade) smokeGrenade->refill();
    if (lungeMine) lungeMine->refill();
    if (flamethrower) flamethrower->refill();
    if (grenadeLauncher) grenadeLauncher->refill();
    if (shield) shield->refill();
    shieldWindowHits_ = weapon_defs::kShieldWindowMaxHits;
    shieldWindowBroken_ = false;
    shieldFlashCooldown_ = 0.0f;
    shieldFlashAnim_ = 0.0f;
    shieldBlockFlash_ = 0.0f;
    // Legacy mirrors used by the old per-weapon helpers and the console log.
    pistolAmmo     = pistol ? pistol->getAmmo() : 0;
    shotgunAmmo    = shotgun ? shotgun->getAmmo() : 0;
    grenadeCount   = grenade ? grenade->getAmmo() : 0;
    flashbangCount = flashbang ? flashbang->getAmmo() : 0;
    smokeGrenadeCount = smokeGrenade ? smokeGrenade->getAmmo() : 0;
}

void Game::resetRoundLoadout() {
    if (isUndeadMode()) {
        if (preserveUndeadOnRespawn_) {
            // Co-op respawn: keep the bought gear, money and shared wave.
            if (!weaponOwned(currentWeapon)) {
                currentWeapon = PISTOL;
                currentWeaponInstance = pistol;
            }
            return;
        }
        // Offline survival runs are fresh every respawn: restart the wave
        // director and drop back in with the starter pistol + knife.
        resetEconomyForMatch();
        currentWeapon = PISTOL;
        currentWeaponInstance = pistol;
        resetUndeadRun();
        return;
    }
    const bool lostLoadout = isEconomyMode() && diedThisRound_;
    if (isEconomyMode()) {
        if (lostLoadout) {
            // CS-style round loss: a player who died last round starts with
            // only the pistol + knife. Money and the loss bonus persist; the
            // bought ammo / attachments are lost with the gear.
            hasPrimaryShotgun_ = false;
            hasPrimarySniper_ = false;
            hasPrimaryRpg_ = false;
            hasPrimaryGatling_ = false;
            hasPrimaryFlamethrower_ = false;
            hasPrimaryGrenadeLauncher_ = false;
            hasProPistol_ = false;
            hasHEGrenade_ = false;
            hasFlashbang_ = false;
            hasAPMine_ = false;
            hasSmokeGrenade_ = false;
            armor_ = 0;
            defuseKit_ = false;
            meleeWeapon_ = KNIFE;
            lastPrimary_ = PUMP_SHOTGUN;
            lastSidearm_ = PISTOL;
            resetWeaponAmmo();
            clearWeaponUpgrades();
            roleItems_ = 0;
        } else if (firstEconomyRound_) {
            // Only the very first round of a fresh match hands out the free
            // grenades. A survivor keeps whatever gear they bought.
            hasHEGrenade_ = true;
            hasFlashbang_ = true;
            hasAPMine_ = false;
            hasSmokeGrenade_ = false;
        }
        firstEconomyRound_ = false;
    } else {
        // Non-economic modes: the buy menu is a free loadout screen. Keep the
        // primary the player picked (only one is carried at a time).
        hasHEGrenade_ = true;
        hasFlashbang_ = true;
        hasAPMine_ = false;
        hasSmokeGrenade_ = false;
        armor_ = 0;
        defuseKit_ = false;
    }

    if (grenade && !hasHEGrenade_) grenade->setAmmo(0);
    if (flashbang && !hasFlashbang_) flashbang->setAmmo(0);
    if (apMine && !hasAPMine_) apMine->setAmmo(0);
    if (smokeGrenade && !hasSmokeGrenade_) smokeGrenade->setAmmo(0);
    grenadeCount = grenade ? grenade->getAmmo() : 0;
    flashbangCount = flashbang ? flashbang->getAmmo() : 0;
    apMineCount = apMine ? apMine->getAmmo() : 0;
    smokeGrenadeCount = smokeGrenade ? smokeGrenade->getAmmo() : 0;

    // Spawn with the primary that was last held, if it is still owned.
    if (isEconomyMode() && weaponOwned(lastPrimary_)) {
        currentWeapon = lastPrimary_;
        if (lastPrimary_ == SNIPER) {
            currentWeaponInstance = static_cast<Weapon*>(sniper);
        } else if (lastPrimary_ == RPG) {
            currentWeaponInstance = static_cast<Weapon*>(rpg);
        } else if (lastPrimary_ == GATLING_GUN) {
            currentWeaponInstance = static_cast<Weapon*>(gatlingGun);
        } else if (lastPrimary_ == FLAMETHROWER) {
            currentWeaponInstance = static_cast<Weapon*>(flamethrower);
        } else if (lastPrimary_ == GRENADE_LAUNCHER) {
            currentWeaponInstance = static_cast<Weapon*>(grenadeLauncher);
        } else {
            currentWeaponInstance = static_cast<Weapon*>(shotgun);
        }
    } else if (hasProPistol_ && lastSidearm_ == PRO_PISTOL) {
        // No primary: respawn with the sidearm last carried.
        currentWeapon = PRO_PISTOL;
        currentWeaponInstance = proPistol;
    }

    // Never keep holding gear the new round did not grant.
    if (!weaponOwned(currentWeapon)) {
        currentWeapon = hasProPistol_ ? PRO_PISTOL : PISTOL;
        currentWeaponInstance = hasProPistol_
                                    ? static_cast<Weapon*>(proPistol)
                                    : static_cast<Weapon*>(pistol);
    }

    // The death penalty applies once, to the next round spawn.
    diedThisRound_ = false;
}

void Game::resetEconomyForMatch() {
    const bool paid = isPaidMode();
    const bool undeadMode = isUndeadMode();
    money_ = paid ? economy::kStartingMoney : 0;
    armor_ = 0;
    defuseKit_ = false;
    lossStreak_ = 0;
    firstEconomyRound_ = true;
    if (!(networkClient && networkClient->isConnected())) {
        freezeTime_ = economy::kSinglePlayerFreezeTime;
    }
    buyTimeLeft_ = freezeTime_ + economy::kBuyGraceSeconds;
    roundAge_ = 0.0f;
    buyWindowClosed_ = false;
    hasPrimaryShotgun_ = !paid;
    hasPrimarySniper_ = false;   // only one primary at a time
    hasPrimaryRpg_ = false;
    hasPrimaryGatling_ = false;
    hasPrimaryFlamethrower_ = false;
    hasPrimaryGrenadeLauncher_ = false;
    hasHEGrenade_ = !paid;
    hasFlashbang_ = !paid;
    hasAPMine_ = false;
    hasSmokeGrenade_ = false;
    // The starter pistol is always owned; the pro pistol is a purchase.
    hasProPistol_ = false;
    lastSidearm_ = PISTOL;
    // A new match starts with the default knife; melee upgrades are bought.
    meleeWeapon_ = KNIFE;
    if (lungeMine) lungeMine->setAmmo(1);
    lastPrimary_ = PUMP_SHOTGUN;
    // Ammo types and weapon upgrades are per-match purchases: a fresh match
    // starts on FMJ (HE for the RPG) with no attachments.
    resetWeaponAmmo();
    clearWeaponUpgrades();
    diedThisRound_ = false;
    if (undeadMode) {
        // Undead starts with only the pistol + knife; every crate/weapon is
        // ordered with elimination money.
        hasPrimaryShotgun_ = false;
        hasHEGrenade_ = false;
        hasFlashbang_ = false;
    }
    // A new match resets class-shop ownership and ability state as well.
    clearRoleItemsForNewMatch();
    refreshWeaponInfiniteAmmo();
}

void Game::absorbArmor(float& damage, ammo::Type ammoType) {
    if (damage <= 0.0f || armor_ <= 0) return;
    const float absorbed = std::min(damage * ammo::armorAbsorb(ammoType),
                                    static_cast<float>(armor_));
    damage -= absorbed;
    armor_ = std::max(0, armor_ - static_cast<int>(std::ceil(absorbed)));
}

void Game::awardKillMoney() {
    if (!isPaidMode()) return;
    money_ = std::min(economy::kMaxMoney, money_ + economy::kKillReward);
}

void Game::awardRoundMoney(int winner) {
    if (!isEconomyMode()) return;
    if (winner == (playerTeam & 1)) {
        money_ = std::min(economy::kMaxMoney, money_ + economy::kRoundWinReward);
        lossStreak_ = 0;
    } else if (winner == 0 || winner == 1) {
        ++lossStreak_;
        money_ = std::min(economy::kMaxMoney,
                          money_ + economy::lossBonus(lossStreak_));
    }
}

bool Game::applyBuyItem(economy::Item item, bool free) {
    if (item == economy::ITEM_NONE) return false;
    const bool roleActive = roleSelectionEnabled() && roles::valid(localRole_);
    const int roleId = roleActive ? static_cast<int>(localRole_) : 0;
    const int ammoType = weapon_defs::itemAmmoType(static_cast<int>(item));
    // Mode restrictions are shared with the buy menu and the server: a row
    // that is locked in the menu must not be applied through another path.
    if (ammoType >= 0) {
        if (!roles::allowsAmmoInMode(roleId, ammoType,
                                     static_cast<int>(currentGameMode))) {
            return false;
        }
    } else if (!weapon_defs::itemAllowedInMode(static_cast<int>(item),
                                               static_cast<int>(currentGameMode))) {
        return false;
    }
    if (roles::isRoleItem(item)) {
        if (!roleActive || !roles::isRoleShopItem(roleId, item)) return false;
    }
    const int itemCost = roles::priceFor(roleId, item);
    if (!free) {
        // Online economic purchases are only applied from the server's
        // authoritative EconomyStatePacket (see buyItem).
        if (!isPaidMode() || !canOpenBuyMenu()) return false;
        if (money_ < itemCost) return false;
    }

    if (roles::isRoleItem(item)) {
        if (!applyRoleShopItem(item, free)) return false;
        if (!free) money_ = std::max(0, money_ - itemCost);
        playUiSound("pickup");
        if (gameState == BUY_MENU) buildBuyMenuEntries();
        return true;
    }

    const bool economic = isPaidMode() && !free;
    switch (item) {
        case economy::ITEM_KEVLAR:
            if (economic && armor_ >= 100) return false;
            armor_ = 100;
            break;
        case economy::ITEM_DEFUSE_KIT:
            if (economic && defuseKit_) return false;
            defuseKit_ = true;
            break;
        case economy::ITEM_PRIMARY_SHOTGUN:
            if (economic && hasPrimaryShotgun_) return false;
            if (shotgun) shotgun->refill();
            acquireWeapon(PUMP_SHOTGUN, true, true);
            break;
        case economy::ITEM_PRIMARY_SNIPER:
            if (economic && hasPrimarySniper_) return false;
            if (sniper) sniper->refill();
            acquireWeapon(SNIPER, true, true);
            break;
        case economy::ITEM_PRIMARY_RPG:
            if (economic && hasPrimaryRpg_) return false;
            if (rpg) rpg->refill();
            acquireWeapon(RPG, true, true);
            break;
        case economy::ITEM_PRIMARY_GATLING:
            if (economic && hasPrimaryGatling_) return false;
            if (gatlingGun) gatlingGun->refill();
            acquireWeapon(GATLING_GUN, true, true);
            break;
        case economy::ITEM_PRIMARY_FLAMETHROWER:
            if (economic && hasPrimaryFlamethrower_) return false;
            if (flamethrower) flamethrower->refill();
            acquireWeapon(FLAMETHROWER, true, true);
            break;
        case economy::ITEM_PRIMARY_GRENADE_LAUNCHER:
            if (economic && hasPrimaryGrenadeLauncher_) return false;
            if (grenadeLauncher) grenadeLauncher->refill();
            acquireWeapon(GRENADE_LAUNCHER, true, true);
            break;
        case economy::ITEM_HE_GRENADE:
            if (economic && hasHEGrenade_) return false;
            if (economic && grenadeTypeCount() >= roleGrenadeTypeLimit()) return false;
            if (grenade) grenade->setAmmo(free ? grenade->getInitialAmmo() : economy::kMaxGrenadePieces);
            grenadeCount = grenade ? grenade->getAmmo() : 0;
            acquireWeapon(GRENADE, true, false);
            break;
        case economy::ITEM_FLASHBANG:
            if (economic && hasFlashbang_) return false;
            if (economic && grenadeTypeCount() >= roleGrenadeTypeLimit()) return false;
            if (flashbang) flashbang->setAmmo(free ? flashbang->getInitialAmmo() : economy::kMaxGrenadePieces);
            flashbangCount = flashbang ? flashbang->getAmmo() : 0;
            acquireWeapon(FLASHBANG, true, false);
            break;
        case economy::ITEM_GRENADE_AP_MINE:
            if (economic && hasAPMine_) return false;
            if (economic && grenadeTypeCount() >= roleGrenadeTypeLimit()) return false;
            if (apMine) apMine->setAmmo(free ? apMine->getInitialAmmo() : economy::kMaxGrenadePieces);
            apMineCount = apMine ? apMine->getAmmo() : 0;
            acquireWeapon(AP_MINE, true, false);
            break;
        case economy::ITEM_SMOKE_GRENADE:
            if (economic && hasSmokeGrenade_) return false;
            if (economic && grenadeTypeCount() >= roleGrenadeTypeLimit()) return false;
            if (smokeGrenade) smokeGrenade->setAmmo(free ? smokeGrenade->getInitialAmmo() : economy::kMaxGrenadePieces);
            smokeGrenadeCount = smokeGrenade ? smokeGrenade->getAmmo() : 0;
            acquireWeapon(SMOKE_GRENADE, true, false);
            break;
        case economy::ITEM_SIDEARM_PISTOL:
            acquireWeapon(PISTOL, true, true);
            break;
        case economy::ITEM_SIDEARM_PRO_PISTOL:
            if (economic && hasProPistol_) return false;
            if (proPistol) proPistol->refill();
            acquireWeapon(PRO_PISTOL, true, true);
            break;
        case economy::ITEM_MELEE_KNIFE:
            if (economic && meleeWeapon_ == KNIFE) return false;
            acquireWeapon(KNIFE, true, true);
            break;
        case economy::ITEM_MELEE_AXE:
            if (economic && meleeWeapon_ == BATTLE_AXE) return false;
            acquireWeapon(BATTLE_AXE, true, true);
            break;
        case economy::ITEM_MELEE_MACE:
            if (economic && meleeWeapon_ == MACE) return false;
            acquireWeapon(MACE, true, true);
            break;
        case economy::ITEM_MELEE_LUNGE:
            if (economic && meleeWeapon_ == LUNGE_MINE) return false;
            if (lungeMine) lungeMine->setAmmo(1);   // one fresh charge
            acquireWeapon(LUNGE_MINE, true, true);
            break;
        case economy::ITEM_MELEE_SHIELD:
            if (economic && meleeWeapon_ == SHIELD) return false;
            shieldWindowHits_ = weapon_defs::kShieldWindowMaxHits;
            shieldWindowBroken_ = false;
            acquireWeapon(SHIELD, true, true);
            break;
        case economy::ITEM_AMMO_FMJ:
        case economy::ITEM_AMMO_AP:
        case economy::ITEM_AMMO_JHP:
        case economy::ITEM_AMMO_APHE:
        case economy::ITEM_AMMO_HE:
        case economy::ITEM_AMMO_HEAT:
        case economy::ITEM_AMMO_TANDEM:
        case economy::ITEM_AMMO_SHRAPNEL:
        case economy::ITEM_AMMO_FRANGIBLE:
        case economy::ITEM_AMMO_RUBBER:
        case economy::ITEM_AMMO_APCR:
        case economy::ITEM_AMMO_SABOT:
        case economy::ITEM_AMMO_SUBSONIC:
        case economy::ITEM_AMMO_INCENDIARY:
        case economy::ITEM_AMMO_GL_STANDARD:
        case economy::ITEM_AMMO_GL_EMP:
        case economy::ITEM_AMMO_GL_IMPACT:
        case economy::ITEM_AMMO_GL_SMOKE:
        case economy::ITEM_AMMO_GL_GAS: {
            const int id = weapon_defs::itemAmmoType(item);
            if (id < 0) return false;
            const ammo::Type type = static_cast<ammo::Type>(id);
            if (!weapon_defs::ammoAllowedForWeapon(
                    static_cast<int>(currentWeapon), id)) {
                return false;
            }
            if (economic && weaponAmmo(currentWeapon) == type) return false;
            setWeaponAmmo(currentWeapon, type);
            break;
        }
        default:
            return false;
    }

    if (!free) money_ = std::max(0, money_ - itemCost);
    applyRolePassiveWeapons(false);
    playUiSound("pickup");
    return true;
}

bool Game::applyWeaponUpgrade(WeaponType weapon, uint16_t upgrade, bool free) {
    const int id = static_cast<int>(weapon);
    if (id < 0 || id >= weapon_defs::kWeaponCount) return false;
    if (upgrade == weapon_defs::UPG_NONE) return false;
    if ((weapon_defs::upgradeMaskForWeapon(id) & upgrade) == 0) return false;
    if (!weaponOwned(weapon)) return false;
    if ((weaponUpgradeMask(weapon) & upgrade) != 0) return false;
    const uint16_t ownedMask = weaponUpgradeMask(weapon);
    if (weapon_defs::upgradeConflicts(ownedMask, upgrade)) {
        // A free Assaulter extended magazine must not block buying a drum.
        const bool onlyFreeExtended =
            upgrade == weapon_defs::UPG_DRUM_MAG &&
            (ownedMask & ~weapon_defs::UPG_EXTENDED_MAG) == 0 &&
            (roleGrantedUpgrades_[id] & weapon_defs::UPG_EXTENDED_MAG) != 0;
        if (!onlyFreeExtended) return false;
    }

    if (!free) {
        if (!isPaidMode() || !canOpenBuyMenu()) return false;
        const int roleId = (roleSelectionEnabled() && roles::valid(localRole_))
                               ? static_cast<int>(localRole_) : 0;
        const int cost = roles::upgradePriceFor(roleId, upgrade);
        if (money_ < cost) return false;
        money_ -= cost;
    }
    if (upgrade == weapon_defs::UPG_DRUM_MAG) {
        weaponUpgrades_[id] = static_cast<uint16_t>(
            (weaponUpgrades_[id] & ~weapon_defs::UPG_EXTENDED_MAG) |
            weapon_defs::UPG_DRUM_MAG);
        applyWeaponUpgrades();
    } else {
        setWeaponUpgrade(weapon, upgrade, true);
    }
    roleGrantedUpgrades_[id] = static_cast<uint16_t>(
        roleGrantedUpgrades_[id] & ~weapon_defs::UPG_EXTENDED_MAG);
    if (weapon == SHIELD && upgrade == weapon_defs::UPG_SHIELD_WINDOW) {
        shieldWindowHits_ = weapon_defs::kShieldWindowMaxHits;
        shieldWindowBroken_ = false;
    }
    playUiSound("pickup");
    return true;
}

bool Game::applyAmmoPurchase(WeaponType weapon, economy::Item item, bool free) {
    const int type = weapon_defs::itemAmmoType(static_cast<int>(item));
    if (type < 0) return false;
    const int weaponId = static_cast<int>(weapon);
    if (!weaponOwned(weapon)) return false;
    if (!weapon_defs::ammoAllowedForWeapon(weaponId, type)) return false;
    const int roleId = (roleSelectionEnabled() && roles::valid(localRole_))
                           ? static_cast<int>(localRole_) : 0;
    if (!roles::allowsAmmoInMode(roleId, type,
                                 static_cast<int>(currentGameMode))) {
        return false;
    }
    if (!free && isPaidMode() && weaponAmmo(weapon) == type) return false;

    if (!free) {
        if (!isPaidMode() || !canOpenBuyMenu()) return false;
        const int cost = roles::priceFor(roleId, item);
        if (money_ < cost) return false;
        money_ -= cost;
    }
    setWeaponAmmo(weapon, static_cast<ammo::Type>(type));
    playUiSound("pickup");
    return true;
}

void Game::buyAmmo(WeaponType weapon, economy::Item item) {
    if (networkClient && networkClient->isConnected()) {
        networkClient->sendBuyAction(static_cast<uint8_t>(item),
                                     static_cast<uint8_t>(weapon));
        playUiSound("ui_select");
        return;
    }
    if (isUndeadMode()) {
        const int cost = economy::price(item);
        if (!canOpenBuyMenu() || !canOrderSupplyAmmo(weapon, item) ||
            !canQueueSupplyDrop() || money_ < cost) {
            playDryFire();
            return;
        }
        SupplyDrop drop;
        drop.payload = SupplyDrop::PAYLOAD_AMMO;
        drop.weapon = weapon;
        drop.item = item;
        if (!queueSupplyDrop(drop)) { playDryFire(); return; }
        money_ = std::max(0, money_ - cost);
        playUiSound("ui_select");
        buildUpgradeEntries();
        return;
    }
    applyAmmoPurchase(weapon, item, !isPaidMode());
    buildUpgradeEntries();
}

void Game::buyUpgrade(uint16_t upgrade) {
    if (!upgradePanelOpen_ || upgrade == weapon_defs::UPG_NONE) return;

    // Online the server owns money and the upgrade table, exactly like a
    // normal purchase. It answers with the authoritative EconomyState.
    if (networkClient && networkClient->isConnected()) {
        networkClient->sendUpgradeAction(static_cast<uint8_t>(upgradeWeapon_), upgrade);
        playUiSound("ui_select");
        return;
    }

    if (isUndeadMode()) {
        const int weaponId = static_cast<int>(upgradeWeapon_);
        const int cost = weapon_defs::upgradePrice(upgrade);
        bool alreadyInFlight = false;
        for (const SupplyDrop& pending : supplyDrops) {
            if (pending.active && pending.payload == SupplyDrop::PAYLOAD_UPGRADE &&
                pending.weapon == upgradeWeapon_ && pending.upgrade == upgrade) {
                alreadyInFlight = true;
                break;
            }
        }
        if (!canOpenBuyMenu() || !canQueueSupplyDrop() || money_ < cost ||
            alreadyInFlight ||
            !weaponOwned(upgradeWeapon_) ||
            (weapon_defs::upgradeMaskForWeapon(weaponId) & upgrade) == 0 ||
            (weaponUpgradeMask(upgradeWeapon_) & upgrade) != 0 ||
            weapon_defs::upgradeConflicts(weaponUpgradeMask(upgradeWeapon_), upgrade)) {
            playDryFire();
            return;
        }
        SupplyDrop drop;
        drop.payload = SupplyDrop::PAYLOAD_UPGRADE;
        drop.weapon = upgradeWeapon_;
        drop.upgrade = upgrade;
        if (!queueSupplyDrop(drop)) { playDryFire(); return; }
        money_ = std::max(0, money_ - cost);
        playUiSound("ui_select");
        buildUpgradeEntries();
        return;
    }

    applyWeaponUpgrade(upgradeWeapon_, upgrade, !isPaidMode());
    buildUpgradeEntries();
}

void Game::buyItem(economy::Item item) {
    // Online: ask the server. It validates money, loadout and the buy phase,
    // then sends back the authoritative economy state. Free modes are also
    // server-tracked (cost 0) so armor/loadout behave for every player.
    if (networkClient && networkClient->isConnected()) {
        networkClient->sendBuyAction(static_cast<uint8_t>(item));
        playUiSound("ui_select");
        return;
    }
    if (isUndeadMode()) {
        const int cost = economy::price(item);
        if (!canOpenBuyMenu() || !canOrderSupplyItem(item) ||
            !canQueueSupplyDrop() || money_ < cost) {
            playDryFire();
            buildBuyMenuEntries();
            return;
        }
        SupplyDrop drop;
        const int ammoId = weapon_defs::itemAmmoType(static_cast<int>(item));
        if (ammoId >= 0) {
            if (!canOrderSupplyAmmo(currentWeapon, item)) {
                playDryFire();
                buildBuyMenuEntries();
                return;
            }
            drop.payload = SupplyDrop::PAYLOAD_AMMO;
            drop.weapon = currentWeapon;
        } else {
            drop.payload = SupplyDrop::PAYLOAD_ITEM;
        }
        drop.item = item;
        if (!queueSupplyDrop(drop)) {
            playDryFire();
            buildBuyMenuEntries();
            return;
        }
        money_ = std::max(0, money_ - cost);
        playUiSound("ui_select");
        buildBuyMenuEntries();
        return;
    }
    applyBuyItem(item, !isPaidMode());
    buildBuyMenuEntries();
}

bool Game::applySellItem(economy::Item item, bool free) {
    if (item == economy::ITEM_NONE) return false;

    const bool economic = isPaidMode() && !free;
    const int roleId = (roleSelectionEnabled() && roles::valid(localRole_))
                           ? static_cast<int>(localRole_) : 0;
    int refund = 0;
    switch (item) {
        case economy::ITEM_KEVLAR:
            if (armor_ <= 0) return false;
            refund = roles::priceFor(roleId, item);
            armor_ = 0;
            break;
        case economy::ITEM_DEFUSE_KIT:
            if (!defuseKit_) return false;
            refund = roles::priceFor(roleId, item);
            defuseKit_ = false;
            break;
        case economy::ITEM_PRIMARY_SHOTGUN:
            if (!hasPrimaryShotgun_) return false;
            refund = roles::priceFor(roleId, item);
            hasPrimaryShotgun_ = false;
            break;
        case economy::ITEM_PRIMARY_SNIPER:
            if (!hasPrimarySniper_) return false;
            refund = roles::priceFor(roleId, item);
            hasPrimarySniper_ = false;
            break;
        case economy::ITEM_PRIMARY_RPG:
            if (!hasPrimaryRpg_) return false;
            refund = roles::priceFor(roleId, item);
            hasPrimaryRpg_ = false;
            break;
        case economy::ITEM_PRIMARY_GATLING:
            if (!hasPrimaryGatling_) return false;
            refund = roles::priceFor(roleId, item);
            hasPrimaryGatling_ = false;
            break;
        case economy::ITEM_PRIMARY_FLAMETHROWER:
            if (!hasPrimaryFlamethrower_) return false;
            refund = roles::priceFor(roleId, item);
            hasPrimaryFlamethrower_ = false;
            break;
        case economy::ITEM_PRIMARY_GRENADE_LAUNCHER:
            if (!hasPrimaryGrenadeLauncher_) return false;
            refund = roles::priceFor(roleId, item);
            hasPrimaryGrenadeLauncher_ = false;
            break;
        case economy::ITEM_SIDEARM_PRO_PISTOL:
            if (!hasProPistol_) return false;
            refund = roles::priceFor(roleId, item);
            hasProPistol_ = false;
            if (lastSidearm_ == PRO_PISTOL) lastSidearm_ = PISTOL;
            break;
        case economy::ITEM_MELEE_AXE:
            if (meleeWeapon_ != BATTLE_AXE) return false;
            refund = roles::priceFor(roleId, item);
            meleeWeapon_ = KNIFE;
            break;
        case economy::ITEM_MELEE_MACE:
            if (meleeWeapon_ != MACE) return false;
            refund = roles::priceFor(roleId, item);
            meleeWeapon_ = KNIFE;
            break;
        case economy::ITEM_MELEE_LUNGE:
            if (meleeWeapon_ != LUNGE_MINE) return false;
            refund = roles::priceFor(roleId, item);
            meleeWeapon_ = KNIFE;
            if (lungeMine) lungeMine->setAmmo(1);
            break;
        case economy::ITEM_MELEE_SHIELD:
            if (meleeWeapon_ != SHIELD) return false;
            refund = roles::priceFor(roleId, item);
            meleeWeapon_ = KNIFE;
            if (currentWeapon == SHIELD) {
                currentWeapon = KNIFE;
                currentWeaponInstance = knife;
            }
            break;
        case economy::ITEM_HE_GRENADE:
            if (!hasHEGrenade_) return false;
            refund = roles::priceFor(roleId, item);
            hasHEGrenade_ = false;
            if (grenade) grenade->setAmmo(0);
            grenadeCount = 0;
            break;
        case economy::ITEM_FLASHBANG:
            if (!hasFlashbang_) return false;
            refund = roles::priceFor(roleId, item);
            hasFlashbang_ = false;
            if (flashbang) flashbang->setAmmo(0);
            flashbangCount = 0;
            break;
        case economy::ITEM_GRENADE_AP_MINE:
            if (!hasAPMine_) return false;
            refund = roles::priceFor(roleId, item);
            hasAPMine_ = false;
            if (apMine) apMine->setAmmo(0);
            apMineCount = 0;
            break;
        case economy::ITEM_SMOKE_GRENADE:
            if (!hasSmokeGrenade_) return false;
            refund = roles::priceFor(roleId, item);
            hasSmokeGrenade_ = false;
            if (smokeGrenade) smokeGrenade->setAmmo(0);
            smokeGrenadeCount = 0;
            break;
        default:
            // Starter pistol / knife / HE+Flashbang freebies are not sellable.
            return false;
    }

    if (economic) {
        money_ = std::min<int>(economy::kMaxMoney, money_ + refund);
    }
    // Never keep holding a primary / melee the player no longer owns.
    if (currentWeaponInstance && !weaponOwned(currentWeapon)) {
        currentWeapon = hasProPistol_ ? PRO_PISTOL : PISTOL;
        currentWeaponInstance = hasProPistol_
                                    ? static_cast<Weapon*>(proPistol)
                                    : static_cast<Weapon*>(pistol);
    }
    return true;
}

bool Game::sellItem(economy::Item item) {
    if (item == economy::ITEM_NONE) return false;
    if (networkClient && networkClient->isConnected()) {
        networkClient->sendSellAction(static_cast<uint8_t>(item));
        playUiSound("ui_select");
        return true;
    }
    const bool sold = applySellItem(item, !isPaidMode());
    buildBuyMenuEntries();
    if (sold) playUiSound("pickup");
    else playDryFire();
    return sold;
}

// ---------------------------------------------------------------------------
// initKeyBindings
// ---------------------------------------------------------------------------
void Game::initKeyBindings() {
    // Bindings come from the settings (defaults when no file exists yet).
    applySettings();
}

// ---------------------------------------------------------------------------
// GLFW callbacks
// ---------------------------------------------------------------------------
void Game::capturePlayCursor(bool resetLook) {
    if (!window) return;
    // Focus first: GLFW_CURSOR_DISABLED only grabs on the active window.
    // When the exe is double-clicked the console is active, and inside a VM
    // the host may hold the grab — without focus the cursor stays fully free
    // ("cannot look around"). Clicking the game window then focuses it and
    // the next frame captures.
    glfwFocusWindow(window);
    // True relative motion (WM_INPUT on Windows, evdev/libinput on Linux).
    // Without it, an absolute-mode VM tablet/grid (QEMU default) reports
    // absolute positions, so a disabled cursor stuck at the window edge
    // produces no deltas or inverted look. Supported on both platforms;
    // gracefully skipped where it is not.
    if (glfwRawMouseMotionSupported()) {
        glfwSetInputMode(window, GLFW_RAW_MOUSE_MOTION, GLFW_TRUE);
    }
    // Only hide/grab when focused. Hiding while unfocused leaves an
    // invisible cursor with no capture — the player cannot click to recover.
    const int focused = glfwGetWindowAttrib(window, GLFW_FOCUSED);
    if (focused) {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_DISABLED);
    } else {
        glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
    if (resetLook) {
        // Forget the menu hover position so the first gameplay move does
        // not spin the camera to the menu's last cursor location.
        firstMouse = true;
        lastX = 400.0f;
        lastY = 300.0f;
    }
}

void Game::mouseCallback(GLFWwindow* window, double xpos, double ypos) {
    Game* game = static_cast<Game*>(glfwGetWindowUserPointer(window));
    if (!game) return;
    if (game->firstMouse) {
        game->lastX      = (float)xpos;
        game->lastY      = (float)ypos;
        game->firstMouse = false;
    }
    float xoffset =  (float)xpos - game->lastX;
    float yoffset =  game->lastY - (float)ypos;
    game->lastX   = (float)xpos;
    game->lastY   = (float)ypos;
    // While scoped the same mouse distance should move the aim less: the
    // zoomed image amplifies every pixel of look movement.
    if (game->sniperScoped_) {
        xoffset *= 0.35f;
        yoffset *= 0.35f;
    }
    // Player look is always active; the editor only looks while the right
    // mouse button is held, so its panels stay clickable. The console frees
    // the mouse for its input line and never turns the camera.
    if (!game->consoleOpen_ && !game->droneRemoteOpen_ &&
        (game->gameState == PLAYING ||
         (game->gameState == MAP_EDITOR && game->editorLookActive_))) {
        game->camera.ProcessMouseMovement(xoffset, yoffset);
    }
}

void Game::scrollCallback(GLFWwindow* window, double /*xoffset*/, double yoffset) {
    Game* game = static_cast<Game*>(glfwGetWindowUserPointer(window));
    if (!game) return;

    // The wheel switches weapons during a match. It no longer zooms the world
    // camera (the sniper scope stays on its own held binding). Menus and death
    // screens ignore the wheel; the editor uses it for placement distance and
    // texture cycling.
    if (game->gameState == PLAYING && !game->consoleOpen_ && !game->isDead &&
        !game->spectatorMode && yoffset != 0.0) {
        game->pendingWeaponScroll_ = yoffset > 0.0 ? -1 : 1;
    } else if (game->gameState == MAP_EDITOR && yoffset != 0.0) {
        game->pendingEditorScroll_ += yoffset > 0.0 ? 1 : -1;
    }
}
