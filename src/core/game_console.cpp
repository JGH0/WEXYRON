/**
 * @file game_console.cpp
 * @brief In-game developer console / chat input, commands and completion.
 *
 * Pressing the CONSOLE / CHAT binding (T by default, rebindable in Settings >
 * Controls) opens a Minecraft-style input line during gameplay. Lines starting
 * with '/' are executed locally in single player; plain text is reserved for
 * the upcoming global chat. Tab completes commands, subcommands and undead
 * names; unknown commands always leave a visible error line.
 */

#define GLFW_INCLUDE_NONE
#include "game.hpp"
#include "../ui/ui_helpers.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <sstream>

namespace {

std::string trimCopy(const std::string& text) {
    size_t begin = 0, end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(begin, end - begin);
}

std::string lowerCopy(std::string text) {
    for (char& c : text) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string normalizedName(const std::string& text) {
    std::string out;
    for (char c : text) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (std::isalnum(u)) out.push_back(static_cast<char>(std::tolower(u)));
    }
    return out;
}

std::vector<std::string> splitWords(const std::string& text) {
    std::vector<std::string> words;
    std::istringstream in(text);
    std::string word;
    while (in >> word) words.push_back(word);
    return words;
}

bool startsWithNoCase(const std::string& text, const std::string& prefix) {
    if (prefix.size() > text.size()) return false;
    for (size_t i = 0; i < prefix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(text[i])) !=
            std::tolower(static_cast<unsigned char>(prefix[i]))) return false;
    }
    return true;
}

bool parseInteger(const std::string& text, long long& out) {
    if (text.empty()) return false;
    try {
        size_t used = 0;
        const long long value = std::stoll(text, &used, 10);
        if (used != text.size()) return false;
        out = value;
        return true;
    } catch (...) {
        return false;
    }
}

bool parseOnOff(const std::string& text, bool& out) {
    const std::string t = lowerCopy(text);
    if (t == "on" || t == "true" || t == "1" || t == "yes") { out = true; return true; }
    if (t == "off" || t == "false" || t == "0" || t == "no") { out = false; return true; }
    return false;
}

int findUndeadKind(const std::string& input) {
    const std::string wanted = normalizedName(input);
    if (wanted.empty()) return -1;
    for (int k = 0; k < undead::KIND_COUNT; ++k) {
        const undead::Kind kind = static_cast<undead::Kind>(k);
        if (wanted == normalizedName(undead::name(kind)) ||
            wanted == normalizedName(undead::modelStem(kind))) {
            return k;
        }
    }
    return -1;
}

std::vector<std::string> undeadNameCompletions() {
    std::vector<std::string> names;
    for (int k = 0; k < undead::KIND_COUNT; ++k) {
        const undead::Kind kind = static_cast<undead::Kind>(k);
        auto add = [&](std::string name) {
            name = lowerCopy(name);
            if (std::find(names.begin(), names.end(), name) == names.end())
                names.push_back(std::move(name));
        };
        add(undead::modelStem(kind));
        add(undead::name(kind));
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::string longestCommonPrefix(const std::vector<std::string>& values) {
    if (values.empty()) return "";
    std::string prefix = values.front();
    for (size_t i = 1; i < values.size() && !prefix.empty(); ++i) {
        size_t n = 0;
        while (n < prefix.size() && n < values[i].size() &&
               std::tolower(static_cast<unsigned char>(prefix[n])) ==
                   std::tolower(static_cast<unsigned char>(values[i][n]))) {
            ++n;
        }
        prefix.resize(n);
    }
    return prefix;
}

} // namespace

// ---------------------------------------------------------------------------
// Open / close / input
// ---------------------------------------------------------------------------

bool Game::canOpenConsole() const {
    if (!gameInProgress_) return false;
    return gameState == PLAYING || gameState == DEAD ||
           gameState == BUY_MENU || gameState == CLASS_SELECT;
}

void Game::openConsole() {
    if (consoleOpen_) return;
    consoleOpen_ = true;
    consoleInput_.clear();
    consoleEnterHeld_ = true;
    consoleEscapeHeld_ = true;
    consoleTabHeld_ = true;
    consoleBackspaceHeld_ = true;
    if (window) glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
}

void Game::closeConsole() {
    if (!consoleOpen_) return;
    consoleOpen_ = false;
    consoleInput_.clear();
    consoleEnterHeld_ = false;
    consoleEscapeHeld_ = false;
    consoleTabHeld_ = false;
    consoleBackspaceHeld_ = false;
    if (window) {
        if (gameState == PLAYING) capturePlayCursor(false);
        else glfwSetInputMode(window, GLFW_CURSOR, GLFW_CURSOR_NORMAL);
    }
    firstMouse = true;
}

void Game::processConsoleInput(float /*deltaTime*/) {
    auto pressed = [this](int key) { return debugKeyDownForTest(key); };

    const bool escapeDown = pressed(GLFW_KEY_ESCAPE);
    if (escapeDown && !consoleEscapeHeld_) {
        consoleEscapeHeld_ = true;
        closeConsole();
        return;
    }
    consoleEscapeHeld_ = escapeDown;

    const bool enterDown = pressed(GLFW_KEY_ENTER) || pressed(GLFW_KEY_KP_ENTER);
    if (enterDown && !consoleEnterHeld_) {
        consoleEnterHeld_ = true;
        submitConsoleInput();
        return;
    }
    consoleEnterHeld_ = enterDown;

    const bool tabDown = pressed(GLFW_KEY_TAB);
    if (tabDown && !consoleTabHeld_) {
        consoleTabHeld_ = true;
        consoleAutocomplete();
    }
    consoleTabHeld_ = tabDown;

    const bool backDown = pressed(GLFW_KEY_BACKSPACE);
    if (backDown && !consoleBackspaceHeld_) {
        consoleBackspaceHeld_ = true;
        if (!consoleInput_.empty()) consoleInput_.pop_back();
    }
    consoleBackspaceHeld_ = backDown;
}

void Game::charCallback(GLFWwindow* window, unsigned int codepoint) {
    Game* game = static_cast<Game*>(glfwGetWindowUserPointer(window));
    if (!game || !game->consoleOpen_) return;
    if (codepoint < 32 || codepoint >= 127) return;   // printable ASCII
    if (game->consoleInput_.size() >= kConsoleMaxLength) return;
    game->consoleInput_.push_back(static_cast<char>(codepoint));
}

// ---------------------------------------------------------------------------
// Output / completion
// ---------------------------------------------------------------------------

void Game::addConsoleLine(const std::string& text) {
    if (text.empty()) return;
    consoleLines_.push_back(text);
    if (consoleLines_.size() > 60) {
        consoleLines_.erase(consoleLines_.begin(),
                            consoleLines_.begin() +
                                static_cast<long>(consoleLines_.size() - 60));
    }
    consoleMessageTimer_ = 8.0f;
    std::cout << "[Console] " << text << std::endl;
}

bool Game::consoleAutocomplete() {
    const std::string input = consoleInput_;
    const bool trailingSpace = !input.empty() &&
        std::isspace(static_cast<unsigned char>(input.back()));
    const size_t lastSpace = input.find_last_of(" \t");
    const std::string before = lastSpace == std::string::npos
                                   ? std::string()
                                   : input.substr(0, lastSpace + 1);
    const std::string prefix = trailingSpace
                                   ? std::string()
                                   : (lastSpace == std::string::npos
                                          ? input
                                          : input.substr(lastSpace + 1));
    const std::string completedText = trailingSpace ? input : before;
    const std::vector<std::string> done = splitWords(completedText);

    std::vector<std::string> candidates;
    auto addCandidates = [&](std::initializer_list<const char*> list) {
        for (const char* item : list) candidates.emplace_back(item);
    };

    if (done.empty()) {
        addCandidates({"/undead", "/op", "/cash", "/vehicle", "/help"});
    } else {
        const std::string root = lowerCopy(done[0]);
    if (root == "/undead") {
            if (done.size() == 1) {
                addCandidates({"spawn", "round"});
            } else if (lowerCopy(done[1]) == "spawn" && done.size() == 2) {
                candidates = undeadNameCompletions();
            }
        } else if (root == "/op") {
            if (done.size() == 1) {
                addCandidates({"thermal", "infinite"});
            } else if (lowerCopy(done[1]) == "thermal" && done.size() == 2) {
                addCandidates({"on", "off"});
            } else if (lowerCopy(done[1]) == "infinite" && done.size() == 2) {
                addCandidates({"ammo", "health"});
            } else if (lowerCopy(done[1]) == "infinite" && done.size() == 3) {
                addCandidates({"on", "off"});
            }
        } else if (root == "/vehicle") {
            if (done.size() == 1) {
                addCandidates({"spawn", "despawn"});
            } else if ((lowerCopy(done[1]) == "spawn" || lowerCopy(done[1]) == "despawn") &&
                       done.size() == 2) {
                addCandidates({"f_ic", "f_uc", "f_at", "sisu_gtp", "centauro_2", "vespa_150_tap"});
            }
        } else if (root == "/cash") {
            if (done.size() == 1) {
                addCandidates({"add", "set"});
            } else if (done.size() == 3) {
                addCandidates({"player"});
            }
        }
    }

    std::vector<std::string> matches;
    for (const std::string& candidate : candidates) {
        if (startsWithNoCase(candidate, prefix)) matches.push_back(candidate);
    }
    std::sort(matches.begin(), matches.end());
    matches.erase(std::unique(matches.begin(), matches.end()), matches.end());

    if (matches.empty()) {
        addConsoleLine("No autocomplete matches for '" + prefix + "'.");
        return false;
    }
    if (matches.size() == 1) {
        consoleInput_ = before + matches.front() + " ";
        return true;
    }
    const std::string common = longestCommonPrefix(matches);
    if (common.size() > prefix.size()) {
        consoleInput_ = before + common;
        return true;
    }
    std::string list = "Completions:";
    for (const std::string& match : matches) list += "  " + match;
    addConsoleLine(list);
    return true;
}

// ---------------------------------------------------------------------------
// Commands
// ---------------------------------------------------------------------------

void Game::submitConsoleInput() {
    const std::string raw = trimCopy(consoleInput_);
    consoleInput_.clear();
    if (raw.empty()) {
        closeConsole();
        return;
    }
    addConsoleLine("> " + raw);
    if (raw[0] == '/') {
        executeConsoleCommand(raw);
    } else {
        addConsoleLine("You: " + raw);
        addConsoleLine("Global chat is not available yet (commands start with /).");
    }
    closeConsole();
}

bool Game::executeConsoleCommand(const std::string& command) {
    const std::string trimmed = trimCopy(command);
    if (trimmed.empty() || trimmed[0] != '/') {
        addConsoleLine("ERROR: Commands must start with '/'.");
        return false;
    }
    if (networkClient && networkClient->isConnected()) {
        addConsoleLine("ERROR: Console commands are only available in single player.");
        return false;
    }
    const std::vector<std::string> tokens = splitWords(trimmed);
    if (tokens.empty()) return false;
    const std::string root = lowerCopy(tokens[0]);

    if (root == "/help") {
        addConsoleLine("Commands: /undead spawn <name> | /undead round <n>");
        addConsoleLine("/op thermal [on|off] | /op infinite ammo|health [on|off]");
        addConsoleLine("/vehicle spawn <f_ic|f_uc|f_at|sisu_gtp|centauro_2|vespa_150_tap> | /vehicle despawn [name]");
        addConsoleLine("/cash add <amount> [player] | /cash set <amount> [player]");
        return true;
    }

    if (root == "/vehicle") {
        if (!vehiclesAvailable()) {
            addConsoleLine("ERROR: Vehicles are only available in offline Free Play.");
            return false;
        }
        if (tokens.size() < 2) {
            addConsoleLine("Usage: /vehicle spawn <f_ic|f_uc|f_at|sisu_gtp|centauro_2|vespa_150_tap> | /vehicle despawn [name]");
            return false;
        }
        const std::string action = lowerCopy(tokens[1]);
        if (action == "spawn") {
            if (tokens.size() < 3) {
                addConsoleLine("Usage: /vehicle spawn <f_ic|f_uc|f_at|sisu_gtp|centauro_2|vespa_150_tap>");
                return false;
            }
            std::string name = lowerCopy(tokens[2]);
            int type = vehicles::typeFromId(name);
            if (type < 0) {
                if (name == "sisu") type = vehicles::SISU_GTP;
                else if (name == "centauro" || name == "centauro2" ||
                         name == "centaurio") type = vehicles::CENTAURO_2;
                else if (name == "f_series" || name == "f" || name == "fseries")
                    type = vehicles::F_IC;
                else if (name == "vespa" || name == "vespa150" ||
                         name == "vespa_150")
                    type = vehicles::VESPA_150_TAP;
            }
            if (type < 0) {
                addConsoleLine("Unknown vehicle. Use: f_ic, f_uc, f_at, sisu_gtp, centauro_2, vespa_150_tap");
                return false;
            }
            const float yaw = camera.Yaw;
            const float yr = glm::radians(yaw);
            const glm::vec3 pos = playerPos +
                glm::vec3(std::cos(yr) * 7.0f, 0.0f, std::sin(yr) * 7.0f);
            if (!spawnVehicle(static_cast<vehicles::Type>(type), pos, yaw)) {
                addConsoleLine("Could not spawn vehicle here (blocked or limit reached).");
                return false;
            }
            addConsoleLine(std::string("Spawned ") +
                           vehicles::spec(static_cast<vehicles::Type>(type)).id + ".");
            return true;
        }
        if (action == "despawn") {
            std::string name;
            if (tokens.size() >= 3) {
                name = lowerCopy(tokens[2]);
                int type = vehicles::typeFromId(name);
                if (type < 0) {
                    if (name == "sisu") type = vehicles::SISU_GTP;
                    else if (name == "centauro" || name == "centauro2" ||
                             name == "centaurio") type = vehicles::CENTAURO_2;
                    else if (name == "f_series" || name == "f" || name == "fseries")
                        type = vehicles::F_IC;
                    else if (name == "vespa" || name == "vespa150" ||
                             name == "vespa_150")
                        type = vehicles::VESPA_150_TAP;
                }
                if (type >= 0) name = vehicles::spec(static_cast<vehicles::Type>(type)).id;
            }
            const bool ok = despawnVehicleByName(name);
            addConsoleLine(ok ? "Despawned vehicle(s)." : "No matching vehicle found.");
            return ok;
        }
        addConsoleLine("Usage: /vehicle spawn <name> | /vehicle despawn [name]");
        return false;
    }

    if (root == "/undead") {
        if (tokens.size() < 2) {
            addConsoleLine("ERROR: Usage: /undead spawn <name> | /undead round <n>");
            return false;
        }
        const std::string sub = lowerCopy(tokens[1]);
        if (sub == "spawn") {
            if (tokens.size() < 3) {
                addConsoleLine("ERROR: Usage: /undead spawn <name>");
                return false;
            }
            std::string name;
            for (size_t i = 2; i < tokens.size(); ++i) {
                if (i > 2) name.push_back(' ');
                name += tokens[i];
            }
            const int kind = findUndeadKind(name);
            if (kind < 0) {
                addConsoleLine("ERROR: Unknown undead '" + name +
                               "'. Try: walker, runner, brute, boss, screamer...");
                return false;
            }
            if (!currentMap) {
                addConsoleLine("ERROR: No map loaded.");
                return false;
            }
            glm::vec3 forward = camera.Front;
            forward.y = 0.0f;
            if (glm::length(forward) < 0.001f) forward = glm::vec3(1.0f, 0.0f, 0.0f);
            forward = glm::normalize(forward);
            const glm::vec3 spawnPos = playerPos + forward * 4.0f;
            const int before = activeEnemies;
            spawnUndead(static_cast<undead::Kind>(kind), spawnPos);
            if (activeEnemies <= before) {
                addConsoleLine("ERROR: No free undead slot available.");
                return false;
            }
            addConsoleLine(std::string("Spawned ") +
                           undead::name(static_cast<undead::Kind>(kind)) + ".");
            return true;
        }
        if (sub == "round") {
            if (!isUndeadMode()) {
                addConsoleLine("ERROR: Undead rounds require Undead mode (spawn works anywhere).");
                return false;
            }
            if (tokens.size() < 3) {
                addConsoleLine("ERROR: Usage: /undead round <round number>");
                return false;
            }
            long long roundNumber = 0;
            if (!parseInteger(tokens[2], roundNumber) || roundNumber < 1) {
                addConsoleLine("ERROR: Invalid round number '" + tokens[2] + "'.");
                return false;
            }
            const int target = static_cast<int>(std::min<long long>(roundNumber, 9999));
            if (!currentMap) {
                addConsoleLine("ERROR: No map loaded.");
                return false;
            }
            for (int i = 0; i < MAX_ENEMIES; ++i) {
                enemies[i].active = false;
                enemies[i].alive = false;
                enemies[i].navPath.clear();
                enemies[i].navIndex = 0;
            }
            activeEnemies = 0;
            for (EnemyProjectile& p : enemyProjectiles) p = EnemyProjectile{};
            for (UndeadHazard& h : undeadHazards) h = UndeadHazard{};
            undeadWaveActive_ = false;
            undeadSpawnsRemaining_ = 0;
            for (int& count : undeadSpawnQueue_) count = 0;
            undeadWave_ = target - 1;
            undeadSpawnTimer_ = 0.0f;
            startUndeadWave();
            addConsoleLine("Starting Undead round " + std::to_string(target) + ".");
            return true;
        }
        addConsoleLine("ERROR: Unknown /undead subcommand '" + tokens[1] + "'.");
        return false;
    }

    if (root == "/op") {
        if (tokens.size() < 2) {
            addConsoleLine("ERROR: Usage: /op thermal [on|off] | /op infinite ammo|health [on|off]");
            return false;
        }
        const std::string sub = lowerCopy(tokens[1]);
        if (sub == "thermal") {
            if (tokens.size() > 3) {
                addConsoleLine("ERROR: Usage: /op thermal [on|off]");
                return false;
            }
            bool enable = !opThermal_;
            if (tokens.size() == 3 && !parseOnOff(tokens[2], enable)) {
                addConsoleLine("ERROR: Usage: /op thermal [on|off]");
                return false;
            }
            opThermal_ = enable;
            addConsoleLine(std::string("Thermal reveal overlay ") +
                           (opThermal_ ? "ON." : "OFF."));
            return true;
        }
        if (sub == "infinite") {
            if (tokens.size() < 3) {
                addConsoleLine("ERROR: Usage: /op infinite ammo|health [on|off]");
                return false;
            }
            const std::string what = lowerCopy(tokens[2]);
            if (what != "ammo" && what != "health") {
                addConsoleLine("ERROR: Unknown /op infinite option '" + tokens[2] + "'.");
                return false;
            }
            if (tokens.size() > 4) {
                addConsoleLine("ERROR: Usage: /op infinite ammo|health [on|off]");
                return false;
            }
            bool enable = what == "ammo" ? !opInfiniteAmmo_ : !opInfiniteHealth_;
            if (tokens.size() == 4 && !parseOnOff(tokens[3], enable)) {
                addConsoleLine("ERROR: Usage: /op infinite ammo|health [on|off]");
                return false;
            }
            if (what == "ammo") {
                opInfiniteAmmo_ = enable;
                refreshWeaponInfiniteAmmo();
                addConsoleLine(std::string("Infinite ammo ") +
                               (opInfiniteAmmo_ ? "ON." : "OFF."));
            } else {
                opInfiniteHealth_ = enable;
                if (opInfiniteHealth_) playerHealth = playerMaxHealth;
                addConsoleLine(std::string("Infinite health ") +
                               (opInfiniteHealth_ ? "ON." : "OFF."));
            }
            return true;
        }
        addConsoleLine("ERROR: Unknown /op option '" + tokens[1] + "'.");
        return false;
    }

    if (root == "/cash") {
        if (tokens.size() < 3) {
            addConsoleLine("ERROR: Usage: /cash add|set <amount> [player]");
            return false;
        }
        const std::string sub = lowerCopy(tokens[1]);
        if (sub != "add" && sub != "set") {
            addConsoleLine("ERROR: Unknown /cash subcommand '" + tokens[1] + "'.");
            return false;
        }
        if (tokens.size() > 4) {
            addConsoleLine("ERROR: Usage: /cash add|set <amount> [player]");
            return false;
        }
        long long amount = 0;
        if (!parseInteger(tokens[2], amount)) {
            addConsoleLine("ERROR: Invalid amount '" + tokens[2] + "'.");
            return false;
        }
        if (tokens.size() == 4) {
            const std::string target = lowerCopy(tokens[3]);
            if (target != "player" && target != "self" && target != "me" &&
                target != "local" && target != "you") {
                addConsoleLine("ERROR: Player not found: " + tokens[3]);
                return false;
            }
        }
        if (sub == "add") {
            const long long next = std::clamp<long long>(
                static_cast<long long>(money_) + amount, 0, economy::kMaxMoney);
            money_ = static_cast<int>(next);
            addConsoleLine("Cash added: " +
                           std::string(amount >= 0 ? "+" : "") +
                           std::to_string(amount) + " (now $" +
                           std::to_string(money_) + ").");
        } else {
            money_ = static_cast<int>(std::clamp<long long>(
                amount, 0, economy::kMaxMoney));
            addConsoleLine("Cash set to $" + std::to_string(money_) + ".");
        }
        return true;
    }

    addConsoleLine("ERROR: Unknown command '" + tokens[0] + "'. Type /help.");
    return false;
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------

void Game::renderConsoleOverlay() {
    if (!window) return;
    if (!consoleOpen_ && consoleMessageTimer_ <= 0.0f) return;

    UIHelpers::setProjection(renderer, window);
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);
    const float margin = 16.0f;
    const float panelW = b.width() - margin * 2.0f;
    const float lineH = 17.0f;
    const size_t maxLines = consoleOpen_ ? 9 : 5;
    const size_t available = consoleLines_.size();
    const size_t shown = std::min(maxLines, available);
    const float headerH = consoleOpen_ ? 26.0f : 8.0f;
    const float inputH = consoleOpen_ ? 30.0f : 0.0f;
    const float panelH = headerH + static_cast<float>(shown) * lineH +
                         inputH + 12.0f;
    const float panelX = b.left + margin;
    const float panelY = b.bottom - panelH - margin;

    auto panel = [&](float cx, float cy, float w, float h, const glm::vec3& color) {
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(cx, cy, 0.0f));
        m = glm::scale(m, glm::vec3(w, h, 1.0f));
        renderer.drawColoredQuad(m, color);
    };

    panel(panelX + panelW * 0.5f, panelY + panelH * 0.5f,
          panelW, panelH, glm::vec3(0.020f, 0.025f, 0.035f));
    panel(panelX + panelW * 0.5f, panelY + 1.0f, panelW, 2.0f,
          consoleOpen_ ? glm::vec3(1.0f, 0.82f, 0.30f)
                       : glm::vec3(0.20f, 0.24f, 0.30f));

    float y = panelY + 7.0f;
    if (consoleOpen_) {
        renderer.drawTextColored("CONSOLE / CHAT", panelX + 12.0f, y,
                                 0.32f, glm::vec3(1.0f, 0.82f, 0.30f));
        const std::string hint = "ENTER run   TAB complete   ESC close   /help";
        const float hintW = renderer.getTextWidth(hint, 0.22f);
        renderer.drawTextColored(hint, panelX + panelW - 12.0f - hintW, y + 2.0f,
                                 0.22f, glm::vec3(0.58f, 0.63f, 0.70f));
        y += headerH;
    } else {
        y += 4.0f;
    }

    auto drawLine = [&](const std::string& text, float x, float lineY,
                        float maxWidth, float scale, const glm::vec3& color) {
        const float width = renderer.getTextWidth(text, scale);
        if (width > maxWidth && width > 0.0f) scale *= maxWidth / width;
        renderer.drawTextColored(text, x, lineY, scale, color);
    };

    const size_t start = available - shown;
    for (size_t i = start; i < available; ++i) {
        const std::string& line = consoleLines_[i];
        glm::vec3 color(0.86f, 0.89f, 0.93f);
        if (line.rfind("ERROR", 0) == 0) color = glm::vec3(0.96f, 0.34f, 0.30f);
        else if (line.rfind("> ", 0) == 0) color = glm::vec3(1.0f, 0.82f, 0.30f);
        else if (line.rfind("Completions", 0) == 0) color = glm::vec3(0.45f, 0.88f, 0.95f);
        drawLine(line, panelX + 12.0f, y, panelW - 24.0f, 0.25f, color);
        y += lineH;
    }

    if (consoleOpen_) {
        y += 5.0f;
        panel(panelX + 6.0f + (panelW - 12.0f) * 0.5f, y + inputH * 0.5f - 4.0f,
              panelW - 12.0f, inputH - 4.0f, glm::vec3(0.070f, 0.085f, 0.110f));
        const bool blink = std::fmod(static_cast<float>(glfwGetTime()), 1.0f) < 0.55f;
        const std::string inputLine = "> " + consoleInput_ + (blink ? "_" : " ");
        drawLine(inputLine, panelX + 16.0f, y, panelW - 32.0f, 0.30f,
                 glm::vec3(0.92f, 0.96f, 1.0f));
    }
}
