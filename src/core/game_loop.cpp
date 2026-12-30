#define GLFW_INCLUDE_NONE
#include "game.hpp"
#include "brand.hpp"
#include "discord_presence.hpp"
#include "../ui/ui_helpers.hpp"
#include <iostream>
#include <chrono>
#include <thread>
#include <glm/gtc/matrix_transform.hpp>

void Game::update(float deltaTime) {
    if (consoleMessageTimer_ > 0.0f) {
        consoleMessageTimer_ = std::max(0.0f, consoleMessageTimer_ - deltaTime);
    }
    if (vehicleToastTimer_ > 0.0f) {
        vehicleToastTimer_ = std::max(0.0f, vehicleToastTimer_ - deltaTime);
    }

    // Discord Rich Presence: dispatch callbacks and publish the current
    // menu / match / editor state. No-op while Discord is closed.
    discord_presence::poll();
    updateDiscordPresence();

    // Swap in a background-loaded map as soon as it is ready (main thread).
    pollMapLoad();
    // Load/show the selected map's cover camera behind the map list.
    updateMapPreview();

    // Match-start class board: once per map in role-enabled team modes. The
    // round-based modes additionally reopen it before every later round.
    if (roleSelectionEnabled() && gameInProgress_ && !roleSelectShownForMatch_ &&
        gameState == PLAYING && currentMap) {
        roleSelectShownForMatch_ = true;
        openClassSelect();
    }

    // Live settings: pick up edits to assets/settings.cfg without a restart.
    pollSettingsFile();
    refreshFrameGenStatus();

    // Network session: runs in every state, so the handshake completes while
    // the connect screen is open (the status there must turn CONNECTED) and a
    // dropped server is noticed from the menus too.
    updateNetwork();

    // Audio first: the listener follows the camera from last frame, then the
    // gameplay below may start sounds that are mixed this frame.
    updateAudio(deltaTime);

    // Sniper scope: the held SCOPE binding zooms while the sniper is held. Runs in
    // every state so the FOV also returns to normal after death or a menu.
    updateScope(deltaTime);
    updateSniperBolt(deltaTime);

    // Spawn protection counts down in real time, including while a menu is
    // open (by the time the player is back in the round it has usually run
    // out, exactly like on the server).
    if (spawnProtectionTimer_ > 0.0f) {
        spawnProtectionTimer_ -= deltaTime;
        if (spawnProtectionTimer_ < 0.0f) spawnProtectionTimer_ = 0.0f;
    }

    // Recover weapon control / suppression between frames.
    updateWeaponControl(deltaTime);

    // Pre-round class selection: its countdown owns the freeze clock.
    if (gameState == CLASS_SELECT) updateClassSelect(deltaTime);

    // Round age + buy window. The economic mode freezes movement for the
    // configured time; after that the menu stays available for the grace
    // period unless the player moves (see processGameInput). The clock is
    // held while the class-selection overlay is open. Free-play bomb rounds
    // still need the elapsed age for the between-rounds role switch, even
    // though they do not run the economy (online rounds get it from packets).
    const bool offlineBomb = bombDefusalMode &&
        !(networkClient && networkClient->isConnected());
    if (roundActive && gameState != CLASS_SELECT &&
        (isEconomyMode() || offlineBomb)) {
        roundAge_ += deltaTime;
        buyTimeLeft_ = std::max(0.0f, freezeTime_ + economy::kBuyGraceSeconds - roundAge_);
        if (isEconomyMode() && gameState == BUY_MENU && buyTimeLeft_ <= 0.0f) {
            closeBuyMenu();
        }
    }

    // Offline bomb-defusal round clock keeps running while the buy menu is
    // open (the online server owns it and the HUD follows BombState packets).
    if (gameState == BUY_MENU && bombDefusalMode && roundActive &&
        !(networkClient && networkClient->isConnected()) && !bomb.planted) {
        roundTime += deltaTime;
        roundTimeLeft = std::max(0.0f, roundTimeLeft - deltaTime);
        if (roundTimeLeft <= 0.0f) {
            endRound(1 - attackingTeam, ROUND_END_TIME_EXPIRED);
        }
    }

    if (gameState == PLAYING) {
        // Deathmatch and team deathmatch have no round cycle; the HUD shows
        // elapsed match time. Bomb defusal advances its own clock in updateBomb().
        if (currentGameMode != BOMB_DEFUSAL) roundTime += deltaTime;

        const bool spectating = spectatorMode && isDead;
        // Round-end screen: the body is frozen (no movement, jump or shot).
        const bool roundIntermission =
            matchOver_ || (roundEndTimer > 0.0f && currentGameMode == BOMB_DEFUSAL);

        if (spectating) {
            // Dead players fly freely (map-editor style) instead of running
            // gravity/collision on a body that is no longer in the round.
            updateSpectator(deltaTime);
        } else {
            if (roundIntermission) {
                // CS-style round end: no shooting / planting, but the body
                // keeps walking around until the next round starts.
                isPlanting = false;
                isDefusing = false;
                plantProgress = 0.0f;
                defuseProgress = 0.0f;
            }
            // Free-play vehicle seats replace the on-foot body physics while
            // the player is inside; otherwise run the normal player update.
            if (activeVehicle_ >= 0 && vehiclesAvailable()) {
                updatePlayerVehicle(deltaTime);
            } else if (activeDeployedRifle_ >= 0 && vehiclesAvailable()) {
                updateDeployedRifle(deltaTime);
            } else {
                // Update player physics (always run, client controls own movement in multiplayer)
                updatePlayerPhysics(deltaTime);

                // Footsteps / landing (needs the velocity physics just produced)
                updateFootsteps(deltaTime);
            }
            updateVehicleModules(deltaTime);
        }

        // Update weapon cooldowns
        if (currentWeaponInstance) {
            currentWeaponInstance->updateCooldown(deltaTime);
        }
        // A shield-carried sidearm keeps ticking while the shield is equipped.
        if (shieldProtectionActive() && (currentWeapon == SHIELD ||
            currentWeapon == PISTOL || currentWeapon == PRO_PISTOL)) {
            if (Weapon* side = shieldSidearm()) side->updateCooldown(deltaTime);
        }
        if (shieldFlashCooldown_ > 0.0f)
            shieldFlashCooldown_ = std::max(0.0f, shieldFlashCooldown_ - deltaTime);
        if (shieldFlashAnim_ > 0.0f)
            shieldFlashAnim_ = std::max(0.0f, shieldFlashAnim_ - deltaTime * 3.0f);
        if (shieldBlockFlash_ > 0.0f)
            shieldBlockFlash_ = std::max(0.0f, shieldBlockFlash_ - deltaTime * 4.0f);
        // Gatling barrels spin while the trigger is held OR the player holds
        // the scope/right-mouse binding to pre-spin the barrels so shots come
        // out faster (a "spin-up before firing" feel). They wind down after.
        if (gatlingGun) {
            const bool triggerHeld = currentWeapon == GATLING_GUN &&
                                     (bindingDown(gameSettings_.bindShoot) ||
                                      bindingDown(gameSettings_.bindScope)) &&
                                     !roundIntermission && !isDead &&
                                     !(isEconomyMode() && canOpenBuyMenu());
            gatlingGun->updateSpin(deltaTime, triggerHeld);
            // Accumulate the visible barrel rotation: faster the more spun up,
            // and always winding back down to rest when not firing.
            if (gatlingGun->getSpin() > 0.0f) {
                gatlingSpinAngle_ += deltaTime * (2.0f + 30.0f * gatlingGun->getSpin());
                while (gatlingSpinAngle_ > 6.2831853f) gatlingSpinAngle_ -= 6.2831853f;
            }
        } else {
            gatlingSpinAngle_ = 0.0f;
        }

        // Single-player bot AI runs before projectiles so a shot fired this
        // frame can already collide with the body's new position. Bots hold
        // their spawns during the round-start freeze too.
        if (localBots_ && !matchOver_ && !isRoundFrozen()) updateLocalBots(deltaTime);

        // Update projectiles
        updateProjectiles(deltaTime);

        // Burning fuel pools on floors: age out and burn bodies standing in them.
        updateFirePatches(deltaTime);

        // Smoke clouds: age out, drift after blast pushes, close bullet holes.
        updateSmokeClouds(deltaTime);
        // Gas grenade clouds: age out and tick poison damage.
        updateGasClouds(deltaTime);

        // Incendiary burns and tracer reveal markers.
        updateBurns(deltaTime);
        updateTracerReveals(deltaTime);

        // Placed anti-personnel mines: arm delay + proximity trigger.
        updatePlacedMines(deltaTime);

        // Class abilities: timers, deployables, buildable walls.
        updateRoleAbilities(deltaTime);

        // Dropped weapons / ammo boxes: age them out and let them rest.
        updateDroppedWeapons(deltaTime);
        updateDroppedAmmo(deltaTime);

        // Optional rigid-body sandbox (F8). It runs after the player so the
        // static map colliders and the prop scene see the same frame time.
        if (physicsPropsEnabled_) updatePhysicsProps(deltaTime);

        // Update enemies
        updateEnemies(deltaTime);

        // Update bullet holes (decay lifetime)
        for (int i = 0; i < bulletHoleCount; i++) {
            if (bulletHoles[i].lifetime > 0.0f) {
                bulletHoles[i].lifetime -= deltaTime;
            }
        }

        // Update shooting cooldowns
        if (shootCooldown > 0.0f)    shootCooldown    -= deltaTime;
        if (pistolCooldown > 0.0f)   pistolCooldown   -= deltaTime;
        if (shotgunCooldown > 0.0f)  shotgunCooldown  -= deltaTime;
        if (grenadeCooldown > 0.0f)  grenadeCooldown  -= deltaTime;
        if (flashbangCooldown > 0.0f) flashbangCooldown -= deltaTime;

        // Update flashbang effect
        updateFlashbangEffect(deltaTime);

        // Weapon bob / sway / recoil animation (kept running between rounds so
        // the gun settles instead of freezing mid-kick).
        updateWeaponViewmodel(deltaTime);

        // Update damage effect
        if (damageEffectTime > 0.0f) {
            damageEffectTime -= deltaTime;
        }

        // Update bomb in bomb defusal mode (the winner is already decided
        // while the round-end screen is showing).
        if (!roundIntermission) updateBomb(deltaTime);

    } else if (gameState == DEAD) {
        // Update spectator camera in dead state
        if (spectatorMode) {
            updateSpectator(deltaTime);
        }
    }

    // Tell the server every frame whether we are alive or dead/spectating.
    // This runs in DEAD too, so a lost damage packet cannot leave a client
    // dead locally while the server still believes it is alive (or the other
    // way round): the next input corrects it. A menu over a running match also
    // reports itself (inMenu): the server keeps the player in the match but
    // holds any respawn until the player is back in the round. A plain menu
    // (no match in progress) is still not sent as a dead player.
    const bool matchMenu = isInMatchMenu();
    if (networkClient && networkClient->isConnected() &&
        (gameState == PLAYING || gameState == DEAD || matchMenu)) {
        const bool alive = !matchMenu && (gameState == PLAYING) && !isDead && !spectatorMode;
        const bool roundFrozen =
            matchOver_ || (roundEndTimer > 0.0f && currentGameMode == BOMB_DEFUSAL);
        const bool interacting = isPlanting || isDefusing;
        const bool controlsOpen = !consoleOpen_;
        float moveX = 0.0f, moveZ = 0.0f;
        if (alive && controlsOpen && !interacting && !isRoundFrozen()) {
            if (keyDown(keyBindings.forward)) {
                moveX += cos(glm::radians(camera.Yaw));
                moveZ += sin(glm::radians(camera.Yaw));
            }
            if (keyDown(keyBindings.backward)) {
                moveX -= cos(glm::radians(camera.Yaw));
                moveZ -= sin(glm::radians(camera.Yaw));
            }
            if (keyDown(keyBindings.left)) {
                moveX += cos(glm::radians(camera.Yaw - 90.0f));
                moveZ += sin(glm::radians(camera.Yaw - 90.0f));
            }
            if (keyDown(keyBindings.right)) {
                moveX += cos(glm::radians(camera.Yaw + 90.0f));
                moveZ += sin(glm::radians(camera.Yaw + 90.0f));
            }
        }

        const bool jump  = alive && controlsOpen && !interacting && !isRoundFrozen() &&
                           keyDown(keyBindings.jump);
        const bool buyPhaseBlocksShooting = isEconomyMode() && canOpenBuyMenu();
        const bool shoot = alive && controlsOpen && !roundFrozen && !isRoundFrozen() &&
                           !interacting && !buyPhaseBlocksShooting &&
                           bindingDown(gameSettings_.bindShoot);

        // Send eye-level position for projectile spawning (playerPos + eye height)
        const glm::vec3 eyePos = playerPos + glm::vec3(0.0f, currentEyeHeight(), 0.0f);
        const float bodyYaw = pilotingDrone() ? preDroneYaw_ : camera.Yaw;
        networkClient->sendPlayerInput(moveX, moveZ, bodyYaw, camera.Pitch, jump, shoot,
                                       static_cast<uint8_t>(currentWeapon),
                                       eyePos.x, eyePos.y, eyePos.z,
                                       alive,
                                       static_cast<uint8_t>(currentGameMode),
                                       static_cast<uint8_t>(matchFormat_),
                                       static_cast<uint8_t>(stance_),
                                       matchMenu, pilotingDrone());
    }

    // Vehicle snapshots (and a final unoccupied snapshot after leaving) keep
    // every client's copy of the map vehicles in sync in multiplayer.
    if (networkClient && networkClient->isConnected() && currentMap &&
        !mapLoader_.isLoading()) {
        sendLocalNetworkVehicleState();
    }

    // Update round end timer (delay before next round)
    updateRoundEndTimer(deltaTime);

    // Update explosions (always run)
    updateExplosions(deltaTime);

    // Remote-body bookkeeping: networked players or offline bots, whichever
    // currently owns the remote-player slots.
    if (isConnectedToServer() || localBots_) {
        updateRemotePlayerDeath(deltaTime);
        updateRemoteAnimations(deltaTime);
    }
}

void Game::frameWait() {
    // When vsync is on, presenting already paces the frame; adding our own
    // wait on top would only add latency. Otherwise sleep instead of spinning
    // so other threads (network, loaders) keep getting CPU time.
    if (maxFps <= 0 || vsyncEnabled) return;
    const double targetTime = glfwGetTime() + 1.0 / static_cast<double>(maxFps);
    double remaining = targetTime - glfwGetTime();
    while (remaining > 0.0) {
        if (remaining > 0.002) {
            // Leave ~2 ms for the busy check; sleeping precisely avoids burning a core.
            auto sleepMs = std::chrono::milliseconds(static_cast<long long>((remaining - 0.002) * 1000.0));
            if (sleepMs.count() > 0) std::this_thread::sleep_for(sleepMs);
        }
        remaining = targetTime - glfwGetTime();
    }
}

void Game::beginFrame() {
    renderer.beginSimulation();
}

void Game::endFrame(float deltaTime) {
    fpsFrameCount++;
    fpsTimer += deltaTime;
    if (fpsTimer >= 1.0f) {
        fpsDisplayValue = fpsFrameCount;
        fpsFrameCount = 0;
        fpsTimer -= 1.0f;
    }
}

void Game::render() {
    // Fullscreen rendering: no borders/letterboxing.
    int fbW = 800, fbH = 600;
    glfwGetFramebufferSize(window, &fbW, &fbH);
    if (fbW <= 0) fbW = 800;
    if (fbH <= 0) fbH = 600;
    renderer.setViewport(0, 0, fbW, fbH);

    // Switch the static map to its grayscale texture layers while the thermal
    // scope is active. Rebuilding only happens on the transition.
    const bool thermalActive =
        gameState == PLAYING && sniperScoped_ && currentWeapon == SNIPER &&
        currentWeaponInstance &&
        currentWeaponInstance->hasUpgrade(weapon_defs::UPG_THERMAL_SCOPE);
    if (thermalActive != thermalWorldActive_) {
        thermalWorldActive_ = thermalActive;
        renderer.setThermalWorld(thermalActive);
        if (currentMap) renderer.buildWorld(currentMap);
    }

    renderer.beginFrame();

    if (gameState == PLAYING || gameState == BUY_MENU ||
        gameState == CLASS_SELECT) {
        // The far plane follows the loaded map: the large maps are wider than
        // the old fixed 100 units, and the opposite corner must stay visible
        // instead of being clipped away.
        float farPlane = 100.0f;
        if (currentMap) {
            farPlane = std::max(farPlane, glm::length(currentMap->getDimensions()) * 1.5f);
        }
        glm::mat4 view       = camera.GetViewMatrix();
        glm::mat4 projection = glm::perspective(glm::radians(camera.Zoom),
                                                (float)fbW / (float)fbH, 0.1f, farPlane);
        renderer.setCamera(view, projection);
        if (currentMap) renderMapProps(currentMap);
        renderVehicles();
        renderDeployedRifles();

        // Map geometry is persistent in the WORLD_OPAQUE batch and is drawn
        // once by endFrame(). Do not draw the map here as well: the frame is
        // still open, so a second draw (with another camera position) showed
        // the world twice ("two worlds" / doubled seams).
        // Bomb sites, enemies, projectiles are queued right below; the draw
        // itself happens once in endFrame().

        // Render bomb sites and bomb
        renderBombSites();

        // Render enemies
        renderEnemies();
        renderUndeadEffects();

        // Render explosions
        renderExplosions();

        // Smoke screens (submitted after the opaque effects so their blended
        // puffs layer on top of them).
        renderSmokeClouds();
        renderGasClouds();

        // Burning ground patches and the continuous fuel jet (alpha-blended
        // flame volumes; the opaque projectile loop skips type 9).
        renderFirePatches();
        renderFlameProjectiles();

        // Render bullet holes
        renderBulletHoles();

        // Optional rigid-body props (F8 sandbox)
        if (physicsPropsEnabled_) renderPhysicsProps();

        // Render projectiles (visible debug cubes)
        for (int i = 0; i < MAX_PROJECTILES; i++) {
            if (projectiles[i].active) {
                if (projectiles[i].type == 9) continue;   // drawn as blended flame
                glm::mat4 model = glm::mat4(1.0f);
                model = glm::translate(model, projectiles[i].position);

                if (projectiles[i].type == 1) {
                    // Grenade: tint by shell payload and blink as a timed fuse
                    // burns down so the player can read what is incoming.
                    model = glm::scale(model, glm::vec3(0.2f, 0.2f, 0.2f));
                    glm::vec3 color(0.0f, 1.0f, 0.0f);
                    const float pulse = 0.5f + 0.5f * std::sin(
                        projectiles[i].fuseTimer * 18.0f);
                    switch (projectiles[i].ammoType) {
                        case ammo::GL_EMP:
                            color = glm::mix(glm::vec3(0.20f, 0.45f, 1.0f),
                                             glm::vec3(0.75f, 0.92f, 1.0f), pulse);
                            break;
                        case ammo::GL_SMOKE:
                            color = glm::vec3(0.60f, 0.63f, 0.68f);
                            break;
                        case ammo::GL_GAS:
                            color = glm::mix(glm::vec3(0.20f, 0.72f, 0.16f),
                                             glm::vec3(0.62f, 0.95f, 0.30f), pulse);
                            break;
                        case ammo::GL_IMPACT:
                            color = glm::vec3(1.0f, 0.36f, 0.10f);
                            break;
                        case ammo::GL_STANDARD:
                            color = projectiles[i].timeFused
                                ? glm::mix(glm::vec3(0.95f, 0.55f, 0.10f),
                                           glm::vec3(1.0f, 0.92f, 0.35f), pulse)
                                : glm::vec3(0.20f, 0.95f, 0.30f);
                            break;
                        default:
                            if (projectiles[i].timeFused) {
                                color = glm::mix(glm::vec3(1.0f, 0.55f, 0.10f),
                                                 glm::vec3(1.0f, 0.92f, 0.35f), pulse);
                            }
                            break;
                    }
                    renderer.drawCube(model, color);
                } else if (projectiles[i].type == 2) {
                    // Flashbang
                    model = glm::scale(model, glm::vec3(0.15f, 0.15f, 0.15f));
                    renderer.drawCube(model, glm::vec3(1.0f, 1.0f, 1.0f)); // White for flashbangs
                } else if (projectiles[i].type == 3) {
                    // Shotgun pellet
                    model = glm::scale(model, glm::vec3(0.08f, 0.08f, 0.08f));
                    renderer.drawCube(model, glm::vec3(1.0f, 0.5f, 0.0f));
                } else if (projectiles[i].type == 4) {
                    // Sniper round
                    model = glm::scale(model, glm::vec3(0.07f, 0.07f, 0.07f));
                    renderer.drawCube(model, glm::vec3(0.55f, 0.80f, 1.0f));
                } else if (projectiles[i].type == 5) {
                    // RPG rocket: a small warm/orange projectile.
                    model = glm::scale(model, glm::vec3(0.11f, 0.11f, 0.18f));
                    renderer.drawCube(model, glm::vec3(1.0f, 0.45f, 0.12f));
                } else if (projectiles[i].type == 7) {
                    // Placed AP mine: a low, dark disc on the ground.
                    model = glm::scale(model, glm::vec3(0.18f, 0.05f, 0.18f));
                    renderer.drawCube(model, glm::vec3(0.12f, 0.18f, 0.10f));
                } else if (projectiles[i].type == 8) {
                    // Smoke canister: a small grey cylinder-ish tin.
                    model = glm::scale(model, glm::vec3(0.16f, 0.16f, 0.22f));
                    renderer.drawCube(model, glm::vec3(0.55f, 0.56f, 0.58f));
                } else {
                    // Pistol bullet: a compact round, not a streaking beam.
                    model = glm::scale(model, glm::vec3(0.1f, 0.1f, 0.1f));
                    renderer.drawCube(model, glm::vec3(1.0f, 1.0f, 0.0f));
                }
            }
        }

        // Tracer reveals (bright columns where tracer rounds were fired).
        renderTracerReveals();

        // Placed AP mines lying on the ground.
        renderPlacedMines();

        // Class gadgets (airstrike markers, stations, sensors, drones, decoys)
        // and the Grenadier's grenade arc.
        renderRoleGadgets();

        // The local player's body stays in the world while piloting an FPV
        // drone, holding the handheld remote (so the drone camera can look
        // back and see the pilot).
        renderLocalPilotBody();

        // Dropped weapons / ammo boxes lying on the ground.
        renderDroppedWeapons();
        renderDroppedAmmo();

        // Undead cargo crates / parachutes / plane fly-by.
        renderSupplyDrops();

        // Render remote players (multiplayer) or single-player bots. While the
        // buy menu is open this keeps teammates visible behind the overlay, so
        // players can coordinate their purchases.
        if (multiplayerMode || localBots_) {
            renderRemotePlayers();
        }

        if (gameState == BUY_MENU) {
            // Buy screen: the 3D world was already queued above, so the menu
            // is drawn as a translucent overlay on top of the live scene.
            UIHelpers::setProjection(renderer, window);
            renderBuyMenu();
            if (showFps) {
                char fpsBuf[32];
                snprintf(fpsBuf, sizeof(fpsBuf), "FPS: %d", fpsDisplayValue);
                renderer.drawText(fpsBuf, 4.0f, 8.0f, 0.46f);
            }
        } else if (gameState == CLASS_SELECT) {
            // Pre-round class board, drawn over the live world so teammates
            // can be seen taking their positions.
            UIHelpers::setProjection(renderer, window);
            renderClassSelect();
            if (showFps) {
                char fpsBuf[32];
                snprintf(fpsBuf, sizeof(fpsBuf), "FPS: %d", fpsDisplayValue);
                renderer.drawText(fpsBuf, 4.0f, 8.0f, 0.46f);
            }
        } else {
            const bool thermalScope =
                sniperScoped_ && currentWeapon == SNIPER &&
                currentWeaponInstance &&
                currentWeaponInstance->hasUpgrade(weapon_defs::UPG_THERMAL_SCOPE);

            // First-person weapon (its own pass, after the world). The viewmodel
            // is hidden while looking through the scope. In thermal mode that
            // pass is reused for the white X-ray enemy silhouettes.
            if (!spectatorMode && !isDead && !sniperScoped_ &&
                activeVehicle_ < 0 && activeDeployedRifle_ < 0 &&
                !pilotingDrone() && !droneRemoteOpen_)
                renderWeaponViewmodel();
            if (thermalScope) renderThermalEnemies(view, projection);
            // Stationary-undead reveal blips (white thermal-style silhouettes
            // visible through all walls). Submitted before HUD so panels and
            // scope masks stay on top.
            renderUndeadReveals(view, projection);

            // Render crosshair, or the scope overlay while aiming the sniper
            // / scouting through the Sniper periscope.
            if (!spectatorMode) {
                if (sniperScoped_ || periscopeActive()) {
                    renderScopeOverlay();
                } else if (activeVehicle_ >= 0 && vehicleGunSightActive()) {
                    renderVehicleGunSight();
                } else if (activeVehicle_ < 0 || activeDeployedRifle_ >= 0 ||
                           vehicleCurrentSeatCanAim()) {
                    renderCrosshair();
                }
            }

            // Render damage effect
            renderDamageEffect();

            // Render flashbang effect
            renderFlashbangEffect();

            // Always-on gameplay HUD (health, weapon/ammo, round, K/D)
            renderGameHUD();

            // FPV drone camera overlay (battery, payload controls, health).
            renderDroneHud();

            // Handheld drone remote selector.
            if (droneRemoteOpen_) renderDroneRemote();

            // Free-play vehicle prompt / seat status.
            renderVehicleHUD();

            // Render bomb defusal HUD (team, bomb timer, progress)
            renderBombDefusalHUD();

            // A playtest is a temporary visit to the editor map: say how to leave.
            if (editorPlaytesting_) {
                UIHelpers::setProjection(renderer, window);
                const UIHelpers::UIBounds b = UIHelpers::getBounds(window);
                renderer.drawTextFit("PLAYTEST  -  F5 / ESC  RETURN TO EDITOR",
                                     b.left + 12.0f, b.bottom - 28.0f,
                                     b.width() - 24.0f, 0.34f);
            }

            // FPS counter (only when enabled)
            if (showFps) {
                char fpsBuf[32];
                snprintf(fpsBuf, sizeof(fpsBuf), "FPS: %d", fpsDisplayValue);
                renderer.drawText(fpsBuf, 4.0f, 8.0f, 0.46f);
            }

        }

    } else if (gameState == DEAD) {
        UIHelpers::setProjection(renderer, window);
        renderDeathScreen();
        if (showFps) {
            char fpsBuf[32];
            snprintf(fpsBuf, sizeof(fpsBuf), "FPS: %d", fpsDisplayValue);
            renderer.drawText(fpsBuf, 4.0f, 8.0f, 0.46f);
        }

    } else if (gameState == MENU || gameState == SETTINGS ||
               gameState == MAP_SELECTION || gameState == SERVER_CONNECT ||
               gameState == TEAM_SETUP) {
        // Map selection renders the selected map from its authored cover
        // camera behind the translucent menu panels.
        if (gameState == MAP_SELECTION && previewWorldInstalled_ && previewMap_) {
            Map* preview = previewMap_.get();
            glm::vec3 coverPos(0.0f);
            float coverYaw = -90.0f;
            float coverPitch = -22.0f;
            if (preview->hasCoverCamera()) {
                coverPos = preview->getCoverPosition();
                coverYaw = preview->getCoverYaw();
                coverPitch = preview->getCoverPitch();
            } else {
                const glm::vec3 dims = preview->getDimensions();
                const float span = std::max(dims.x, dims.z);
                coverPos = glm::vec3(0.0f,
                                     std::max(5.0f, dims.y * 0.6f + 4.0f),
                                     std::max(10.0f, span * 0.45f));
            }
            Camera coverCam(coverPos, glm::vec3(0.0f, 1.0f, 0.0f),
                            coverYaw, coverPitch);
            coverCam.Zoom = 55.0f;
            coverCam.updateCameraVectors();
            const float farPlane =
                std::max(100.0f, glm::length(preview->getDimensions()) * 1.5f);
            const glm::mat4 view = coverCam.GetViewMatrix();
            const glm::mat4 projection = glm::perspective(
                glm::radians(coverCam.Zoom), static_cast<float>(fbW) / static_cast<float>(fbH),
                0.05f, farPlane);
            renderer.setCamera(view, projection);
            renderMapProps(preview);
        } else if (currentMap) {
            renderMapProps(currentMap);
        }

        // All menu screens are drawn by the menu framework (ui/menu.hpp);
        // the view decides title, rows and footer.
        UIHelpers::setProjection(renderer, window);
        if (gameState == SERVER_CONNECT) {
            renderServerConnect();
        } else {
            menu();
        }
        if (showFps) {
            char fpsBuf[32];
            snprintf(fpsBuf, sizeof(fpsBuf), "FPS: %d", fpsDisplayValue);
            renderer.drawText(fpsBuf, 4.0f, 8.0f, 0.46f);
        }

    } else if (gameState == MAP_EDITOR) {
        renderEditor();
    }

    if (consoleOpen_ || consoleMessageTimer_ > 0.0f) {
        renderConsoleOverlay();
    }

    // Flush all queued geometry as a handful of instanced draw calls, then
    // present. This is the only swap/poll in the frame.
    renderer.endFrame();
    renderer.present();
    glfwPollEvents();
}

// ---------------------------------------------------------------------------
// Discord Rich Presence
// ---------------------------------------------------------------------------
void Game::updateDiscordPresence() {
    if (!discord_presence::isEnabled()) return;

    std::string mapName;
    if (!activeMapFile_.empty()) {
        mapName = formatMapDisplayName(activeMapFile_);
    } else if (currentMap && !currentMap->getMapName().empty()) {
        mapName = currentMap->getMapName();
    } else {
        mapName = "UNKNOWN";
    }

    std::string modeText = "Deathmatch";
    std::string modeKey = "deathmatch";
    switch (currentGameMode) {
        case TEAM_VS_TEAM:
            modeText = "Team Deathmatch";
            modeKey = "team";
            break;
        case BOMB_DEFUSAL:
            modeText = "Bomb Defusal";
            modeKey = "bomb";
            break;
        case UNDEAD:
            modeText = "Undead";
            modeKey = "undead";
            break;
        case DEATHMATCH:
        default:
            break;
    }

    std::string details;
    std::string state;
    std::string smallImage = "menu";
    std::string smallText = "Main Menu";

    switch (gameState) {
        case PLAYING:
            details = "Playing " + modeText;
            state = "Map: " + mapName;
            if (multiplayerMode && playerCount > 1) {
                state += " | " + std::to_string(playerCount) + " players";
            }
            smallImage = modeKey;
            smallText = modeText;
            break;
        case DEAD:
            details = "Eliminated - waiting to respawn";
            state = "Map: " + mapName;
            smallImage = modeKey;
            smallText = modeText;
            break;
        case MAP_EDITOR:
            details = "Building a map";
            state = "Editing: " + (editorMapName.empty() ? std::string("UNTITLED")
                                                         : editorMapName);
            smallImage = "editor";
            smallText = "Map Editor";
            break;
        case SERVER_CONNECT:
            details = "Looking for a server";
            state = "Multiplayer";
            smallImage = "menu";
            smallText = "Main Menu";
            break;
        case MENU:
        case SETTINGS:
        case MAP_SELECTION:
        default:
            details = "In the main menu";
            state = brand::kShortName;
            smallImage = "menu";
            smallText = "Main Menu";
            break;
    }

    discord_presence::setActivity(details, state, brand::kDiscordLargeImage,
                                  brand::kShortName, smallImage, smallText);
}

void Game::cleanup() {
    // currentMap is cleaned up in ~Game(); avoid double-delete here.
    discord_presence::shutdown();
    audio.shutdown();
}

bool Game::shouldClose() const {
    return glfwWindowShouldClose(window);
}