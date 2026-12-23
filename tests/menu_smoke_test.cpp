#include "core/game.hpp"
#include "ui/ui_helpers.hpp"
#include "ui/menu.hpp"
#include "core/settings.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

// Deterministic smoke test for the menu framework. Runs with a real GL
// context (Xvfb or a desktop) and drives the menu with synthetic input.

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %d: %s\n", __LINE__, #c); ++failures; } } while (0)

/// Build input where exactly one key is down (edge + held).
static menu::MenuInput oneKey(int key, menu::MouseState* mouse = nullptr) {
    (void)mouse;
    menu::MenuInput in;
    in.pressed = [key](int k) { return k == key; };
    in.held = [key](int k) { return k == key; };
    in.isModifier = [](int) { return false; };
    return in;
}

static menu::MenuInput noKey() {
    menu::MenuInput in;
    in.pressed = [](int) { return false; };
    in.held = [](int) { return false; };
    in.isModifier = [](int) { return false; };
    return in;
}

int main() {
    // This test rebinds keys, so it must never write the player's real
    // settings file. CUBE_SETTINGS_PATH sends it to a scratch file instead.
    const std::string settingsPath =
        (std::filesystem::temp_directory_path() / "wexyron_menu_smoke_settings.cfg").string();
#ifdef _WIN32
    _putenv_s("CUBE_SETTINGS_PATH", settingsPath.c_str());
#else
    setenv("CUBE_SETTINGS_PATH", settingsPath.c_str(), 1);
#endif

    Game game(800, 600);
    game.init();

    // Cycle rows skip options the platform cannot run (greyed-out entries).
    {
        menu::Row row = menu::cycle("TEST", {"A", "B", "C"}, 0, nullptr);
        row.optionEnabled = {true, false, true};
        row.cycleValue(+1);
        CHECK(row.optionIndex == 2);
        row.cycleValue(+1);
        CHECK(row.optionIndex == 0);
        row.optionIndex = 1;   // a saved value that is unavailable
        row.cycleValue(-1);
        CHECK(row.optionIndex == 0);
    }

    // Regression: the main menu must exist as soon as init() is done. A menu
    // state without a page draws an empty screen (the "blank screen" bug).
    CHECK(game.debugMainMenuReady());

    // ── Settings overview: one entry per group, then CONTROLS ──────────────
    // (Every group must stay reachable; the single long page used to push
    // AUDIO off the screen.)
    game.debugOpenMenu("settings");
    std::printf("--- settings overview ---\n");
    game.debugMenuDump();
    {
        const menu::Page* page = game.debugMenuPage();
        CHECK(page != nullptr);
        std::vector<std::string> labels;
        if (page)
            for (const menu::Row& row : page->rows) labels.push_back(row.label);
        const std::vector<std::string> expected = {"GAMEPLAY", "ROLES", "VIDEO", "AUDIO",
                                                   "INTERFACE", "CONTROLS"};
        CHECK(labels == expected);
    }

    // ── GAMEPLAY page: one row per setting of the group ────────────────────
    game.debugOpenMenu("gameplay");
    std::printf("--- gameplay page ---\n");
    game.debugMenuDump();
    std::vector<menu::Row> rows;
    {
        menu::Page* page = game.debugMenuPage();
        CHECK(page != nullptr);
        if (page) rows = page->rows;
    }

    // Toggle the first setting with ENTER and check the game member changed.
    const bool before = game.gameSettings().infiniteAmmo;
    menu::MouseState mouse;
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse,
                       oneKey(GLFW_KEY_ENTER));
    CHECK(game.gameSettings().infiniteAmmo != before);

    // One frame sees one activation, even though the framework asks "ENTER?"
    // and "KP ENTER?" separately for the same press (the bug where a held or
    // repeated ENTER toggled the setting again and again): count activations.
    {
        int activations = 0;
        menu::Page* page = game.debugMenuPage();
        const bool now = game.gameSettings().infiniteAmmo;
        for (menu::Row& row : page->rows) {
            if (row.kind == menu::RowKind::Toggle) {
                row.onChanged = [&activations, now](bool on) {
                    ++activations;
                    CHECK(on != now);   // every activation is a real change
                };
                break;
            }
        }
        menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse,
                           oneKey(GLFW_KEY_ENTER));
        CHECK(activations == 1);
    }

    std::printf("--- settings page after toggle ---\n");
    game.debugMenuDump();
    for (size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].kind == menu::RowKind::Toggle) std::printf("  toggle row %zu: %s\n", i, rows[i].value.c_str());
    }

    // ── ROLES page: one enable switch per class ────────────────────────────
    game.debugOpenMenu("roles");
    {
        menu::Page* page = game.debugMenuPage();
        CHECK(page != nullptr);
        int toggles = 0;
        if (page) {
            for (const menu::Row& row : page->rows) {
                if (row.kind == menu::RowKind::Toggle) ++toggles;
            }
        }
        CHECK(toggles == 12);
    }
    CHECK(game.debugRoleAllowedForTest(roles::MARKSMAN));
    CHECK(game.debugMenuSelect("MARKSMAN"));
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse,
                       oneKey(GLFW_KEY_ENTER));
    CHECK(!game.debugRoleAllowedForTest(roles::MARKSMAN));
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse,
                       oneKey(GLFW_KEY_ENTER));
    CHECK(game.debugRoleAllowedForTest(roles::MARKSMAN));

    // ── Key capture: rebind with a synthetic key press ─────────────────────
    game.debugOpenMenu("settings");
    // Select the CONTROLS row and open it.
    CHECK(game.debugMenuSelect("CONTROLS"));
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse, oneKey(GLFW_KEY_ENTER));
    std::printf("--- controls page ---\n");
    game.debugMenuDump();
    CHECK(game.debugMenuDepth() == 2);

    // CONTROLS has an AGENT ABILITIES tab: one signature-ability key per
    // class. The agent keys stay off the main controls page.
    {
        menu::Page* controlsPage = game.debugMenuPage();
        CHECK(controlsPage != nullptr);
        if (controlsPage) {
            CHECK(controlsPage->title == "CONTROLS");
            bool sawAgentTab = false;
            for (const menu::Row& row : controlsPage->rows) {
                if (row.label == "AGENT ABILITIES") sawAgentTab = true;
                CHECK(row.label != "SCOUT DRONE");
            }
            CHECK(sawAgentTab);
        }
    }
    CHECK(game.debugMenuSelect("AGENT ABILITIES"));
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse,
                       oneKey(GLFW_KEY_ENTER));
    CHECK(game.debugMenuDepth() == 3);
    {
        menu::Page* agentPage = game.debugMenuPage();
        CHECK(agentPage != nullptr);
        int keybinds = 0;
        bool sawScoutDrone = false;
        if (agentPage) {
            CHECK(agentPage->title == "AGENT ABILITIES");
            for (const menu::Row& row : agentPage->rows) {
                if (row.kind == menu::RowKind::Keybind) ++keybinds;
                if (row.label == "SCOUT DRONE") sawScoutDrone = true;
            }
        }
        CHECK(keybinds == roles::COUNT - 1);
        CHECK(sawScoutDrone);
    }
    CHECK(game.debugMenuSelect("SCOUT DRONE"));
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse,
                       oneKey(GLFW_KEY_ENTER));
    CHECK(menu::isCapturing(*game.debugMenuView()));
    const int oldDrone = game.gameSettings().bindAgentAbility[roles::DRONE_OPERATOR];
    const int newDrone = (oldDrone == GLFW_KEY_F) ? GLFW_KEY_G : GLFW_KEY_F;
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse,
                       oneKey(newDrone));
    CHECK(!menu::isCapturing(*game.debugMenuView()));
    CHECK(game.gameSettings().bindAgentAbility[roles::DRONE_OPERATOR] == newDrone);
    // ESC pops the agent tab back to CONTROLS.
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse,
                       oneKey(GLFW_KEY_ESCAPE));
    CHECK(game.debugMenuDepth() == 2);

    CHECK(game.debugMenuSelect("JUMP"));
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse, oneKey(GLFW_KEY_ENTER));
    CHECK(menu::isCapturing(*game.debugMenuView()));
    const int oldJump = game.gameSettings().bindJump;
    // Bind a key that is not the current one (the settings file may already
    // have JUMP on F from an earlier run).
    const int newJump = (oldJump == GLFW_KEY_F) ? GLFW_KEY_G : GLFW_KEY_F;
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse, oneKey(newJump));
    CHECK(!menu::isCapturing(*game.debugMenuView()));
    CHECK(game.gameSettings().bindJump == newJump);
    CHECK(game.gameSettings().bindJump != oldJump);

    // ESC on the controls page pops back to settings (and to that row).
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse, oneKey(GLFW_KEY_ESCAPE));
    CHECK(game.debugMenuDepth() == 1);
    CHECK(game.debugMenuSelection() >= 0);

    // ── NEW GAME flow: mode cards -> match length cards -> map list ───────
    game.debugOpenMenu("maps");
    {
        // The first page of NEW GAME holds the four game-mode boxes and the
        // ROLES switch in the same menu.
        menu::Page* page = game.debugMenuPage();
        CHECK(page != nullptr);
        bool sawDeathmatch = false, sawTeam = false, sawBomb = false, sawUndead = false;
        bool sawRoles = false;
        if (page) {
            CHECK(page->cardColumns == 2);
            for (const menu::Row& row : page->rows) {
                if (row.card && row.label == "DEATHMATCH") sawDeathmatch = true;
                if (row.card && row.label == "TEAM DEATHMATCH") sawTeam = true;
                if (row.card && row.label == "BOMB DEFUSAL") sawBomb = true;
                if (row.card && row.label == "UNDEAD") sawUndead = true;
                if (row.kind == menu::RowKind::Toggle && row.label == "ROLES") sawRoles = true;
            }
        }
        CHECK(sawDeathmatch);
        CHECK(sawTeam);
        CHECK(sawBomb);
        CHECK(sawUndead);
        CHECK(sawRoles);
    }
    // Roles toggles on/off in the same menu.
    {
        const bool before = game.gameSettings().roleSelect;
        CHECK(game.debugMenuSelect("ROLES"));
        menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse,
                           oneKey(GLFW_KEY_ENTER));
        CHECK(game.gameSettings().roleSelect != before);
        menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse,
                           oneKey(GLFW_KEY_ENTER));
        CHECK(game.gameSettings().roleSelect == before);
    }

    // Choosing a mode opens the match-length boxes (FREE PLAY / SWIFT / NORMAL).
    CHECK(game.debugMenuSelect("DEATHMATCH"));
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse, oneKey(GLFW_KEY_ENTER));
    CHECK(game.debugGameMode() == Game::DEATHMATCH);
    CHECK(game.debugMenuDepth() == 2);
    {
        menu::Page* page = game.debugMenuPage();
        CHECK(page != nullptr);
        if (page) {
            CHECK(page->title == "MATCH LENGTH");
            int cards = 0;
            bool sawFree = false, sawSwift = false, sawNormal = false;
            for (const menu::Row& row : page->rows) {
                if (!row.card) continue;
                ++cards;
                if (row.label == "FREE PLAY") sawFree = true;
                if (row.label == "SWIFT") sawSwift = true;
                if (row.label == "NORMAL") sawNormal = true;
                CHECK(!row.detail.empty());
            }
            CHECK(cards == 3);
            CHECK(sawFree);
            CHECK(sawSwift);
            CHECK(sawNormal);
        }
    }
    // Picking a match length pushes the map list on top.
    CHECK(game.debugMenuSelect("SWIFT"));
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse, oneKey(GLFW_KEY_ENTER));
    CHECK(game.debugMenuDepth() == 3);
    {
        menu::Page* page = game.debugMenuPage();
        CHECK(page != nullptr);
        if (page) {
            CHECK(page->title == "SELECT MAP");
            CHECK(page->coverPreview);
            const int sel = game.debugMenuSelection();
            CHECK(sel >= 0 && sel < static_cast<int>(page->rows.size()));
            CHECK(page->rows[sel].kind == menu::RowKind::Action);
        }
    }
    // ESC walks back: map list -> match length -> mode cards.
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse, oneKey(GLFW_KEY_ESCAPE));
    CHECK(game.debugMenuDepth() == 2);
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse, oneKey(GLFW_KEY_ESCAPE));
    CHECK(game.debugMenuDepth() == 1);

    // Undead skips the match-length step and goes straight to map selection.
    CHECK(game.debugMenuSelect("UNDEAD"));
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse, oneKey(GLFW_KEY_ENTER));
    CHECK(game.debugGameMode() == Game::UNDEAD);
    CHECK(game.debugMenuDepth() == 2);
    {
        menu::Page* page = game.debugMenuPage();
        CHECK(page != nullptr);
        if (page) CHECK(page->title == "SELECT MAP");
    }
    menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse, oneKey(GLFW_KEY_ESCAPE));
    CHECK(game.debugMenuDepth() == 1);

    // ── Scrolling: a long page keeps the selection inside the window ───────
    menu::Page longPage("SCROLL", "TEST");
    for (int i = 0; i < 30; ++i) longPage.add(menu::action("ROW " + std::to_string(i), nullptr));
    game.debugShowPage(std::move(longPage));
    for (int i = 0; i < 20; ++i) {
        menu::processInput(*game.debugMenuView(), game.windowHandle(), mouse, oneKey(GLFW_KEY_DOWN));
    }
    CHECK(game.debugMenuSelection() == 20);
    // MenuView::draw would compute the window; the dump must not crash and the
    // selection must still be the visible one.
    game.debugMenuDump();

    // Shooting: the binding is stored as "mouse:0" and must reach the engine as
    // a *mouse button*, not as a key code (that made shooting do nothing).
    if (game.gameSettings().bindShoot == settings::mouseBinding(GLFW_MOUSE_BUTTON_LEFT)) {
        CHECK(game.debugShootButton() == GLFW_MOUSE_BUTTON_LEFT);
        CHECK(game.debugShootKey() < 0);
    }

    // A key binding for shooting must work too: fire on the key, not the mouse.
    game.gameSettings().bindShoot = GLFW_KEY_F;
    game.applySettingsForTest();
    CHECK(game.debugShootButton() < 0);
    CHECK(game.debugShootKey() == GLFW_KEY_F);

    std::printf(failures ? "MENU TEST: %d FAILURES\n" : "MENU TEST: ALL OK\n", failures);
    return failures ? 1 : 0;
}
