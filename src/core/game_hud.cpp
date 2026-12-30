#include "game.hpp"
#include "../ui/ui_helpers.hpp"
#include <glm/gtc/matrix_transform.hpp>
#include <cmath>
#include <iostream>
#include <GLFW/glfw3.h>

namespace {

/// Where the magazine sits in a weapon's local space and how big it grows with
/// the fitted magazine upgrade. All coordinates match the glTF box models, so
/// the overlay lines up with both the asset and the procedural fallback.
struct MagazineLook {
    glm::vec3 anchor;       ///< top of the magazine at the magwell
    glm::vec3 normalSize;
    glm::vec3 extendedSize;
    glm::vec3 drumSize;
    glm::vec3 rotation;     ///< degrees, pivoting around the anchor
};

bool weaponMagazineLook(int weaponId, MagazineLook& look) {
    switch (weaponId) {
        case 0: case 9:  // pistols: magazine inside the grip
            look = {{0.0f, -0.155f, 0.050f},
                    {0.062f, 0.070f, 0.068f},
                    {0.056f, 0.170f, 0.062f},
                    {0.140f, 0.115f, 0.130f},
                    {-12.0f, 0.0f, 0.0f}};
            return true;
        case 1:  // pump shotgun: tube magazine under the barrel
            look = {{0.0f, -0.005f, -0.020f},
                    {0.050f, 0.050f, 0.520f},
                    {0.050f, 0.050f, 0.640f},
                    {0.050f, 0.050f, 0.640f},
                    {0.0f, 0.0f, 0.0f}};
            return true;
        case 2:  // sniper: box magazine ahead of the trigger
            look = {{0.0f, -0.065f, -0.060f},
                    {0.052f, 0.100f, 0.080f},
                    {0.052f, 0.175f, 0.080f},
                    {0.125f, 0.120f, 0.110f},
                    {0.0f, 0.0f, 0.0f}};
            return true;
        case 11: // gatling: ammo box on top of the receiver, clear of the HUD
            look = {{0.0f, 0.150f, 0.020f},
                    {0.080f, 0.065f, 0.170f},
                    {0.080f, 0.085f, 0.200f},
                    {0.120f, 0.105f, 0.220f},
                    {0.0f, 0.0f, 0.0f}};
            return true;
        case 10: // RPG: no magazine, only the warhead colour band
        case 16: // grenade launcher: coloured shell band on the tube
            look = {{0.0f, 0.030f, -0.560f},
                    {0.0f, 0.0f, 0.0f},
                    {0.0f, 0.0f, 0.0f},
                    {0.0f, 0.0f, 0.0f},
                    {0.0f, 0.0f, 0.0f}};
            return true;
        default:
            return false;
    }
}


const char* undeadShortDescription(undead::Kind kind) {
    switch (kind) {
        case undead::WALKER:
            return "Standard shambler. Slow, steady and relentless.";
        case undead::RUNNER:
            return "Fast and fragile. Closes distance quickly.";
        case undead::BRUTE:
            return "Slow, tanky and hits hard in melee.";
        case undead::BOSS:
            return "Huge elite boss. Appears every fifth wave.";
        case undead::CRAWLER:
            return "Low crawler that leaps at you within grenade range.";
        case undead::SPITTER:
            return "Stops at mid-range and lobs acid.";
        case undead::BLOATER:
            return "Slow exploder. Bursts on contact or death.";
        case undead::STALKER:
            return "Fast flanker. Reveals briefly when sprinting or attacking.";
        case undead::SHIELDER:
            return "Shield blocks front shots; hit above/below it or break its window.";
        case undead::HOWLER:
            return "Screams to enrage nearby undead.";
        case undead::WRAITH:
            return "Resists bullets unless revealed or burning.";
        case undead::SCREAMER:
            return "Runs in and explodes after a short fuse.";
        case undead::JUGGERNAUT:
            return "Heavy mini-boss with massive health.";
        case undead::NECROMANCER:
            return "Raises fallen Walkers and Runners.";
        case undead::HOUND:
            return "Very fast pack hunter in groups.";
        case undead::GAS_GHOUL:
            return "Leaves poison gas on death and attacks.";
        case undead::BANSHEE:
            return "Ranged scream reveals nearby undead and disorients.";
        case undead::BEHEMOTH:
            return "Mid-tier boss with a charging attack.";
        case undead::THROWER:
            return "Grabs small undead and hurls them at you.";
        case undead::GHOST_LADY:
            return "Wave 10 boss. Crawls, cackles and lunges with both hands.";
        case undead::PHIL_THE_STICK:
            return "Round 5 boss; joins regular waves from round 10. PSX stick-insect lurker.";
        default:
            return "";
    }
}

/// Small blocky HUD portrait of an undead kind, built from flat quads so it
/// works on every render backend. Tint and proportions follow the enemy def,
/// with a few silhouette cues unique to each archetype.
void drawUndeadPortrait(Renderer& renderer, float cx, float cy,
                        undead::Kind kind) {
    const undead::Def& def = undead::def(kind);
    const glm::vec3 base = glm::clamp(
        glm::vec3(def.r, def.g, def.b) * 1.55f + glm::vec3(0.05f), 0.0f, 1.0f);
    const glm::vec3 dark(0.035f, 0.040f, 0.050f);
    const glm::vec3 steel(0.62f, 0.68f, 0.74f);
    const glm::vec3 accent(0.95f, 0.30f, 0.18f);

    auto q = [&](float x, float y, float w, float h, const glm::vec3& color) {
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(cx + x, cy + y, 0.0f));
        m = glm::scale(m, glm::vec3(w, h, 1.0f));
        renderer.drawColoredQuad(m, color);
    };

    // Portrait backdrop and feet shadow.
    q(0.0f, 0.0f, 46.0f, 50.0f, glm::vec3(0.025f, 0.032f, 0.042f));
    q(0.0f, 21.0f, 30.0f, 3.0f, glm::vec3(0.07f, 0.08f, 0.10f));

    const float s = glm::clamp(def.scale, 0.62f, 1.12f);
    const float totalH = 34.0f * s;
    const float top = -totalH * 0.5f - 1.0f;
    const float headH = totalH * 0.19f;
    const float torsoH = totalH * 0.34f;
    const float legH = totalH * 0.44f;
    const float w = 18.0f * s + 4.0f * (s - 0.62f) / 0.5f * 0.0f;
    const float headY = top + headH * 0.5f;
    const float torsoY = top + headH + torsoH * 0.5f;
    const float legY = top + headH + torsoH + legH * 0.5f;

    if (kind == undead::HOUND) {
        // Four-legged silhouette.
        q(-2.0f, torsoY - 4.0f, 26.0f * s, 9.0f * s, base);
        q(13.0f * s, torsoY - 7.0f, 9.0f * s, 8.0f * s, base);
        q(15.0f * s, torsoY - 8.0f, 3.0f, 3.0f, accent);
        for (int i = 0; i < 2; ++i) {
            q(-10.0f * s + static_cast<float>(i) * 18.0f * s,
              torsoY + 9.0f, 3.5f, 8.0f, base * 0.85f);
            q(-6.0f * s + static_cast<float>(i) * 18.0f * s,
              torsoY + 9.0f, 3.5f, 8.0f, base * 0.75f);
        }
        return;
    }

    if (kind == undead::WRAITH || kind == undead::BANSHEE ||
        kind == undead::GHOST_LADY) {
        // Pale spectral halo behind the body.
        const glm::vec3 halo = kind == undead::WRAITH
                                   ? glm::vec3(0.16f, 0.28f, 0.34f)
                                   : (kind == undead::GHOST_LADY
                                          ? glm::vec3(0.22f, 0.34f, 0.46f)
                                          : glm::vec3(0.27f, 0.24f, 0.36f));
        q(0.0f, torsoY - 2.0f, w * 1.35f, totalH * 0.85f, halo);
    }

    // Broad shoulders for the heavy archetypes.
    const bool heavy = kind == undead::BRUTE || kind == undead::JUGGERNAUT ||
                       kind == undead::BOSS || kind == undead::BEHEMOTH;
    if (heavy) {
        q(0.0f, torsoY - torsoH * 0.28f, w * 1.25f, torsoH * 0.38f, base * 0.85f);
    }

    // Torso, arms, legs and head.
    const glm::vec3 bodyColor =
        kind == undead::WRAITH ? base * 0.82f : base;
    const float torsoW = w * (kind == undead::BLOATER ? 0.95f : 0.72f);
    const float armW = w * (heavy ? 0.27f : 0.20f);
    q(-torsoW * 0.5f - armW * 0.48f, torsoY + torsoH * 0.05f,
      armW, torsoH * 0.78f, bodyColor * 0.86f);
    q(torsoW * 0.5f + armW * 0.48f, torsoY + torsoH * 0.05f,
      armW, torsoH * 0.78f, bodyColor * 0.86f);
    q(0.0f, torsoY, torsoW, torsoH, bodyColor);
    if (kind == undead::BLOATER) {
        q(0.0f, torsoY + torsoH * 0.18f, w * 0.90f, torsoH * 0.62f,
          base + glm::vec3(0.10f, 0.08f, 0.0f));
    }
    if (kind != undead::WRAITH && kind != undead::BANSHEE) {
        q(-w * 0.21f, legY, w * 0.25f, legH, bodyColor * 0.90f);
        q(w * 0.21f, legY, w * 0.25f, legH, bodyColor * 0.90f);
    } else {
        // Tattered lower strips instead of solid legs.
        for (int i = -1; i <= 1; ++i) {
            q(static_cast<float>(i) * w * 0.24f, legY - 1.0f,
              w * 0.16f, legH * 0.82f, bodyColor * 0.70f);
        }
    }
    q(0.0f, headY, w * 0.56f, headH, bodyColor * 1.06f);

    // Archetype accents.
    const float eyeY = headY - headH * 0.03f;
    const float eyeX = w * 0.13f;
    if (kind == undead::NECROMANCER) {
        q(0.0f, headY - 1.0f, w * 0.78f, headH * 1.05f,
          glm::vec3(0.20f, 0.14f, 0.34f));
        q(w * 0.72f, torsoY - 2.0f, 2.2f, totalH * 0.72f,
          glm::vec3(0.34f, 0.24f, 0.16f));
        q(w * 0.72f, torsoY - totalH * 0.38f, 5.0f, 5.0f,
          glm::vec3(0.55f, 0.85f, 0.55f));
        q(-eyeX, eyeY, 2.0f, 2.0f, glm::vec3(0.65f, 1.0f, 0.60f));
        q(eyeX, eyeY, 2.0f, 2.0f, glm::vec3(0.65f, 1.0f, 0.60f));
    } else if (kind == undead::SHIELDER) {
        // Shield plate held in front (right side of the portrait).
        q(torsoW * 0.72f, torsoY + 1.0f, w * 0.24f, torsoH * 1.10f, steel);
        q(torsoW * 0.72f, torsoY + 1.0f, w * 0.10f, torsoH * 0.65f,
          steel * 0.75f);
        q(-eyeX, eyeY, 2.2f, 2.2f, accent);
        q(eyeX, eyeY, 2.2f, 2.2f, accent);
    } else if (kind == undead::CRAWLER) {
        q(-w * 0.58f, torsoY + torsoH * 0.45f, w * 0.42f, 3.0f, bodyColor * 0.8f);
        q(w * 0.58f, torsoY + torsoH * 0.45f, w * 0.42f, 3.0f, bodyColor * 0.8f);
        q(-eyeX, eyeY, 2.0f, 2.0f, accent);
        q(eyeX, eyeY, 2.0f, 2.0f, accent);
    } else if (kind == undead::THROWER) {
        // Raised arms and a captured small body overhead.
        q(-w * 0.62f, torsoY - torsoH * 0.45f, armW * 0.8f,
          torsoH * 0.85f, bodyColor * 0.86f);
        q(w * 0.62f, torsoY - torsoH * 0.45f, armW * 0.8f,
          torsoH * 0.85f, bodyColor * 0.86f);
        q(0.0f, torsoY - totalH * 0.32f, 6.0f, 7.0f,
          glm::vec3(0.48f, 0.62f, 0.28f));
        q(-eyeX, eyeY, 2.0f, 2.0f, accent);
        q(eyeX, eyeY, 2.0f, 2.0f, accent);
    } else if (kind == undead::SCREAMER || kind == undead::GAS_GHOUL) {
        q(0.0f, torsoY, torsoW * 0.45f, torsoH * 0.45f,
          kind == undead::SCREAMER ? glm::vec3(1.0f, 0.48f, 0.12f)
                                   : glm::vec3(0.42f, 0.82f, 0.25f));
        q(-eyeX, eyeY, 2.0f, 2.0f, accent);
        q(eyeX, eyeY, 2.0f, 2.0f, accent);
    } else if (kind == undead::GHOST_LADY) {
        // Long dark hair and pale glowing eyes.
        q(-w * 0.38f, headY + headH * 0.15f, w * 0.16f, headH * 1.55f, dark);
        q(w * 0.38f, headY + headH * 0.15f, w * 0.16f, headH * 1.55f, dark);
        q(-eyeX, eyeY, 2.4f, 2.4f, glm::vec3(0.78f, 0.96f, 1.0f));
        q(eyeX, eyeY, 2.4f, 2.4f, glm::vec3(0.78f, 0.96f, 1.0f));
    } else if (kind == undead::PHIL_THE_STICK) {
        // Tall twig silhouette with antennae and bright PSX eyes.
        q(-w * 0.30f, headY - headH * 0.55f, 2.0f, headH * 1.10f, dark);
        q(w * 0.30f, headY - headH * 0.55f, 2.0f, headH * 1.10f, dark);
        q(-eyeX, eyeY, 2.4f, 2.0f, glm::vec3(0.78f, 1.0f, 0.30f));
        q(eyeX, eyeY, 2.4f, 2.0f, glm::vec3(0.78f, 1.0f, 0.30f));
    } else if (kind == undead::SPITTER) {
        q(0.0f, headY + headH * 0.32f, w * 0.34f, headH * 0.28f,
          glm::vec3(0.55f, 0.95f, 0.20f));
        q(-eyeX, eyeY, 2.0f, 2.0f, glm::vec3(0.75f, 1.0f, 0.30f));
        q(eyeX, eyeY, 2.0f, 2.0f, glm::vec3(0.75f, 1.0f, 0.30f));
    } else if (kind == undead::HOWLER) {
        q(0.0f, headY + headH * 0.28f, w * 0.30f, headH * 0.34f, dark);
        q(-eyeX, eyeY, 2.0f, 2.0f, glm::vec3(0.90f, 0.55f, 1.0f));
        q(eyeX, eyeY, 2.0f, 2.0f, glm::vec3(0.90f, 0.55f, 1.0f));
    } else if (kind == undead::BANSHEE) {
        q(-w * 0.38f, headY - 1.0f, w * 0.14f, headH * 1.25f, base * 0.72f);
        q(w * 0.38f, headY - 1.0f, w * 0.14f, headH * 1.25f, base * 0.72f);
        q(-eyeX, eyeY, 2.0f, 2.0f, glm::vec3(1.0f, 0.95f, 1.0f));
        q(eyeX, eyeY, 2.0f, 2.0f, glm::vec3(1.0f, 0.95f, 1.0f));
    } else if (kind == undead::STALKER) {
        q(-eyeX, eyeY, 2.6f, 1.7f, glm::vec3(0.85f, 0.50f, 1.0f));
        q(eyeX, eyeY, 2.6f, 1.7f, glm::vec3(0.85f, 0.50f, 1.0f));
    } else {
        const glm::vec3 eyeColor =
            (kind == undead::BOSS || kind == undead::JUGGERNAUT ||
             kind == undead::BEHEMOTH || kind == undead::BRUTE)
                ? glm::vec3(1.0f, 0.76f, 0.20f)
                : accent;
        q(-eyeX, eyeY, 2.2f, 2.2f, eyeColor);
        q(eyeX, eyeY, 2.2f, 2.2f, eyeColor);
        if (kind == undead::BRUTE || kind == undead::JUGGERNAUT ||
            kind == undead::BEHEMOTH || kind == undead::BOSS) {
            // Horns / tusks for the heavy bruisers.
            const float hornW = w * 0.11f;
            q(-w * 0.34f, headY - headH * 0.45f, hornW, headH * 0.75f,
              dark + glm::vec3(0.10f, 0.07f, 0.05f));
            q(w * 0.34f, headY - headH * 0.45f, hornW, headH * 0.75f,
              dark + glm::vec3(0.10f, 0.07f, 0.05f));
        }
    }
}

} // namespace

void Game::drawWeaponMagazine(const glm::mat4& weaponTransform, int weaponId,
                              uint16_t upgrades, ammo::Type ammoType,
                              float drop, bool viewmodel) {
    MagazineLook look;
    if (!weaponMagazineLook(weaponId, look)) return;

    // A tubular magazine does not detach; the shotgun just tilts and cycles.
    if (weaponId == 1) drop = 0.0f;

    const ammo::Color rgb = ammo::stripeColor(ammoType);
    const glm::vec3 stripe(rgb.r, rgb.g, rgb.b);

    auto submit = [&](const glm::mat4& parent, const glm::vec3& center,
                      const glm::vec3& size, const glm::vec3& rotation,
                      const glm::vec3& color) {
        glm::mat4 local = glm::translate(parent, center);
        if (rotation.x != 0.0f) local = glm::rotate(local, glm::radians(rotation.x), glm::vec3(1, 0, 0));
        if (rotation.y != 0.0f) local = glm::rotate(local, glm::radians(rotation.y), glm::vec3(0, 1, 0));
        if (rotation.z != 0.0f) local = glm::rotate(local, glm::radians(rotation.z), glm::vec3(0, 0, 1));
        const glm::vec3 ax = glm::vec3(local[0]) * size.x;
        const glm::vec3 ay = glm::vec3(local[1]) * size.y;
        const glm::vec3 az = glm::vec3(local[2]) * size.z;
        if (viewmodel) {
            renderer.submitViewBoxOriented(glm::vec3(local[3]), ax, ay, az, color);
        } else {
            renderer.submitOrientedBox(glm::vec3(local[3]), ax, ay, az, color,
                                       BlendMode::Opaque);
        }
    };

    if (weaponId == 10 || weaponId == 16) {
        // Rocket launcher / grenade launcher: a coloured band on the tube
        // shows the loaded warhead / shell type.
        submit(weaponTransform, look.anchor, glm::vec3(0.088f, 0.088f, 0.034f),
               look.rotation, stripe);
        submit(weaponTransform, look.anchor + glm::vec3(0.0f, 0.0f, 0.060f),
               glm::vec3(0.084f, 0.084f, 0.016f), look.rotation, stripe * 0.7f);
        return;
    }

    // Pick the silhouette: drum > extended > standard box.
    glm::vec3 size = look.normalSize;
    const bool drum = (upgrades & weapon_defs::UPG_DRUM_MAG) != 0;
    if (drum) {
        size = look.drumSize;
    } else if ((upgrades & weapon_defs::UPG_EXTENDED_MAG) != 0) {
        size = look.extendedSize;
    }

    // The magazine pivots out of the magwell on reload, then slides back in.
    glm::mat4 parent = glm::translate(weaponTransform, look.anchor);
    if (drop > 0.0f) {
        parent = glm::rotate(parent, glm::radians(drop * 30.0f),
                             glm::vec3(1.0f, 0.0f, 0.0f));
        parent = glm::translate(parent, glm::vec3(-drop * 0.09f, -drop * 0.11f,
                                                  drop * 0.03f));
    }

    if (weaponId == 1) {
        // Shotgun tube: the tube itself, a coloured ring, and a muzzle-side
        // extension when the extended tube is fitted.
        const glm::vec3 tubeColor(0.14f, 0.15f, 0.17f);
        submit(parent, glm::vec3(0.0f, 0.0f, -size.z * 0.5f),
               glm::vec3(size.x, size.y, size.z), look.rotation, tubeColor);
        submit(parent, glm::vec3(0.0f, 0.0f, -size.z + 0.045f),
               glm::vec3(size.x + 0.006f, size.y + 0.006f, 0.024f),
               look.rotation, stripe);
        if (size.z > look.normalSize.z) {
            submit(parent, glm::vec3(0.0f, 0.0f, -size.z - 0.020f),
                   glm::vec3(size.x + 0.004f, size.y + 0.004f, 0.045f),
                   look.rotation, glm::vec3(0.30f, 0.31f, 0.33f));
        }
        return;
    }

    const glm::vec3 bodyCenter(0.0f, -size.y * 0.5f, 0.0f);
    const glm::vec3 bodyColor = drum ? glm::vec3(0.24f, 0.25f, 0.27f)
                                     : glm::vec3(0.20f, 0.21f, 0.23f);
    submit(parent, bodyCenter, size, look.rotation, bodyColor);

    if (drum || weaponId == 11) {
        // Side ribs turn the fat box into a readable drum silhouette (and give
        // the gatling's belt box a reinforced look).
        const glm::vec3 ribColor(0.12f, 0.13f, 0.14f);
        const float ribX = size.x * 0.5f + 0.002f;
        submit(parent, bodyCenter + glm::vec3(-ribX, 0.0f, 0.0f),
               glm::vec3(0.010f, size.y * 0.72f, size.z * 0.72f),
               look.rotation, ribColor);
        submit(parent, bodyCenter + glm::vec3(ribX, 0.0f, 0.0f),
               glm::vec3(0.010f, size.y * 0.72f, size.z * 0.72f),
               look.rotation, ribColor);
        // A band across the middle stays visible on tall boxes and drums.
        submit(parent, bodyCenter,
               glm::vec3(size.x + 0.008f, 0.024f, size.z + 0.008f),
               look.rotation, stripe);
    } else {
        // Coloured band near the baseplate, plus a dark floorplate.
        submit(parent, bodyCenter + glm::vec3(0.0f, -size.y * 0.5f + 0.022f, 0.0f),
               glm::vec3(size.x + 0.006f, 0.026f, size.z + 0.006f),
               look.rotation, stripe);
        submit(parent, glm::vec3(0.0f, -size.y - 0.010f, 0.0f),
               glm::vec3(size.x + 0.010f, 0.026f, size.z + 0.010f),
               look.rotation, glm::vec3(0.09f, 0.09f, 0.10f));
    }
}

void Game::renderFlashbangEffect() {
    if (isFlashed && flashEffectTime > 0.0f) {
        // Full-screen white flash that fades out as the effect wears off.
        float alpha = flashEffectTime / 3.0f;
        if (alpha > 1.0f) alpha = 1.0f;
        if (alpha < 0.0f) alpha = 0.0f;

        if (alpha > 0.0f) {
            UIHelpers::setProjection(renderer, window);
            renderer.submitOverlay(glm::vec3(1.0f), alpha);
        }
    }
}

void Game::renderEnemies() {
    const bool undeadMode = isUndeadMode();
    for (int i = 0; i < MAX_ENEMIES; i++) {
        // Dead bodies stay for the collapse animation (and a moment afterwards).
        if (!enemies[i].active) continue;
        const undead::Kind kind = undead::validKind(static_cast<int>(enemies[i].undeadKind))
                                      ? enemies[i].undeadKind
                                      : undead::WALKER;
        const undead::Def& enemyDef = undead::def(kind);
        const bool undeadEnemy = undeadMode || enemies[i].undeadActor;
        // Practice targets use the same blocky body as remote players.
        // Their health is 50; undead use their own type's max health.
        const float maxHealth = std::max(1.0f, enemies[i].maxHealth);
        const float healthPct = enemies[i].alive
                                    ? glm::clamp(enemies[i].health / maxHealth, 0.0f, 1.0f)
                                    : 0.0f;
        const glm::vec3 bodyColor = undeadEnemy
                                        ? glm::vec3(enemyDef.r, enemyDef.g, enemyDef.b)
                                        : glm::vec3(0.95f, 0.18f, 0.15f);
        glm::mat4 enemyRoot =
            humanoid::rootTransform(glm::vec3(enemies[i].x, enemies[i].y, enemies[i].z),
                                    enemies[i].yaw);
        if (undeadEnemy) {
            enemyRoot = enemyRoot *
                        glm::scale(glm::mat4(1.0f),
                                   glm::vec3(enemyDef.scale *
                                             std::max(0.25f, enemies[i].sizeScale)));
        }
        if (undeadEnemy && kind >= 0 && kind < undead::KIND_COUNT &&
            undeadModels_[kind] && undeadModels_[kind]->isLoaded()) {
            // Bespoke per-archetype glTF silhouette, animated procedurally:
            // gait bob, attack lunge and the collapse-on-death fall.
            GltfInstance& instance = undeadModelAnims_[i];
            if (undeadModelAnimKind_[i] != static_cast<int>(kind) ||
                !instance.valid()) {
                instance.init(undeadModels_[kind].get());
                undeadModelAnimKind_[i] = static_cast<int>(kind);
            }
            instance.clearNodeOverrides();
            const bool ghostBoss = kind == undead::GHOST_LADY;
            const bool stickBoss = kind == undead::PHIL_THE_STICK;
            if (ghostBoss) {
                const undead::BossAnim bossAnim = enemies[i].bossAnim;
                const int clip = undeadModels_[kind]->findAnimation(
                    undead::bossAnimName(bossAnim));
                if (clip >= 0) {
                    float t = std::max(0.0f, enemies[i].bossAnimTime);
                    const float dur = undeadModels_[kind]->animationDuration(clip);
                    const bool loops =
                        bossAnim == undead::BossAnim::Idle ||
                        bossAnim == undead::BossAnim::Catwalk ||
                        bossAnim == undead::BossAnim::Run ||
                        bossAnim == undead::BossAnim::Crawl;
                    if (dur > 0.001f) {
                        t = loops ? std::fmod(t, dur) : std::min(t, dur);
                    }
                    instance.setPose(clip, t, 1.0f);
                } else {
                    instance.setPose(-1, 0.0f, 0.0f);
                }
            } else if (stickBoss) {
                const undead::StickAnim stickAnim =
                    static_cast<undead::StickAnim>(enemies[i].bossAnim);
                const int clip = undeadModels_[kind]->findAnimation(
                    undead::stickAnimName(stickAnim));
                if (clip >= 0) {
                    float t = std::max(0.0f, enemies[i].bossAnimTime);
                    const float dur = undeadModels_[kind]->animationDuration(clip);
                    const bool loops =
                        stickAnim == undead::StickAnim::Idle ||
                        stickAnim == undead::StickAnim::Walk ||
                        stickAnim == undead::StickAnim::Run;
                    if (dur > 0.001f) {
                        t = loops ? std::fmod(t, dur) : std::min(t, dur);
                    }
                    instance.setPose(clip, t, 1.0f);
                } else {
                    instance.setPose(-1, 0.0f, 0.0f);
                }
            } else {
                instance.setPose(-1, 0.0f, 0.0f);
            }
            instance.update();

            glm::mat4 model = enemyRoot;
            const float death = glm::clamp(enemies[i].anim.death, 0.0f, 1.0f);
            if (death > 0.0f) {
                const float fall = death * (2.0f - death);
                model = glm::rotate(model, glm::radians(-82.0f * fall),
                                    glm::vec3(1.0f, 0.0f, 0.0f));
                model[3].y += 0.10f * fall * enemyDef.scale *
                              std::max(0.25f, enemies[i].sizeScale);
            } else if (!ghostBoss && !stickBoss) {
                const float speed = std::sqrt(enemies[i].anim.vx *
                                                  enemies[i].anim.vx +
                                              enemies[i].anim.vz *
                                                  enemies[i].anim.vz);
                const float bob = std::sin(enemies[i].anim.walkPhase) *
                                  0.035f * enemies[i].anim.walkBlend;
                model = glm::translate(model, glm::vec3(0.0f, bob, 0.0f));
                const float lean = undead::look(kind).hunchDeg * 0.45f +
                                   enemies[i].anim.shoot * 8.0f -
                                   enemies[i].anim.damage * 7.0f;
                model = glm::rotate(model, glm::radians(-lean),
                                    glm::vec3(1.0f, 0.0f, 0.0f));
                (void)speed;
            }
            renderer.submitModel(undeadModels_[kind].get(), &instance, model,
                                 glm::vec3(1.0f));
        } else if (undeadEnemy) {
            // Fallback if bespoke assets are missing: shared procedural rig +
            // per-kind layer stack.
            humanoid::render(renderer,
                             glm::vec3(enemies[i].x, enemies[i].y, enemies[i].z),
                             enemies[i].yaw,
                             bodyColor,
                             healthPct, enemies[i].anim, 0.0f,
                             false, 0,
                             undead::look(kind),
                             enemyDef.scale * std::max(0.25f, enemies[i].sizeScale));
        } else if (playerModel_ && enemyModelAnims[i].valid()) {
            posePlayerInstance(enemyModelAnims[i], enemies[i].anim);
            renderer.submitModel(playerModel_.get(), &enemyModelAnims[i], enemyRoot,
                                 bodyColor);
            if (enemies[i].alive) {
                renderActorWeapon(enemyRoot, enemyModelAnims[i], enemies[i].weaponId,
                                  enemies[i].yaw, enemies[i].pitch);
            }
        } else {
            humanoid::render(renderer,
                             glm::vec3(enemies[i].x, enemies[i].y, enemies[i].z),
                             enemies[i].yaw,
                             bodyColor,
                             healthPct, enemies[i].anim, 0.0f,
                             enemies[i].alive && !undeadEnemy);
        }
    }
}

void Game::renderUndeadReveals(const glm::mat4& view,
                               const glm::mat4& projection) {
    if (!window || !isUndeadMode()) return;

    bool anyVisible = false;
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        const Enemy& enemy = enemies[i];
        if (enemy.active && enemy.alive &&
            (opThermal_ || undead::revealVisible(enemy.revealBlinkTime))) {
            anyVisible = true;
            break;
        }
    }
    if (!anyVisible) return;

    UIHelpers::setProjection(renderer, window);
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);

    auto project = [&](const glm::vec3& world, glm::vec2& out) {
        const glm::vec4 clip = projection * view * glm::vec4(world, 1.0f);
        if (clip.w <= 0.05f) return false;
        const glm::vec3 ndc = glm::vec3(clip) / clip.w;
        if (ndc.z < -1.0f || ndc.z > 1.05f) return false;
        out.x = b.centerX() + ndc.x * b.width() * 0.5f;
        out.y = b.centerY() - ndc.y * b.height() * 0.5f;
        return true;
    };

    // A white thermal-style humanoid silhouette, drawn in screen space so it
    // is always visible through walls. Proportions match the blocky body: head
    // + torso + arms + two legs, scaled by the projected head-to-feet height.
    const glm::vec3 silhouetteColor(0.97f, 1.0f, 0.98f);
    auto quad = [&](float cx, float cy, float w, float h) {
        if (w <= 0.0f || h <= 0.0f) return;
        renderer.submitQuad(glm::vec2(cx, cy), glm::vec2(w, h),
                            silhouetteColor, 1.0f, BlendMode::Opaque);
    };

    for (int i = 0; i < MAX_ENEMIES; ++i) {
        const Enemy& enemy = enemies[i];
        if (!enemy.active || !enemy.alive) continue;
        if (!opThermal_ && !undead::revealVisible(enemy.revealBlinkTime)) continue;

        const undead::Kind kind = undead::validKind(static_cast<int>(enemy.undeadKind))
                                      ? enemy.undeadKind
                                      : undead::WALKER;
        const float scale =
            undead::def(kind).scale * std::max(0.25f, enemy.sizeScale);
        const glm::vec3 feetPos(enemy.x, enemy.y, enemy.z);
        const glm::vec3 headPos = feetPos + glm::vec3(0.0f, 1.78f * scale, 0.0f);
        glm::vec2 feet, head;
        if (!project(feetPos, feet) || !project(headPos, head)) continue;

        const float height = feet.y - head.y;
        if (height < 4.0f || height > 2400.0f) continue;
        const float width = height * 0.50f;
        const float cx = (feet.x + head.x) * 0.5f;
        const float top = head.y;

        const float headW = width * 0.36f;
        const float headH = height * 0.16f;
        const float torsoTop = top + headH;
        const float torsoH = height * 0.36f;
        const float torsoW = width * 0.62f;
        const float armW = width * 0.19f;
        const float armH = height * 0.34f;
        const float armTop = torsoTop + height * 0.02f;
        const float legTop = torsoTop + torsoH;
        const float legH = height * 0.48f;
        const float legW = width * 0.24f;

        quad(cx, top + headH * 0.5f, headW, headH);
        quad(cx, torsoTop + torsoH * 0.5f, torsoW, torsoH);
        quad(cx - width * 0.5f + armW * 0.5f, armTop + armH * 0.5f, armW, armH);
        quad(cx + width * 0.5f - armW * 0.5f, armTop + armH * 0.5f, armW, armH);
        quad(cx - legW * 0.55f, legTop + legH * 0.5f, legW, legH);
        quad(cx + legW * 0.55f, legTop + legH * 0.5f, legW, legH);
    }
}

void Game::renderCrosshair() {
    UIHelpers::setProjection(renderer, window);
    
    // Draw crosshair in center of screen. Suppression / sprint bloom widens
    // it, so the accuracy loss is visible while aiming.
    float crosshairSize = 25.0f + (1.0f - effectiveWeaponControl()) * 70.0f;
    float centerX = 400.0f; // Half of window width
    float centerY = 300.0f; // Half of window height
    float thickness = 3.0f; // Thicker for better visibility
    
    // Horizontal line
    glm::mat4 horizontalModel = glm::mat4(1.0f);
    horizontalModel = glm::translate(horizontalModel, glm::vec3(centerX, centerY, 0.0f));
    horizontalModel = glm::scale(horizontalModel, glm::vec3(crosshairSize, thickness, 1.0f));
    renderer.drawColoredQuad(horizontalModel, glm::vec3(1.0f, 1.0f, 1.0f)); // White
    
    // Vertical line
    glm::mat4 verticalModel = glm::mat4(1.0f);
    verticalModel = glm::translate(verticalModel, glm::vec3(centerX, centerY, 0.0f));
    verticalModel = glm::scale(verticalModel, glm::vec3(thickness, crosshairSize, 1.0f));
    renderer.drawColoredQuad(verticalModel, glm::vec3(1.0f, 1.0f, 1.0f)); // White
}

void Game::renderScopeOverlay() {
    if (!window || !sniperScoped_) return;

    UIHelpers::setProjection(renderer, window);
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);
    const float cx = b.centerX();
    const float cy = b.centerY();
    // Round lens in the 800x600 design canvas. The world outside the circle is
    // masked by vertical strips, which approximates a circle with quads.
    const float radius = 245.0f;

    const bool thermal = currentWeapon == SNIPER && currentWeaponInstance &&
                         currentWeaponInstance->hasUpgrade(
                             weapon_defs::UPG_THERMAL_SCOPE);

    auto quad = [&](float centerX, float centerY, float w, float h,
                    const glm::vec3& color) {
        glm::mat4 m = glm::translate(glm::mat4(1.0f),
                                     glm::vec3(centerX, centerY, 0.0f));
        m = glm::scale(m, glm::vec3(w, h, 1.0f));
        renderer.drawColoredQuad(m, color);
    };

    const glm::vec3 black(0.0f, 0.0f, 0.0f);
    const glm::vec3 ring(0.20f, 0.22f, 0.24f);
    const glm::vec3 reticle(0.20f, 0.20f, 0.20f);
    const glm::vec3 dot(0.85f, 0.18f, 0.12f);

    const int strips = 96;
    const float stripW = b.width() / static_cast<float>(strips) + 1.0f;
    for (int i = 0; i < strips; ++i) {
        const float x = b.left + (static_cast<float>(i) + 0.5f) * b.width() /
                                              static_cast<float>(strips);
        const float dx = x - cx;
        const float half = std::abs(dx) < radius
                               ? std::sqrt(radius * radius - dx * dx)
                               : 0.0f;

        const float topH = (cy - half) - b.top;
        if (topH > 0.0f) {
            quad(x, b.top + topH * 0.5f, stripW, topH, black);
        }
        const float bottomY = cy + half;
        const float bottomH = b.bottom - bottomY;
        if (bottomH > 0.0f) {
            quad(x, bottomY + bottomH * 0.5f, stripW, bottomH, black);
        }
        if (half > 0.0f) {
            // Thin ring right at the lens edge.
            quad(x, cy - half - 1.0f, stripW, 2.0f, ring);
            quad(x, cy + half + 1.0f, stripW, 2.0f, ring);
        }
    }

    // Reticle: a cross with a clear centre gap and mil-dot ticks.
    const float gap = 13.0f;
    const float armX = radius - 18.0f;
    const float armY = radius * 0.62f;
    quad(cx - (gap + armX) * 0.5f, cy, armX - gap, 1.5f, reticle);
    quad(cx + (gap + armX) * 0.5f, cy, armX - gap, 1.5f, reticle);
    quad(cx, cy - (gap + armY) * 0.5f, 1.5f, armY - gap, reticle);
    quad(cx, cy + (gap + armY) * 0.5f, 1.5f, armY - gap, reticle);

    for (float offset : {50.0f, 100.0f, 150.0f, 200.0f}) {
        quad(cx + offset, cy, 2.0f, 8.0f, reticle);
        quad(cx - offset, cy, 2.0f, 8.0f, reticle);
    }
    for (float offset : {50.0f, 100.0f, 150.0f}) {
        quad(cx, cy + offset, 8.0f, 2.0f, reticle);
        quad(cx, cy - offset, 8.0f, 2.0f, reticle);
    }

    // Centre dot.
    quad(cx, cy, 3.5f, 3.5f, dot);

    if (thermal) {
        renderer.drawTextColored("THERMAL",
                                 cx - renderer.getTextWidth("THERMAL", 0.34f) * 0.5f,
                                 cy - radius + 52.0f, 0.34f,
                                 glm::vec3(1.0f, 1.0f, 1.0f));
    }
    if (periscopeActive()) {
        renderer.drawTextColored("PERISCOPE",
                                 cx - renderer.getTextWidth("PERISCOPE", 0.34f) * 0.5f,
                                 cy + radius - 66.0f, 0.34f,
                                 glm::vec3(1.0f, 0.82f, 0.30f));
    }
}

void Game::renderDamageEffect() {
    if (damageEffectTime > 0.0f) {
        UIHelpers::setProjection(renderer, window);

        // A short red flash over the whole screen each time the player is hit;
        // it fades out over the effect's lifetime.
        const float duration = 0.5f;
        float alpha = damageEffectTime / duration;
        if (alpha > 1.0f) alpha = 1.0f;
        if (alpha < 0.0f) alpha = 0.0f;

        renderer.submitOverlay(glm::vec3(1.0f, 0.0f, 0.0f), alpha * 0.55f);
    }
}

void Game::renderDeathScreen() {
    UIHelpers::setProjection(renderer, window);
    
    auto _b = UIHelpers::getBounds(window);
    float centerX = _b.centerX();
    float centerY = _b.centerY();
    // Strong red background, then the label on top. Fit it to 80% of the
    // viewport: the old scale 3.0 text was wider than the screen.
    renderer.submitOverlay(glm::vec3(0.8f, 0.0f, 0.0f), 1.0f);
    const float maxWidth = (_b.right - _b.left) * 0.8f;
    renderer.drawTextCenteredColored("YOU DIED", centerX, centerY - 20.0f,
                                     1.4f, glm::vec3(1.0f), maxWidth);
}

void Game::renderBombSites() {
    if (!bombDefusalMode) return;
    
    double currentTime = glfwGetTime();
    
    // Render bomb sites (subtle ground markers only)
    for (int i = 0; i < activeBombSites; i++) {
        if (bombSites[i].active) {
            glm::vec3 sitePos = bombSites[i].position;
            
            // Colors for A (gold) and B (orange)
            bool isSiteA = (bombSites[i].label == 'A');
            glm::vec3 siteColor = isSiteA ? glm::vec3(1.0f, 0.85f, 0.0f) : glm::vec3(1.0f, 0.5f, 0.0f);
            
            // Pulsing ground ring
            float pulse = static_cast<float>(sin(currentTime * 1.5f + i * 2.0f)) * 0.1f + 1.0f;
            glm::mat4 groundRing = glm::mat4(1.0f);
            groundRing = glm::translate(groundRing, sitePos + glm::vec3(0.0f, 0.03f, 0.0f));
            groundRing = glm::scale(groundRing, glm::vec3(2.2f * pulse, 0.06f, 2.2f * pulse));
            renderer.drawCube(groundRing, siteColor * 0.5f);
            
            // Center marker dot
            glm::mat4 centerDot = glm::mat4(1.0f);
            centerDot = glm::translate(centerDot, sitePos + glm::vec3(0.0f, 0.08f, 0.0f));
            centerDot = glm::scale(centerDot, glm::vec3(0.4f, 0.04f, 0.4f));
            renderer.drawCube(centerDot, siteColor);
        }
    }
    
    // Render planted bomb (BIG and prominent). `active` is false once the
    // bomb exploded or was defused, so the model disappears immediately
    // instead of lingering through the round-end window.
    if (bomb.planted && !bomb.defused && bomb.active) {
        glm::vec3 bombPos = bomb.position;
        float bombTimeLeft = bomb.explodeTime - bomb.plantTime;
        
        // Glow aura on ground beneath bomb
        float auraSize = 0.8f + static_cast<float>(sin(currentTime * 3.0f) * 0.15f);
        glm::mat4 bombAura = glm::mat4(1.0f);
        bombAura = glm::translate(bombAura, bombPos + glm::vec3(0.0f, 0.02f, 0.0f));
        bombAura = glm::scale(bombAura, glm::vec3(auraSize, 0.03f, auraSize));
        renderer.drawCube(bombAura, glm::vec3(1.0f, 0.0f, 0.0f)); // Red glow
        
        // Second outer aura ring
        glm::mat4 bombAura2 = glm::mat4(1.0f);
        bombAura2 = glm::translate(bombAura2, bombPos + glm::vec3(0.0f, 0.01f, 0.0f));
        bombAura2 = glm::scale(bombAura2, glm::vec3(auraSize * 1.5f, 0.02f, auraSize * 1.5f));
        renderer.drawCube(bombAura2, glm::vec3(1.0f, 0.3f, 0.0f) * 0.4f); // Dim orange outer
        
        // Bomb main body, dome and blinking light come from the glTF prop.
        if (bombModel_ && bombModelAnim_.valid()) {
            const float blinkSpeed = (bombTimeLeft < 5.0f) ? 1.8f : 0.9f;
            const float blinkTime = std::fmod(static_cast<float>(currentTime) * blinkSpeed,
                                              1.0f);
            bombModelAnim_.setPose(bombBlinkClip_, blinkTime, 1.0f);
            bombModelAnim_.update();
            renderer.submitModel(bombModel_.get(), &bombModelAnim_,
                                 glm::translate(glm::mat4(1.0f), bombPos),
                                 glm::vec3(1.0f));
        } else {
            // Bomb main body (bigger cube)
            glm::mat4 bombBody = glm::mat4(1.0f);
            bombBody = glm::translate(bombBody, bombPos + glm::vec3(0.0f, 0.15f, 0.0f));
            bombBody = glm::scale(bombBody, glm::vec3(0.6f, 0.3f, 0.6f));
            renderer.drawCube(bombBody, glm::vec3(0.3f, 0.3f, 0.25f)); // Dark green/grey

            // Bomb top dome
            glm::mat4 bombDome = glm::mat4(1.0f);
            bombDome = glm::translate(bombDome, bombPos + glm::vec3(0.0f, 0.35f, 0.0f));
            bombDome = glm::scale(bombDome, glm::vec3(0.4f, 0.15f, 0.4f));
            renderer.drawCube(bombDome, glm::vec3(0.5f, 0.5f, 0.4f)); // Light grey top

            // Blinking red light on top of bomb
            const float blinkSpeed = (bombTimeLeft < 5.0f) ? 10.0f : 6.0f;
            const float blink = static_cast<float>((sin(currentTime * blinkSpeed) + 1.0f) * 0.5f);
            glm::mat4 lightMarker = glm::mat4(1.0f);
            lightMarker = glm::translate(lightMarker, bombPos + glm::vec3(0.0f, 0.45f, 0.0f));
            lightMarker = glm::scale(lightMarker, glm::vec3(0.15f, 0.08f, 0.15f));
            renderer.drawCube(lightMarker, glm::vec3(1.0f, blink * 0.2f, blink * 0.2f));
        }
        
        // Siren effect: spinning red particles around the bomb
        float sirenAngle = static_cast<float>(currentTime * 4.0f);
        for (int s = 0; s < 3; s++) {
            float sa = sirenAngle + s * 2.09f;
            glm::mat4 siren = glm::mat4(1.0f);
            siren = glm::translate(siren, bombPos + glm::vec3(cos(sa) * 0.5f, 0.3f, sin(sa) * 0.5f));
            siren = glm::scale(siren, glm::vec3(0.06f, 0.06f, 0.06f));
            renderer.drawCube(siren, glm::vec3(1.0f, 0.1f, 0.1f));
        }
        for (int s = 0; s < 3; s++) {
            float sa = -sirenAngle + s * 2.09f;
            glm::mat4 siren = glm::mat4(1.0f);
            siren = glm::translate(siren, bombPos + glm::vec3(cos(sa) * 0.5f, 0.8f, sin(sa) * 0.5f));
            siren = glm::scale(siren, glm::vec3(0.06f, 0.06f, 0.06f));
            renderer.drawCube(siren, glm::vec3(1.0f, 0.2f, 0.0f));
        }
    }
}

// ---------------------------------------------------------------------------
// Always-on gameplay HUD
// ---------------------------------------------------------------------------
const Game::Enemy* Game::activeUndeadBoss() const {
    for (int i = 0; i < MAX_ENEMIES; ++i) {
        if (enemies[i].active && enemies[i].alive && enemies[i].showBossBar) {
            return &enemies[i];
        }
    }
    return nullptr;
}

void Game::renderUndeadBossBar() {
    const Game::Enemy* boss = activeUndeadBoss();
    if (!boss) return;

    UIHelpers::setProjection(renderer, window);
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);
    auto panel = [&](float cx, float cy, float w, float h, const glm::vec3& color) {
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(cx, cy, 0.0f));
        m = glm::scale(m, glm::vec3(w, h, 1.0f));
        renderer.drawColoredQuad(m, color);
    };

    const float barW = 400.0f, barH = 54.0f;
    const float x = b.centerX() - barW * 0.5f;
    const float y = b.top + 10.0f;
    const bool ghostBoss = boss->undeadKind == undead::GHOST_LADY;
    const glm::vec3 panelColor = ghostBoss ? glm::vec3(0.055f, 0.045f, 0.080f)
                                           : glm::vec3(0.050f, 0.065f, 0.045f);
    const glm::vec3 edgeColor = ghostBoss ? glm::vec3(0.62f, 0.72f, 0.96f)
                                          : glm::vec3(0.72f, 0.86f, 0.35f);
    const glm::vec3 titleColor = ghostBoss ? glm::vec3(0.86f, 0.94f, 1.0f)
                                           : glm::vec3(0.86f, 1.0f, 0.52f);
    const float pct = glm::clamp(
        boss->maxHealth > 0.0f ? boss->health / boss->maxHealth : 0.0f,
        0.0f, 1.0f);

    panel(b.centerX(), y + barH * 0.5f, barW, barH, panelColor);
    panel(b.centerX(), y + 1.0f, barW, 2.0f, edgeColor);
    panel(b.centerX(), y + barH - 1.0f, barW, 2.0f, edgeColor * 0.55f);

    renderer.drawTextColored(undead::name(boss->undeadKind), x + 14.0f,
                             y + 7.0f, 0.36f, titleColor);
    const std::string healthText =
        std::to_string(static_cast<int>(std::ceil(std::max(0.0f, boss->health)))) +
        " / " + std::to_string(static_cast<int>(std::ceil(boss->maxHealth)));
    renderer.drawTextColored(healthText,
                             x + barW - 14.0f -
                                 renderer.getTextWidth(healthText, 0.30f),
                             y + 10.0f, 0.30f, glm::vec3(0.86f, 0.90f, 0.98f));

    const float trackX = x + 14.0f;
    const float trackY = y + 29.0f;
    const float trackW = barW - 28.0f;
    const float trackH = 13.0f;
    panel(trackX + trackW * 0.5f, trackY + trackH * 0.5f, trackW, trackH,
          glm::vec3(0.10f, 0.11f, 0.15f));
    const glm::vec3 fullColor = ghostBoss ? glm::vec3(0.62f, 0.78f, 1.0f)
                                          : glm::vec3(0.64f, 0.86f, 0.34f);
    const glm::vec3 fillColor = glm::mix(
        glm::vec3(0.92f, 0.22f, 0.26f), fullColor,
        glm::clamp(pct / 0.66f, 0.0f, 1.0f));
    if (pct > 0.0f) {
        const float fillW = (trackW - 3.0f) * pct;
        panel(trackX + 1.5f + fillW * 0.5f,
              trackY + 1.5f + (trackH - 3.0f) * 0.5f,
              fillW, trackH - 3.0f, fillColor);
    }
    // Ghost Lady phase thresholds (66% crawl, 33% enrage).
    if (ghostBoss) {
        panel(trackX + trackW * 0.66f, trackY + trackH * 0.5f, 2.0f, trackH,
              glm::vec3(0.06f, 0.06f, 0.08f));
        panel(trackX + trackW * 0.33f, trackY + trackH * 0.5f, 2.0f, trackH,
              glm::vec3(0.06f, 0.06f, 0.08f));
    }
}

void Game::renderGameHUD() {
    if (!window) return;

    UIHelpers::setProjection(renderer, window);
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);
    const float left = b.left, right = b.right, top = b.top, bottom = b.bottom;

    // Solid (not blended) panels: the UI compositor paints opaque elements
    // before translucent ones, so a translucent panel would cover the text
    // submitted after it. Dark solid panels keep every label readable.
    auto panel = [&](float cx, float cy, float w, float h, const glm::vec3& color) {
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(cx, cy, 0.0f));
        m = glm::scale(m, glm::vec3(w, h, 1.0f));
        renderer.drawColoredQuad(m, color);
    };
    auto textRight = [&](const std::string& text, float rightX, float y,
                         float scale, const glm::vec3& color) {
        renderer.drawTextColored(text, rightX - renderer.getTextWidth(text, scale),
                                 y, scale, color);
    };

    const glm::vec3 kPanel(0.045f, 0.055f, 0.070f);
    const glm::vec3 kPanelLine(0.12f, 0.14f, 0.17f);
    const glm::vec3 kLabel(0.72f, 0.76f, 0.82f);
    const glm::vec3 kGold(1.0f, 0.82f, 0.30f);
    const glm::vec3 kGreen(0.25f, 0.90f, 0.35f);
    const glm::vec3 kRed(0.95f, 0.22f, 0.22f);

    // ── Health (bottom-left) ────────────────────────────────────────────────
    const float healthPct = glm::clamp(
        playerMaxHealth > 0.0f ? playerHealth / playerMaxHealth : 0.0f, 0.0f, 1.0f);
    glm::vec3 healthColor = (healthPct > 0.5f)
        ? glm::mix(glm::vec3(1.0f, 0.80f, 0.10f), kGreen, (healthPct - 0.5f) * 2.0f)
        : glm::mix(kRed, glm::vec3(1.0f, 0.80f, 0.10f), healthPct * 2.0f);

    const float healthW = 220.0f, healthH = 66.0f;
    const float healthX = left + 14.0f;
    const float healthY = bottom - healthH - 14.0f;
    panel(healthX + healthW * 0.5f, healthY + healthH * 0.5f, healthW, healthH, kPanel);
    panel(healthX + healthW * 0.5f, healthY + 1.0f, healthW, 2.0f, healthColor * 0.9f);

    // Small cross icon next to the label.
    panel(healthX + 19.0f, healthY + 17.0f, 13.0f, 4.0f, healthColor);
    panel(healthX + 19.0f, healthY + 17.0f, 4.0f, 13.0f, healthColor);

    renderer.drawTextColored("HEALTH", healthX + 34.0f, healthY + 8.0f, 0.34f, kLabel);
    if (roleSelectionEnabled() && roles::valid(localRole_)) {
        renderer.drawTextColored(roles::name(localRole_), healthX + 34.0f,
                                 healthY + 23.0f, 0.24f, kGold);
    }
    char healthBuf[24];
    snprintf(healthBuf, sizeof(healthBuf), "%d", static_cast<int>(std::ceil(playerHealth)));
    textRight(healthBuf, healthX + healthW - 12.0f, healthY + 2.0f, 0.62f, healthColor);

    const float healthBarX = healthX + 10.0f;
    const float healthBarY = healthY + 40.0f;
    const float healthBarW = healthW - 20.0f;
    const float healthBarH = 14.0f;
    panel(healthBarX + healthBarW * 0.5f, healthBarY + healthBarH * 0.5f,
          healthBarW, healthBarH, glm::vec3(0.08f, 0.09f, 0.11f));
    if (healthPct > 0.0f) {
        const float fillW = (healthBarW - 4.0f) * healthPct;
        panel(healthBarX + 2.0f + fillW * 0.5f,
              healthBarY + 2.0f + (healthBarH - 4.0f) * 0.5f,
              fillW, healthBarH - 4.0f, healthColor);
    }

    // ── Economy / buy prompt (above the health panel) ───────────────────────
    if (isPaidMode() || armor_ > 0 || defuseKit_) {
        const float moneyW = 220.0f, moneyH = 30.0f;
        const float moneyX = left + 14.0f;
        const float moneyY = healthY - moneyH - 6.0f;
        panel(moneyX + moneyW * 0.5f, moneyY + moneyH * 0.5f, moneyW, moneyH, kPanel);
        renderer.drawTextColored(isPaidMode() ? "MONEY" : "LOADOUT",
                                 moneyX + 10.0f, moneyY + 5.0f, 0.32f, kLabel);
        if (isPaidMode()) {
            textRight("$" + std::to_string(money_), moneyX + moneyW - 10.0f,
                      moneyY + 2.0f, 0.55f, kGreen);
        } else {
            textRight("FREE", moneyX + moneyW - 10.0f, moneyY + 2.0f, 0.55f, kGreen);
        }
        std::string gear = "ARMOR " + std::to_string(armor_);
        if (defuseKit_) gear += "   KIT";
        renderer.drawTextColored(gear, moneyX + 10.0f, moneyY + 18.0f, 0.26f, kGold);
    }

    // "PRESS B TO BUY" hint while the window is open.
    if (canOpenBuyMenu()) {
        const float shownLeft = isRoundFrozen() ? (freezeTime_ - roundAge_)
                                                : buyTimeLeft_;
        const int secondsLeft = static_cast<int>(std::max(0.0f, shownLeft) + 0.999f);
        const std::string hint = isUndeadMode()
            ? "PRESS B TO ORDER SUPPLY DROP"
            : (isEconomyMode()
                   ? std::string(isRoundFrozen() ? "PRESS B TO BUY   FREEZE "
                                                 : "PRESS B TO BUY   ") +
                         std::to_string(secondsLeft) + "S"
                   : "PRESS B TO BUY");
        const float hintScale = 0.30f;
        const float hintW = renderer.getTextWidth(hint, hintScale);
        renderer.drawTextColored(hint, (left + right) * 0.5f - hintW * 0.5f,
                                 bottom - 22.0f, hintScale, kGold);
    }

    // Class signature ability readout (key + name + cooldown / charges).
    {
        std::string abilityText;
        glm::vec3 abilityColor(1.0f);
        if (roleAbilityHudText(abilityText, abilityColor)) {
            const float scale = 0.28f;
            const float w = renderer.getTextWidth(abilityText, scale);
            renderer.drawTextColored(abilityText,
                                     (left + right) * 0.5f - w * 0.5f,
                                     bottom - 62.0f, scale, abilityColor);
        }
        if (roleSecondaryHudText(abilityText, abilityColor)) {
            const float scale = 0.25f;
            const float w = renderer.getTextWidth(abilityText, scale);
            renderer.drawTextColored(abilityText,
                                     (left + right) * 0.5f - w * 0.5f,
                                     bottom - 82.0f, scale, abilityColor);
        }
    }

    // Nearby supply crate / dropped ammo prompt (E). Kept above the buy
    // prompt row so both can be visible while the shop window is open.
    if (hasNearbySupplyCrate()) {
        const std::string crateHint =
            settings::keyName(keyBindings.pickup) + "  OPEN SUPPLY CRATE";
        const float cw = renderer.getTextWidth(crateHint, 0.30f);
        renderer.drawTextColored(crateHint, (left + right) * 0.5f - cw * 0.5f,
                                 bottom - 44.0f, 0.30f, kGold);
    }
    bool nearAmmoPickup = false;
    for (const DroppedAmmo& drop : droppedAmmo) {
        if (!drop.active || !weaponOwned(drop.weapon)) continue;
        const glm::vec3 delta = drop.position - (playerPos + glm::vec3(0.0f, 0.8f, 0.0f));
        const float horizontal = std::sqrt(delta.x * delta.x + delta.z * delta.z);
        if (horizontal <= 2.2f && std::abs(delta.y) <= 2.4f) {
            nearAmmoPickup = true;
            break;
        }
    }
    if (nearAmmoPickup) {
        const std::string pickupHint =
            settings::keyName(keyBindings.pickup) + "  PICK UP AMMO";
        const float pw = renderer.getTextWidth(pickupHint, 0.30f);
        const float hintY = hasNearbySupplyCrate() ? bottom - 64.0f : bottom - 44.0f;
        renderer.drawTextColored(pickupHint, (left + right) * 0.5f - pw * 0.5f,
                                 hintY, 0.30f, kGreen);
    }

    // The on-foot weapon/ammo panel is irrelevant (and visually overlaps the
    // scope lens) while the player is manning a vehicle.  The vehicle HUD
    // already shows the selected gun round and seat controls.
    if (activeVehicle_ < 0 && activeDeployedRifle_ < 0) {
        // ── Weapon + ammo (bottom-right) ────────────────────────────────────────
        static const char* const kWeaponNames[17] = {"PISTOL", "SHOTGUN", "SNIPER",
                                                     "GRENADE", "FLASHBANG", "KNIFE",
                                                     "BATTLE AXE", "MACE", "LUNGE MINE",
                                                     "PRO PISTOL", "RPG",
                                                     "GATLING GUN", "AP MINE",
                                                     "SMOKE", "FLAMETHROWER",
                                                     "RIOT SHIELD", "GRENADE LAUNCHER"};
        static const char* const kSlotNames[5]   = {"PRIMARY", "SIDEARM", "MELEE",
                                                    "GRENADE 1", "GRENADE 2"};
        const int weaponIndex = glm::clamp(static_cast<int>(currentWeapon), 0,
                                           weapon_defs::kWeaponCount - 1);

        // Three rows of two slots (the fifth slot sits alone in the last row).
        const float weaponW = 250.0f, weaponH = 152.0f;
        const float weaponX = right - weaponW - 14.0f;
        const float weaponY = bottom - weaponH - 14.0f;
        panel(weaponX + weaponW * 0.5f, weaponY + weaponH * 0.5f, weaponW, weaponH, kPanel);
        panel(weaponX + 1.0f, weaponY + weaponH * 0.5f, 2.0f, weaponH - 16.0f, kGold);

        renderer.drawTextFit(kWeaponNames[weaponIndex], weaponX + 12.0f, weaponY + 7.0f,
                             weaponW - 24.0f, 0.46f);

        std::string ammoStr;
        if (weaponIndex == static_cast<int>(LUNGE_MINE)) {
            ammoStr = "x" + std::to_string(currentWeaponInstance ? currentWeaponInstance->getAmmo() : 0);
        } else if (isMeleeWeapon(currentWeapon)) {
            ammoStr = "--";
        } else if (infiniteAmmoMode) {
            ammoStr = "INF";
        } else if (currentWeaponInstance && currentWeaponInstance->isFirearm()) {
            // Magazine / spare rounds, so the reload state is readable at a glance.
            ammoStr = std::to_string(currentWeaponInstance->getAmmo()) + " / " +
                      std::to_string(currentWeaponInstance->getReserveAmmo());
        } else if (weaponIndex == static_cast<int>(PISTOL) ||
                   weaponIndex == static_cast<int>(PRO_PISTOL) ||
                   weaponIndex == static_cast<int>(PUMP_SHOTGUN) ||
                   weaponIndex == static_cast<int>(SNIPER)) {
            ammoStr = std::to_string(currentWeaponInstance ? currentWeaponInstance->getAmmo() : 0);
        } else {
            ammoStr = "x" + std::to_string(currentWeaponInstance ? currentWeaponInstance->getAmmo() : 0);
        }
        const char* ammoLabel = currentWeapon == FLAMETHROWER ? "FUEL" : "AMMO";
        renderer.drawTextColored(ammoLabel, weaponX + 12.0f, weaponY + 33.0f, 0.32f, kLabel);
        textRight(ammoStr, weaponX + weaponW - 12.0f, weaponY + 23.0f, 0.90f, kGold);
        // The loaded round type, only for firearms (melee / throwables ignore it).
        if (currentWeapon == PISTOL || currentWeapon == PRO_PISTOL ||
            currentWeapon == PUMP_SHOTGUN || currentWeapon == SNIPER ||
            currentWeapon == RPG || currentWeapon == GATLING_GUN ||
            currentWeapon == GRENADE_LAUNCHER) {
            // Flamethrower uses fuel rather than loaded round types, so it does
            // not show an ammo stripe / round name.
            const ammo::Type loaded = currentWeaponInstance
                                          ? currentWeaponInstance->getAmmoType()
                                          : ammo::FMJ;
            // A small swatch in the magazine stripe colour ties the HUD readout to
            // the coloured band on the weapon's magazine.
            const ammo::Color rgb = ammo::stripeColor(loaded);
            panel(weaponX + 17.0f, weaponY + 54.0f, 10.0f, 10.0f,
                  glm::vec3(rgb.r, rgb.g, rgb.b));
            renderer.drawTextColored(ammo::name(loaded), weaponX + 27.0f,
                                     weaponY + 47.0f, 0.30f,
                                     glm::vec3(0.55f, 0.58f, 0.64f));
        }

        // Magazine swap progress: the trigger is blocked, so make the wait legible.
        if (currentWeaponInstance && currentWeaponInstance->isReloading()) {
            const float progress = currentWeaponInstance->reloadProgress();
            const float barW = weaponW - 24.0f;
            panel(weaponX + weaponW * 0.5f, weaponY + 63.0f, barW, 4.0f,
                  glm::vec3(0.10f, 0.11f, 0.13f));
            panel(weaponX + 12.0f + barW * progress * 0.5f, weaponY + 63.0f,
                  barW * progress, 4.0f, kGold);
        }

        // 2 x 3 weapon slots (the keys 1-5 select this list; the primary key
        // cycles between the owned primaries).
        const int selectedSlot =
            (currentWeapon == PUMP_SHOTGUN || currentWeapon == SNIPER ||
             currentWeapon == RPG || currentWeapon == GATLING_GUN ||
             currentWeapon == FLAMETHROWER ||
             currentWeapon == GRENADE_LAUNCHER) ? 0 :
            (currentWeapon == PISTOL || currentWeapon == PRO_PISTOL) ? 1 :
            isMeleeWeapon(currentWeapon) ? 2 :
            (currentWeapon == GRENADE || currentWeapon == FLASHBANG ||
             currentWeapon == AP_MINE || currentWeapon == SMOKE_GRENADE) ? 3 : 4;
        for (int i = 0; i < 5; ++i) {
            const float slotW = 112.0f, slotH = 18.0f;
            const float slotX = weaponX + 10.0f + static_cast<float>(i % 2) * 116.0f;
            const float slotY = weaponY + 68.0f + static_cast<float>(i / 2) * 20.0f;
            const bool selected = (i == selectedSlot);
            const bool owned =
                (i == 0) ? (hasPrimaryShotgun_ || hasPrimarySniper_ || hasPrimaryRpg_ ||
                            hasPrimaryGatling_ || hasPrimaryFlamethrower_ ||
                            hasPrimaryGrenadeLauncher_) :
                (i == 1) ? true :
                (i == 2) ? true :
                (i == 3) ? (grenadeTypeCount() >= 1) : (grenadeTypeCount() >= 2);
            panel(slotX + slotW * 0.5f, slotY + slotH * 0.5f, slotW, slotH,
                  selected ? glm::vec3(0.30f, 0.24f, 0.07f)
                           : (owned ? kPanelLine : glm::vec3(0.06f, 0.07f, 0.09f)));
            if (selected) {
                panel(slotX + 2.0f, slotY + slotH * 0.5f, 3.0f, slotH - 4.0f, kGold);
            }
            char slotBuf[32];
            snprintf(slotBuf, sizeof(slotBuf), "%d %s", i + 1, kSlotNames[i]);
            renderer.drawTextFit(slotBuf, slotX + 8.0f, slotY + 4.0f, slotW - 14.0f,
                                 selected ? 0.33f : 0.30f);
        }
    }

    // ── Kills / deaths (top-right) ──────────────────────────────────────────
    const float statsW = 180.0f, statsH = 58.0f;
    const float statsX = right - statsW - 14.0f;
    const float statsY = top + 12.0f;
    panel(statsX + statsW * 0.5f, statsY + statsH * 0.5f, statsW, statsH, kPanel);
    panel(statsX + statsW * 0.5f, statsY + statsH - 1.0f, statsW, 2.0f,
          glm::vec3(0.18f, 0.20f, 0.24f));

    renderer.drawTextColored("KILLS", statsX + 12.0f, statsY + 7.0f, 0.30f, kLabel);
    renderer.drawTextColored("DEATHS", statsX + statsW * 0.5f + 8.0f,
                             statsY + 7.0f, 0.30f, kLabel);
    char killsBuf[16], deathsBuf[16];
    snprintf(killsBuf, sizeof(killsBuf), "%d", kills_);
    snprintf(deathsBuf, sizeof(deathsBuf), "%d", deaths_);
    renderer.drawTextColored(killsBuf, statsX + 12.0f, statsY + 22.0f, 0.75f, kGreen);
    renderer.drawTextColored(deathsBuf, statsX + statsW * 0.5f + 8.0f,
                             statsY + 22.0f, 0.75f, kRed);

    // ── Round details (top-centre) ──────────────────────────────────────────
    const bool undeadMode = isUndeadMode();
    const bool bossBarActive = undeadMode && activeUndeadBoss() != nullptr;
    const bool roundBased = (currentGameMode == BOMB_DEFUSAL) || undeadMode;
    if (bossBarActive) renderUndeadBossBar();
    const float roundW = 270.0f, roundH = 72.0f;
    const float roundX = (left + right) * 0.5f - roundW * 0.5f;
    const float roundY = top + (bossBarActive ? 76.0f : 12.0f);
    panel(roundX + roundW * 0.5f, roundY + roundH * 0.5f, roundW, roundH, kPanel);
    panel(roundX + roundW * 0.5f, roundY + 1.0f, roundW, 2.0f,
          roundBased ? kGold * 0.8f : glm::vec3(0.35f, 0.55f, 0.85f));

    std::string header;
    std::string timerText;
    std::string detail;
    glm::vec3 timerColor(1.0f);

    if (undeadMode) {
        const int waveShown = std::max(1, undeadWave_);
        header = "UNDEAD  -  WAVE " + std::to_string(waveShown);
        int alive = 0;
        for (int i = 0; i < MAX_ENEMIES; ++i)
            if (enemies[i].active && enemies[i].alive) ++alive;
        if (undeadWaveActive_) {
            const int leftToSpawn = undeadSpawnsRemaining_;
            const int hostiles = alive + leftToSpawn;
            timerText = std::to_string(hostiles) + " HOSTILE" +
                        (hostiles == 1 ? "" : "S");
            timerColor = hostiles <= 3 ? kRed : kGold;
            detail = leftToSpawn > 0 ? "THE HORDE IS ARRIVING"
                                     : "CLEAR THE WAVE";
        } else {
            const int secs = static_cast<int>(
                std::ceil(std::max(0.0f, undeadIntermission_)));
            timerText = "WAVE " + std::to_string(waveShown + 1) + " IN " +
                        std::to_string(secs) + "S";
            timerColor = kGold;
            detail = "ORDER GEAR  -  PRESS B";
        }
    } else if (roundBased) {
        header = "ROUND " + std::to_string(roundNumber_);

        if (bombDefusalMode && bomb.planted && !bomb.defused && bomb.active) {
            const int secs = static_cast<int>(std::ceil(
                std::max(0.0f, bomb.explodeTime - bomb.plantTime)));
            timerText = "BOMB " + std::to_string(secs);
            timerColor = (secs <= 5) ? kRed : glm::vec3(1.0f, 0.85f, 0.20f);
        } else {
            // The round clock counts down in both local and server play.
            const int totalSeconds =
                static_cast<int>(std::ceil(std::max(0.0f, roundTimeLeft)));
            char clock[16];
            snprintf(clock, sizeof(clock), "%02d:%02d",
                     totalSeconds / 60, totalSeconds % 60);
            timerText = clock;
            if (totalSeconds <= 10) {
                timerColor = kRed;
            }
        }

        const int roundTarget = matchRoundTarget();
        char scoreBuf[64];
        if (roundTarget > 0) {
            snprintf(scoreBuf, sizeof(scoreBuf), "A %d : %d B   FIRST TO %d",
                     teamAScore_, teamBScore_, roundTarget);
        } else {
            snprintf(scoreBuf, sizeof(scoreBuf), "A %d   :   %d B",
                     teamAScore_, teamBScore_);
        }
        detail = scoreBuf;
    } else {
        int totalSeconds = static_cast<int>(roundTime);
        char clock[16];
        snprintf(clock, sizeof(clock), "%02d:%02d",
                 totalSeconds / 60, totalSeconds % 60);
        const bool teamMode = (currentGameMode == TEAM_VS_TEAM);
        header = teamMode ? "TEAM DEATHMATCH" : "DEATHMATCH";
        timerText = clock;

        const int killTarget = matchKillTarget();
        if (teamMode) {
            char scoreBuf[64];
            if (killTarget > 0) {
                snprintf(scoreBuf, sizeof(scoreBuf), "A %d : %d B   FIRST TO %d",
                         teamAScore_, teamBScore_, killTarget);
            } else {
                snprintf(scoreBuf, sizeof(scoreBuf), "A %d   :   %d B",
                         teamAScore_, teamBScore_);
            }
            detail = scoreBuf;
        } else if (killTarget > 0) {
            detail = "YOUR KILLS " + std::to_string(kills_) + " / " +
                     std::to_string(killTarget);
        } else if (multiplayerMode) {
            detail = "PLAYERS " + std::to_string(std::max(1, playerCount));
        } else {
            detail = "SOLO PRACTICE";
        }
    }

    renderer.drawTextCentered(header, roundX + roundW * 0.5f, roundY + 6.0f, 0.38f);
    renderer.drawTextCenteredColored(timerText, roundX + roundW * 0.5f,
                                     roundY + 22.0f, 0.62f, timerColor,
                                     roundW - 20.0f);
    renderer.drawTextCenteredColored(detail, roundX + roundW * 0.5f,
                                     roundY + 50.0f, 0.34f, kLabel,
                                     roundW - 20.0f);

    if (undeadMode) {
        int drops = 0;
        for (const SupplyDrop& drop : supplyDrops)
            if (drop.active && !drop.delivered) ++drops;
        if (drops > 0) {
            const std::string dropText = "CARGO DROP INBOUND  x" +
                                         std::to_string(drops);
            renderer.drawTextCenteredColored(dropText, roundX + roundW * 0.5f,
                                             roundY + roundH + 8.0f, 0.30f,
                                             kGreen, roundW - 20.0f);
        }
    }

    if (undeadMode) renderUndeadWaveIntro();

    // ── Match result overlay ────────────────────────────────────────────────
    if (matchOver_) {
        const float w = 340.0f, h = 108.0f;
        const float cx = (left + right) * 0.5f;
        const float cy = (top + bottom) * 0.5f;
        panel(cx, cy, w, h, glm::vec3(0.035f, 0.04f, 0.055f));
        panel(cx, cy + h * 0.5f - 2.0f, w, 4.0f, kGold * 0.85f);

        std::string result = "MATCH OVER";
        if (matchWinner_ == 2) result = "YOU WIN";
        else if (matchWinner_ == 0) result = "TEAM A WINS";
        else if (matchWinner_ == 1) result = "TEAM B WINS";
        renderer.drawTextCenteredColored(result, cx, cy - h * 0.5f + 14.0f,
                                         0.78f, kGold, w - 24.0f);
        char score[64];
        if (currentGameMode == TEAM_VS_TEAM || currentGameMode == BOMB_DEFUSAL) {
            snprintf(score, sizeof(score), "A %d   :   %d B", teamAScore_, teamBScore_);
        } else {
            snprintf(score, sizeof(score), "YOUR KILLS: %d", kills_);
        }
        renderer.drawTextCenteredColored(score, cx, cy - 4.0f, 0.40f,
                                         glm::vec3(0.88f), w - 24.0f);
        const char* hint = isConnectedToServer() ? "ESC: RETURN TO MENU"
                                                 : "ENTER: NEW MATCH";
        renderer.drawTextCenteredColored(hint, cx,
                                         cy + h * 0.5f - 30.0f, 0.34f,
                                         glm::vec3(0.72f, 0.76f, 0.82f), w - 24.0f);
    }
}

void Game::renderUndeadWaveIntro() {
    if (!window || !isUndeadMode() || undeadWaveIntroTimer_ <= 0.0f ||
        undeadIntroKinds_.empty()) {
        return;
    }
    UIHelpers::setProjection(renderer, window);
    const UIHelpers::UIBounds b = UIHelpers::getBounds(window);

    auto panel = [&](float cx, float cy, float w, float h, const glm::vec3& color) {
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(cx, cy, 0.0f));
        m = glm::scale(m, glm::vec3(w, h, 1.0f));
        renderer.drawColoredQuad(m, color);
    };

    const glm::vec3 kPanel(0.045f, 0.055f, 0.070f);
    const glm::vec3 kRow(0.070f, 0.085f, 0.105f);
    const glm::vec3 kPanelLine(0.12f, 0.14f, 0.17f);
    const glm::vec3 kLabel(0.72f, 0.76f, 0.82f);
    const glm::vec3 kGold(1.0f, 0.82f, 0.30f);

    const float x = b.left + 14.0f;
    const float y = b.top + (activeUndeadBoss() ? 76.0f : 12.0f);
    const float panelW = 236.0f;
    const float portraitW = 46.0f;
    const float pad = 8.0f;
    const float descScale = 0.19f;
    const float lineStep = 10.5f;
    const float textX = x + pad + portraitW + pad;
    const float descW = panelW - portraitW - pad * 3.0f;

    struct IntroRow {
        undead::Kind kind;
        std::vector<std::string> lines;
        float height = 50.0f;
    };
    std::vector<IntroRow> rows;
    rows.reserve(undeadIntroKinds_.size());

    auto wrap = [&](const std::string& text, float maxWidth) {
        std::vector<std::string> lines;
        std::string line;
        size_t pos = 0;
        while (pos < text.size()) {
            size_t next = text.find(' ', pos);
            const std::string word = text.substr(
                pos, next == std::string::npos ? std::string::npos : next - pos);
            const std::string candidate = line.empty() ? word : line + " " + word;
            if (!line.empty() &&
                renderer.getTextWidth(candidate, descScale) > maxWidth) {
                lines.push_back(line);
                line = word;
            } else {
                line = candidate;
            }
            if (next == std::string::npos) break;
            pos = next + 1;
        }
        if (!line.empty()) lines.push_back(line);
        return lines;
    };

    float rowsHeight = 0.0f;
    for (undead::Kind kind : undeadIntroKinds_) {
        IntroRow row;
        row.kind = kind;
        row.lines = wrap(undeadShortDescription(kind), descW);
        row.height = std::max(50.0f,
                              18.0f + static_cast<float>(row.lines.size()) * lineStep + 6.0f);
        rowsHeight += row.height + 4.0f;
        rows.push_back(std::move(row));
    }
    const float headerH = 24.0f;
    const float panelH = headerH + rowsHeight + 6.0f;

    panel(x + panelW * 0.5f, y + panelH * 0.5f, panelW, panelH, kPanel);
    panel(x + 1.0f, y + panelH * 0.5f, 2.0f, panelH - 10.0f, kGold);
    panel(x + panelW * 0.5f, y + 1.0f, panelW, 2.0f, kPanelLine);
    renderer.drawTextColored("NEW UNDEAD THIS WAVE", x + pad + 2.0f, y + 6.0f,
                             0.27f, kGold);

    float rowY = y + headerH;
    for (const IntroRow& row : rows) {
        panel(x + panelW * 0.5f, rowY + row.height * 0.5f,
              panelW - 14.0f, row.height, kRow);
        const float portraitCx = x + pad + portraitW * 0.5f;
        const float portraitCy = rowY + row.height * 0.5f;
        drawUndeadPortrait(renderer, portraitCx, portraitCy, row.kind);

        const undead::Def& def = undead::def(row.kind);
        const glm::vec3 nameColor = glm::clamp(
            glm::vec3(def.r, def.g, def.b) * 1.5f + glm::vec3(0.30f),
            0.0f, 1.0f);
        renderer.drawTextColored(undead::name(row.kind), textX, rowY + 4.0f,
                                 0.25f, nameColor);
        float lineY = rowY + 17.0f;
        for (const std::string& line : row.lines) {
            renderer.drawTextColored(line, textX, lineY, descScale, kLabel);
            lineY += lineStep;
        }
        rowY += row.height + 4.0f;
    }
}

// ---------------------------------------------------------------------------
// First-person weapon viewmodel
// ---------------------------------------------------------------------------
void Game::updateWeaponViewmodel(float deltaTime) {
    if (deltaTime <= 0.0f) return;

    // Recoil kicks up immediately and settles over a fraction of a second.
    if (weaponRecoil_ > 0.0f) {
        weaponRecoil_ = std::max(0.0f, weaponRecoil_ - deltaTime * 7.0f);
    }
    // Switching weapons lowers the old gun and raises the new one.
    if (weaponSwitch_ > 0.0f) {
        weaponSwitch_ = std::max(0.0f, weaponSwitch_ - deltaTime * 4.5f);
    }
    // Inspect animation runs on its own clock and returns the gun to rest.
    if (weaponInspect_ > 0.0f) {
        weaponInspect_ = std::max(0.0f, weaponInspect_ - deltaTime);
    }
    // Knife slash runs on its own clock as well.
    if (meleeLight_ > 0.0f) {
        meleeLight_ = std::max(0.0f, meleeLight_ - deltaTime);
    }
    // Knife stab (right mouse) is slower and has its own clock.
    if (meleeHeavy_ > 0.0f) {
        meleeHeavy_ = std::max(0.0f, meleeHeavy_ - deltaTime);
    }

    // Walk bob follows the actual horizontal speed, and only while grounded.
    const float speed = std::sqrt(playerVelocity.x * playerVelocity.x +
                                  playerVelocity.z * playerVelocity.z);
    const bool movingOnGround = !spectatorMode && !isDead && speed > 0.15f && isOnGround();
    const float bobTarget = movingOnGround ? std::min(1.0f, speed / 5.0f) : 0.0f;
    weaponBobAmount_ += (bobTarget - weaponBobAmount_) *
                        std::min(1.0f, deltaTime * 8.0f);
    if (weaponBobAmount_ > 0.01f) {
        weaponBobTime_ += deltaTime * std::max(0.8f, speed) * 1.7f;
    }

    // Look sway: a small lag opposite to the mouse movement. Wrapping the yaw
    // delta keeps a turn across the ±180° seam from snapping the gun sideways.
    float dyaw = camera.Yaw - lastViewYaw_;
    while (dyaw > 180.0f) dyaw -= 360.0f;
    while (dyaw < -180.0f) dyaw += 360.0f;
    const float dpitch = camera.Pitch - lastViewPitch_;

    const float swayTargetX = glm::clamp(-dyaw * 0.010f, -0.045f, 0.045f);
    const float swayTargetY = glm::clamp(dpitch * 0.006f, -0.030f, 0.030f);
    const float swayBlend = std::min(1.0f, deltaTime * 10.0f);
    weaponSwayX_ += (swayTargetX - weaponSwayX_) * swayBlend;
    weaponSwayY_ += (swayTargetY - weaponSwayY_) * swayBlend;

    lastViewYaw_ = camera.Yaw;
    lastViewPitch_ = camera.Pitch;

    // A swap that just started gets one mechanical reload sound. Automatic
    // (empty-mag) reloads take the same path, so the audio always matches the
    // animation and the blocked trigger.
    if (currentWeaponInstance) {
        const bool reloadingNow = currentWeaponInstance->isReloading();
        if (reloadingNow && !weaponWasReloading_) {
            playSoundEffect("reload",
                            playerPos + glm::vec3(0.0f, currentEyeHeight(), 0.0f),
                            0.7f);
        }
        weaponWasReloading_ = reloadingNow;
    } else {
        weaponWasReloading_ = false;
    }
}

void Game::renderWeaponViewmodel() {
    if (!window || spectatorMode || isDead || !currentWeaponInstance) return;

    int fbW = 800, fbH = 600;
    glfwGetFramebufferSize(window, &fbW, &fbH);
    if (fbW <= 0) fbW = 800;
    if (fbH <= 0) fbH = 600;
    const float aspect = static_cast<float>(fbW) / static_cast<float>(fbH);

    // The weapon is submitted directly in view space (camera at the origin,
    // looking down -Z), so the view matrix is the identity: the gun stays
    // glued to the eye no matter where the player looks. A slightly wider FOV
    // than the world keeps it from filling the screen.
    const glm::mat4 view = glm::mat4(1.0f);
    const glm::mat4 projection = glm::perspective(glm::radians(58.0f), aspect, 0.01f, 10.0f);
    renderer.setViewmodelCamera(view, projection);

    // Animation: bob, look sway, recoil and weapon-switch drop.
    const float bobX = std::sin(weaponBobTime_) * 0.012f * weaponBobAmount_;
    const float bobY = -std::abs(std::cos(weaponBobTime_)) * 0.012f * weaponBobAmount_;

    // Inspect: lift the gun towards the centre of the screen, turn it to show
    // the side and tilt the muzzle up, then settle back to the rest pose.
    // The envelope is zero at both ends, so the animation blends seamlessly
    // with bob/sway/recoil and never leaves the weapon displaced.
    const float inspectP = weaponInspect_ > 0.0f
                               ? 1.0f - weaponInspect_ / kWeaponInspectDuration
                               : 0.0f;
    const float inspectEnv = std::sin(3.14159265358979f *
                                      glm::clamp(inspectP, 0.0f, 1.0f));

    // Melee: the light attack is a short cut/chop, the heavy attack is a
    // slower thrust/overhead. Both envelopes are zero at the ends, so the
    // weapon returns to the idle pose without snapping.
    float lightEnv = 0.0f;
    float heavyEnv = 0.0f;
    if (isMeleeWeapon(currentWeapon)) {
        if (meleeLight_ > 0.0f) {
            const float p = glm::clamp(1.0f - meleeLight_ / kMeleeLightDuration, 0.0f, 1.0f);
            lightEnv = std::sin(3.14159265358979f * p);
        }
        if (meleeHeavy_ > 0.0f) {
            const float p = glm::clamp(1.0f - meleeHeavy_ / kMeleeHeavyDuration, 0.0f, 1.0f);
            heavyEnv = std::sin(3.14159265358979f * p);
        }
    }

    // Reload: the gun rises and tilts so the magwell is clear of the HUD,
    // while the magazine itself drops out and a fresh one slides back in.
    // The envelope is zero at both ends so it blends with bob/sway/recoil.
    float reloadEnv = 0.0f;
    float reloadDrop = 0.0f;
    if (currentWeaponInstance && currentWeaponInstance->isReloading()) {
        const float p = currentWeaponInstance->reloadProgress();
        reloadEnv = std::sin(3.14159265358979f * glm::clamp(p, 0.0f, 1.0f));
        const float out = glm::smoothstep(0.04f, 0.34f, p);
        const float back = glm::smoothstep(0.62f, 0.94f, p);
        reloadDrop = glm::clamp(out - back, 0.0f, 1.0f);
    }

    // Per-weapon melee idle/attack angles and forward travel.
    float idlePitch = 60.0f;
    float lightPitch = -46.0f, lightYaw = -9.0f, lightRoll = 6.0f, lightPush = 0.14f;
    float heavyPitch = -60.0f, heavyYaw = 0.0f, heavyRoll = 5.0f, heavyPush = 0.33f;
    if (currentWeapon == BATTLE_AXE) {
        idlePitch = 55.0f;
        lightPitch = -62.0f; lightYaw = -18.0f; lightRoll = 10.0f; lightPush = 0.10f;
        heavyPitch = -88.0f; heavyYaw = 0.0f;   heavyRoll = 4.0f;  heavyPush = 0.08f;
    } else if (currentWeapon == MACE) {
        idlePitch = 58.0f;
        lightPitch = -55.0f; lightYaw = -12.0f; lightRoll = 8.0f; lightPush = 0.10f;
        heavyPitch = -82.0f; heavyYaw = 0.0f;   heavyRoll = 3.0f; heavyPush = 0.08f;
    } else if (currentWeapon == LUNGE_MINE) {
        idlePitch = 32.0f;
        lightPitch = -32.0f; lightYaw = 0.0f; lightRoll = 0.0f; lightPush = 0.26f;
        heavyPitch = -32.0f; heavyYaw = 0.0f; heavyRoll = 0.0f; heavyPush = 0.30f;
    } else if (currentWeapon == SHIELD) {
        // Keep the shield upright facing the camera; kick = forward shove.
        idlePitch = 0.0f;
        lightPitch = -6.0f; lightYaw = 0.0f; lightRoll = 0.0f; lightPush = 0.16f;
        heavyPitch = -6.0f; heavyYaw = 0.0f; heavyRoll = 0.0f; heavyPush = 0.22f;
    }

    // The gun sits in the lower-right quadrant but above the weapon HUD panel,
    // so both stay readable. The slight inward yaw shows the side of the model
    // instead of looking straight down the barrel.
    glm::vec3 base(
        0.23f + bobX + weaponSwayX_ - inspectEnv * 0.175f - lightEnv * 0.02f,
        -0.02f + bobY + weaponSwayY_ - weaponSwitch_ * 0.18f + inspectEnv * 0.075f
            - lightEnv * 0.05f + heavyEnv * 0.01f + reloadEnv * 0.060f,
        -0.64f + weaponRecoil_ * 0.07f + inspectEnv * 0.075f
            - lightEnv * lightPush - heavyEnv * heavyPush + reloadEnv * 0.035f);
    const bool shieldViewmodel = currentWeapon == SHIELD;
    if (shieldViewmodel) {
        // Hold the riot shield centered so the peek slit sits over the
        // crosshair and the plate fills most of the screen.
        base = glm::vec3(0.0f + bobX + weaponSwayX_ + lightEnv * 0.030f,
                         -0.019f + bobY + weaponSwayY_ - weaponSwitch_ * 0.20f +
                             heavyEnv * 0.02f,
                         -0.42f + weaponRecoil_ * 0.02f - lightEnv * 0.10f -
                             heavyEnv * 0.14f);
    }

    glm::mat4 model = glm::translate(glm::mat4(1.0f), base);
    model = glm::rotate(model,
                        glm::radians(shieldViewmodel ? 0.0f
                                                     : 18.0f + inspectEnv * 105.0f),
                        glm::vec3(0.0f, 1.0f, 0.0f));
    model = glm::rotate(model,
                        glm::radians(weaponRecoil_ * 8.0f - inspectEnv * 10.0f -
                                     reloadEnv * 18.0f),
                        glm::vec3(1.0f, 0.0f, 0.0f));
    model = glm::rotate(model,
                        glm::radians(weaponRecoil_ * 2.5f + inspectEnv * 20.0f -
                                     reloadEnv * 10.0f),
                        glm::vec3(0.0f, 0.0f, 1.0f));
    model = glm::rotate(model, glm::radians(reloadEnv * 14.0f),
                        glm::vec3(0.0f, 1.0f, 0.0f));
    if (isMeleeWeapon(currentWeapon)) {
        // Idle: upright, lightly angled forward. Firearms never get here.
        model = glm::rotate(model, glm::radians(idlePitch), glm::vec3(1.0f, 0.0f, 0.0f));
        // Light attack.
        model = glm::rotate(model, glm::radians(lightPitch * lightEnv),
                            glm::vec3(1.0f, 0.0f, 0.0f));
        model = glm::rotate(model, glm::radians(lightYaw * lightEnv),
                            glm::vec3(0.0f, 1.0f, 0.0f));
        model = glm::rotate(model, glm::radians(lightRoll * lightEnv),
                            glm::vec3(0.0f, 0.0f, 1.0f));
        // Heavy attack.
        model = glm::rotate(model, glm::radians(heavyPitch * heavyEnv),
                            glm::vec3(1.0f, 0.0f, 0.0f));
        model = glm::rotate(model, glm::radians(heavyYaw * heavyEnv),
                            glm::vec3(0.0f, 1.0f, 0.0f));
        model = glm::rotate(model, glm::radians(heavyRoll * heavyEnv),
                            glm::vec3(0.0f, 0.0f, 1.0f));
    }
    // The model is authored roughly at world scale; shrink it as a whole so it
    // reads as a held first-person weapon instead of a wall-sized prop. It
    // grows slightly while being inspected so the details are readable.
    model = glm::scale(model, glm::vec3(0.55f + inspectEnv * 0.08f));

    // Add one box in weapon-local coordinates. `rotation` is applied around the
    // part's own centre (grips/stock angles).
    auto add = [&](const glm::vec3& center, const glm::vec3& size,
                   const glm::vec3& color, const glm::vec3& rotation = glm::vec3(0.0f)) {
        glm::mat4 local = glm::translate(model, center);
        if (rotation.x != 0.0f) local = glm::rotate(local, glm::radians(rotation.x), glm::vec3(1, 0, 0));
        if (rotation.y != 0.0f) local = glm::rotate(local, glm::radians(rotation.y), glm::vec3(0, 1, 0));
        if (rotation.z != 0.0f) local = glm::rotate(local, glm::radians(rotation.z), glm::vec3(0, 0, 1));
        const glm::vec3 ax = glm::vec3(local[0]) * size.x;
        const glm::vec3 ay = glm::vec3(local[1]) * size.y;
        const glm::vec3 az = glm::vec3(local[2]) * size.z;
        renderer.submitViewBoxOriented(glm::vec3(local[3]), ax, ay, az, color);
    };

    // Hands / sleeve are shared by every weapon so the gun is actually held.
    // A dark glove reads better than a large skin-coloured block at this scale.
    const glm::vec3 glove(0.32f, 0.26f, 0.20f);
    const glm::vec3 sleeve(0.16f, 0.21f, 0.17f);
    auto addHands = [&](bool longArm) {
        add(glm::vec3(0.040f, -0.095f, 0.030f), glm::vec3(0.085f, 0.115f, 0.105f),
            glove, glm::vec3(-12.0f, 0.0f, -4.0f));
        // Fingers curling around the front of the grip.
        add(glm::vec3(-0.012f, -0.070f, 0.005f), glm::vec3(0.034f, 0.055f, 0.075f),
            glove, glm::vec3(-18.0f, 0.0f, 0.0f));
        add(glm::vec3(0.060f, longArm ? -0.170f : -0.160f, 0.105f),
            glm::vec3(0.115f, 0.110f, longArm ? 0.20f : 0.15f),
            sleeve, glm::vec3(-8.0f, 0.0f, -3.0f));
    };

    const int weaponIndex = static_cast<int>(currentWeapon);
    // The pro pistol shares the starter pistol's viewmodel asset.
    const int modelIndex = (currentWeapon == PRO_PISTOL) ? 0 : weaponIndex;
    const bool useModel = modelIndex >= 0 && modelIndex < weapon_defs::kWeaponCount &&
                          weaponModels_[modelIndex] &&
                          weaponModels_[modelIndex]->isLoaded();

    if (useModel) {
        GltfInstance& instance = weaponModelAnims_[modelIndex];
        // Most weapon assets are static. The gatling asset carries a "Spin"
        // node clip for its barrel cluster; drive it from the same accumulated
        // angle as the procedural fallback so wind-up/down is unchanged.
        bool spinPosed = false;
        if (currentWeapon == GATLING_GUN) {
            const int spinClip =
                weaponModels_[modelIndex]->findAnimation("Spin");
            if (spinClip >= 0) {
                const float duration =
                    weaponModels_[modelIndex]->animationDuration(spinClip);
                if (duration > 1.0e-5f) {
                    const float turns =
                        gatlingSpinAngle_ / (2.0f * 3.14159265f);
                    instance.setPose(spinClip,
                                     (turns - std::floor(turns)) * duration,
                                     1.0f);
                    spinPosed = true;
                }
            }
        }
        if (!spinPosed) instance.setPose(-1, 0.0f, 0.0f);
        instance.update();
        renderer.submitViewModelModel(weaponModels_[modelIndex].get(), &instance, model);

        // The weapon asset is the gun only (no hands/arms); only the muzzle
        // flash is dynamic.
        switch (currentWeapon) {
            case PISTOL:
            case PRO_PISTOL:
                if (weaponRecoil_ > 0.40f) {
                    add(glm::vec3(0.0f, 0.025f, -0.43f), glm::vec3(0.10f, 0.10f, 0.12f),
                        glm::vec3(1.0f, 0.78f, 0.22f));
                }
                break;
            case PUMP_SHOTGUN:
                if (weaponRecoil_ > 0.55f) {
                    add(glm::vec3(0.0f, 0.030f, -0.66f), glm::vec3(0.14f, 0.14f, 0.16f),
                        glm::vec3(1.0f, 0.72f, 0.16f));
                }
                break;
            case SNIPER:
                if (weaponRecoil_ > 0.55f) {
                    add(glm::vec3(0.0f, 0.030f, -0.98f), glm::vec3(0.16f, 0.16f, 0.20f),
                        glm::vec3(1.0f, 0.72f, 0.16f));
                }
                break;
            case GATLING_GUN: {
                // The barrels come from the model's "Spin" clip. If the clip
                // is missing, the model stays static (a warning is printed at
                // load time) instead of drawing an overlaid fallback.
                if (weaponRecoil_ > 0.30f) {
                    add(glm::vec3(0.0f, 0.02f, -0.86f), glm::vec3(0.10f, 0.10f, 0.10f),
                        glm::vec3(1.0f, 0.72f, 0.16f));
                }
                break;
            }
            case FLAMETHROWER: {
                // A short bright burn at the nozzle while the jet is flowing.
                if (weaponRecoil_ > 0.035f) {
                    const float pulse = 0.75f + 0.25f * std::sin(
                        weaponBobTime_ * 18.0f + static_cast<float>(std::rand() % 100));
                    add(glm::vec3(0.0f, 0.025f, -0.94f),
                        glm::vec3(0.085f * pulse, 0.085f * pulse, 0.30f),
                        glm::vec3(1.0f, 0.42f, 0.06f));
                    add(glm::vec3(0.0f, 0.025f, -1.02f),
                        glm::vec3(0.045f, 0.045f, 0.16f),
                        glm::vec3(1.0f, 0.88f, 0.45f));
                }
                break;
            }
            default:
                break;
        }
    } else {
    // Fallback: the original procedural viewmodel, used when an asset is
    // missing or fails to load.
    switch (currentWeapon) {
        case PISTOL:
        case PRO_PISTOL: {
            const glm::vec3 metal(0.40f, 0.42f, 0.46f);
            const glm::vec3 dark(0.20f, 0.20f, 0.22f);
            add(glm::vec3(0.0f, 0.025f, -0.16f), glm::vec3(0.075f, 0.065f, 0.36f), metal);
            add(glm::vec3(0.0f, -0.015f, -0.05f), glm::vec3(0.070f, 0.045f, 0.20f), dark);
            add(glm::vec3(0.0f, 0.025f, -0.365f), glm::vec3(0.040f, 0.040f, 0.070f), dark);
            add(glm::vec3(0.0f, -0.100f, 0.035f), glm::vec3(0.078f, 0.180f, 0.090f),
                glm::vec3(0.24f, 0.20f, 0.14f), glm::vec3(-12.0f, 0.0f, 0.0f));
            add(glm::vec3(0.0f, -0.105f, 0.040f), glm::vec3(0.060f, 0.115f, 0.055f),
                glm::vec3(0.42f, 0.29f, 0.15f), glm::vec3(-12.0f, 0.0f, 0.0f));
            add(glm::vec3(0.0f, 0.070f, -0.315f), glm::vec3(0.014f, 0.020f, 0.022f),
                glm::vec3(0.62f));
            add(glm::vec3(0.0f, 0.070f, 0.005f), glm::vec3(0.050f, 0.018f, 0.020f),
                glm::vec3(0.50f));
            add(glm::vec3(0.0f, 0.060f, 0.060f), glm::vec3(0.028f, 0.035f, 0.028f), dark);
            // Trigger guard.
            add(glm::vec3(0.0f, -0.050f, -0.020f), glm::vec3(0.055f, 0.012f, 0.095f), dark);
            add(glm::vec3(0.0f, -0.072f, -0.065f), glm::vec3(0.050f, 0.032f, 0.012f), dark);
            addHands(false);
            if (weaponRecoil_ > 0.40f) {
                add(glm::vec3(0.0f, 0.025f, -0.43f), glm::vec3(0.10f, 0.10f, 0.12f),
                    glm::vec3(1.0f, 0.78f, 0.22f));
            }
            break;
        }
        case PUMP_SHOTGUN: {
            const glm::vec3 metal(0.22f, 0.23f, 0.25f);
            const glm::vec3 dark(0.10f, 0.10f, 0.11f);
            const glm::vec3 wood(0.38f, 0.23f, 0.12f);
            add(glm::vec3(0.0f, 0.030f, -0.31f), glm::vec3(0.055f, 0.055f, 0.62f), metal);
            add(glm::vec3(0.0f, -0.005f, -0.28f), glm::vec3(0.045f, 0.045f, 0.52f), dark);
            add(glm::vec3(0.0f, 0.020f, -0.02f), glm::vec3(0.090f, 0.090f, 0.28f), metal);
            add(glm::vec3(0.0f, 0.000f, -0.20f), glm::vec3(0.100f, 0.075f, 0.20f), wood);
            add(glm::vec3(0.0f, -0.020f, 0.160f), glm::vec3(0.085f, 0.120f, 0.30f),
                wood, glm::vec3(8.0f, 0.0f, 0.0f));
            add(glm::vec3(0.0f, -0.100f, 0.030f), glm::vec3(0.070f, 0.160f, 0.090f),
                wood, glm::vec3(-12.0f, 0.0f, 0.0f));
            add(glm::vec3(0.052f, 0.030f, -0.04f), glm::vec3(0.010f, 0.030f, 0.10f), dark);
            add(glm::vec3(0.0f, 0.065f, -0.590f), glm::vec3(0.018f, 0.018f, 0.018f),
                glm::vec3(1.0f, 0.80f, 0.20f));
            add(glm::vec3(0.0f, -0.050f, -0.010f), glm::vec3(0.055f, 0.012f, 0.095f), dark);
            add(glm::vec3(0.0f, -0.072f, -0.055f), glm::vec3(0.050f, 0.032f, 0.012f), dark);
            addHands(true);
            if (weaponRecoil_ > 0.55f) {
                add(glm::vec3(0.0f, 0.030f, -0.66f), glm::vec3(0.14f, 0.14f, 0.16f),
                    glm::vec3(1.0f, 0.72f, 0.16f));
            }
            break;
        }
        case SNIPER: {
            const glm::vec3 metal(0.22f, 0.24f, 0.26f);
            const glm::vec3 dark(0.09f, 0.10f, 0.11f);
            const glm::vec3 stock(0.17f, 0.20f, 0.16f);
            // Long barrel + receiver + bolt handle.
            add(glm::vec3(0.0f, 0.030f, -0.52f), glm::vec3(0.042f, 0.042f, 0.86f), metal);
            add(glm::vec3(0.0f, 0.020f, -0.24f), glm::vec3(0.075f, 0.075f, 0.44f), dark);
            add(glm::vec3(0.058f, 0.035f, -0.10f), glm::vec3(0.055f, 0.022f, 0.022f), metal);
            // Scope tube with front objective and rear eyepiece.
            add(glm::vec3(0.0f, 0.105f, -0.23f), glm::vec3(0.070f, 0.070f, 0.30f), dark);
            add(glm::vec3(0.0f, 0.105f, -0.39f), glm::vec3(0.090f, 0.090f, 0.055f), metal);
            add(glm::vec3(0.0f, 0.105f, -0.07f), glm::vec3(0.080f, 0.080f, 0.055f), metal);
            // Scope mounts.
            add(glm::vec3(0.0f, 0.065f, -0.15f), glm::vec3(0.028f, 0.050f, 0.028f), metal);
            add(glm::vec3(0.0f, 0.065f, -0.31f), glm::vec3(0.028f, 0.050f, 0.028f), metal);
            // Stock and grip.
            add(glm::vec3(0.0f, -0.005f, 0.175f), glm::vec3(0.085f, 0.115f, 0.34f),
                stock, glm::vec3(7.0f, 0.0f, 0.0f));
            add(glm::vec3(0.0f, -0.100f, 0.035f), glm::vec3(0.070f, 0.160f, 0.090f),
                dark, glm::vec3(-12.0f, 0.0f, 0.0f));
            // Bipod hint under the barrel.
            add(glm::vec3(-0.030f, -0.075f, -0.49f), glm::vec3(0.016f, 0.095f, 0.016f),
                dark, glm::vec3(0.0f, 0.0f, 18.0f));
            add(glm::vec3(0.030f, -0.075f, -0.49f), glm::vec3(0.016f, 0.095f, 0.016f),
                dark, glm::vec3(0.0f, 0.0f, -18.0f));
            addHands(true);
            if (weaponRecoil_ > 0.55f) {
                add(glm::vec3(0.0f, 0.030f, -0.98f), glm::vec3(0.16f, 0.16f, 0.20f),
                    glm::vec3(1.0f, 0.72f, 0.16f));
            }
            break;
        }
        case GRENADE: {
            add(glm::vec3(0.0f, -0.010f, -0.060f), glm::vec3(0.100f, 0.130f, 0.100f),
                glm::vec3(0.20f, 0.35f, 0.15f));
            add(glm::vec3(0.0f, 0.070f, -0.060f), glm::vec3(0.060f, 0.035f, 0.060f),
                glm::vec3(0.35f, 0.36f, 0.38f));
            add(glm::vec3(0.045f, 0.045f, -0.060f), glm::vec3(0.018f, 0.018f, 0.090f),
                glm::vec3(0.55f, 0.56f, 0.58f));
            add(glm::vec3(0.078f, 0.055f, -0.060f), glm::vec3(0.014f, 0.014f, 0.060f),
                glm::vec3(0.62f));
            add(glm::vec3(0.040f, 0.055f, -0.010f), glm::vec3(0.030f, 0.012f, 0.012f),
                glm::vec3(0.62f));
            // No hands: throwables are held at the side, not aimed.
            break;
        }
        case FLASHBANG: {
            add(glm::vec3(0.0f, -0.010f, -0.060f), glm::vec3(0.075f, 0.140f, 0.075f),
                glm::vec3(0.58f, 0.59f, 0.62f));
            add(glm::vec3(0.0f, 0.015f, -0.060f), glm::vec3(0.080f, 0.022f, 0.080f),
                glm::vec3(0.25f, 0.26f, 0.28f));
            add(glm::vec3(0.0f, -0.040f, -0.060f), glm::vec3(0.080f, 0.018f, 0.080f),
                glm::vec3(0.25f, 0.26f, 0.28f));
            add(glm::vec3(0.0f, 0.078f, -0.060f), glm::vec3(0.040f, 0.040f, 0.040f),
                glm::vec3(0.35f, 0.36f, 0.38f));
            add(glm::vec3(0.045f, 0.052f, -0.060f), glm::vec3(0.016f, 0.016f, 0.085f),
                glm::vec3(0.55f));
            add(glm::vec3(0.075f, 0.062f, -0.060f), glm::vec3(0.013f, 0.013f, 0.055f),
                glm::vec3(0.62f));
            // No hands: throwables are held at the side, not aimed.
            break;
        }
        case SMOKE_GRENADE: {
            // Grey smoke tin with a white band and a dark pull ring.
            add(glm::vec3(0.0f, -0.010f, -0.060f), glm::vec3(0.085f, 0.145f, 0.085f),
                glm::vec3(0.46f, 0.48f, 0.50f));
            add(glm::vec3(0.0f, 0.010f, -0.060f), glm::vec3(0.090f, 0.030f, 0.090f),
                glm::vec3(0.88f, 0.89f, 0.91f));
            add(glm::vec3(0.0f, -0.048f, -0.060f), glm::vec3(0.090f, 0.020f, 0.090f),
                glm::vec3(0.20f, 0.21f, 0.22f));
            add(glm::vec3(0.0f, 0.080f, -0.060f), glm::vec3(0.045f, 0.035f, 0.045f),
                glm::vec3(0.25f, 0.26f, 0.28f));
            add(glm::vec3(0.048f, 0.052f, -0.060f), glm::vec3(0.016f, 0.016f, 0.085f),
                glm::vec3(0.62f));
            // No hands: throwables are held at the side, not aimed.
            break;
        }
        case KNIFE: {
            const glm::vec3 steel(0.66f, 0.69f, 0.74f);
            const glm::vec3 grip(0.12f, 0.11f, 0.10f);
            // Deliberately simple: one rectangular handle and one thinner,
            // longer rectangular blade. No hands, guard or pommel.
            add(glm::vec3(0.0f, -0.010f, 0.020f),
                glm::vec3(0.055f, 0.060f, 0.20f), grip);
            add(glm::vec3(0.0f, 0.010f, -0.315f),
                glm::vec3(0.028f, 0.080f, 0.47f), steel);
            break;
        }
        case BATTLE_AXE: {
            const glm::vec3 wood(0.42f, 0.27f, 0.14f);
            const glm::vec3 steel(0.66f, 0.69f, 0.75f);
            // One rectangular prism as the stick.
            add(glm::vec3(0.0f, -0.010f, 0.030f),
                glm::vec3(0.042f, 0.042f, 0.62f), wood);
            // One thin blade, turned 90 degrees around the handle and running
            // longer along it (a single piece, no separate edge strip).
            add(glm::vec3(0.0f, 0.000f, -0.290f),
                glm::vec3(0.022f, 0.210f, 0.340f), steel);
            break;
        }
        case MACE: {
            const glm::vec3 shaft(0.20f, 0.19f, 0.18f);
            const glm::vec3 steel(0.45f, 0.47f, 0.50f);
            const glm::vec3 spike(0.58f, 0.60f, 0.64f);
            // Handle, a heavy head, and four short spikes.
            add(glm::vec3(0.0f, -0.010f, 0.030f),
                glm::vec3(0.040f, 0.040f, 0.58f), shaft);
            add(glm::vec3(0.0f, 0.010f, -0.320f),
                glm::vec3(0.14f, 0.14f, 0.14f), steel);
            add(glm::vec3(0.0f, 0.010f, -0.425f), glm::vec3(0.055f, 0.055f, 0.07f), spike);
            add(glm::vec3(0.0f, 0.010f, -0.215f), glm::vec3(0.055f, 0.055f, 0.06f), spike);
            add(glm::vec3(0.095f, 0.010f, -0.320f), glm::vec3(0.07f, 0.055f, 0.055f), spike);
            add(glm::vec3(-0.095f, 0.010f, -0.320f), glm::vec3(0.07f, 0.055f, 0.055f), spike);
            break;
        }
        case LUNGE_MINE: {
            const glm::vec3 rod(0.30f, 0.30f, 0.32f);
            const glm::vec3 charge(0.55f, 0.16f, 0.12f);
            const glm::vec3 nose(0.14f, 0.14f, 0.15f);
            // A stick with a shaped charge on the front.
            add(glm::vec3(0.0f, -0.010f, 0.040f),
                glm::vec3(0.036f, 0.036f, 0.58f), rod);
            add(glm::vec3(0.0f, 0.010f, -0.320f),
                glm::vec3(0.15f, 0.15f, 0.18f), charge);
            add(glm::vec3(0.0f, 0.010f, -0.440f),
                glm::vec3(0.10f, 0.10f, 0.08f), nose);
            break;
        }
        case SHIELD: {
            const glm::vec3 steel(0.44f, 0.48f, 0.53f);
            const glm::vec3 panel(0.36f, 0.40f, 0.45f);
            const glm::vec3 frame(0.19f, 0.22f, 0.26f);
            const glm::vec3 dark(0.11f, 0.13f, 0.15f);
            const uint16_t up = currentWeaponInstance
                                    ? currentWeaponInstance->getUpgrades()
                                    : weapon_defs::UPG_NONE;
            const bool shield_blocked = shieldBlockFlash_ > 0.05f;
            const float shield_flash_anim = shieldFlashAnim_;
            const float shield_block_flash = shieldBlockFlash_;
            // Large riot shield covering most of the view, with a narrow open
            // horizontal peek slit at the crosshair (x +/-0.24, y 0..0.07).
            add(glm::vec3(0.0f, -0.325f, -0.55f),
                glm::vec3(1.45f, 0.65f, 0.055f), steel);
            add(glm::vec3(0.0f, 0.36f, -0.55f),
                glm::vec3(1.45f, 0.58f, 0.055f), steel);
            add(glm::vec3(-0.4825f, 0.035f, -0.55f),
                glm::vec3(0.485f, 0.07f, 0.055f), steel);
            add(glm::vec3(0.4825f, 0.035f, -0.55f),
                glm::vec3(0.485f, 0.07f, 0.055f), steel);

            // Inset panels on the front face (slightly darker, closer to the
            // camera than the base plate so they read as armour plating).
            add(glm::vec3(0.0f, -0.315f, -0.516f),
                glm::vec3(1.18f, 0.48f, 0.014f), panel);
            add(glm::vec3(0.0f, 0.36f, -0.516f),
                glm::vec3(1.18f, 0.40f, 0.014f), panel);

            // Reinforced rim framing the peek slit.
            add(glm::vec3(0.0f, -0.012f, -0.510f),
                glm::vec3(0.58f, 0.034f, 0.024f), frame);
            add(glm::vec3(0.0f, 0.082f, -0.510f),
                glm::vec3(0.58f, 0.034f, 0.024f), frame);
            add(glm::vec3(-0.262f, 0.035f, -0.510f),
                glm::vec3(0.036f, 0.13f, 0.024f), frame);
            add(glm::vec3(0.262f, 0.035f, -0.510f),
                glm::vec3(0.036f, 0.13f, 0.024f), frame);

            // Outer rim and reinforcement bands so the plate reads as a shield.
            add(glm::vec3(-0.695f, 0.0f, -0.510f),
                glm::vec3(0.06f, 1.28f, 0.034f), frame);
            add(glm::vec3(0.695f, 0.0f, -0.510f),
                glm::vec3(0.06f, 1.28f, 0.034f), frame);
            add(glm::vec3(0.0f, -0.615f, -0.510f),
                glm::vec3(1.39f, 0.065f, 0.034f), frame);
            add(glm::vec3(0.0f, 0.615f, -0.510f),
                glm::vec3(1.39f, 0.065f, 0.034f), frame);
            add(glm::vec3(0.0f, -0.40f, -0.510f),
                glm::vec3(1.31f, 0.05f, 0.024f), frame);
            add(glm::vec3(0.0f, 0.40f, -0.510f),
                glm::vec3(1.31f, 0.05f, 0.024f), frame);
            add(glm::vec3(0.0f, -0.585f, -0.503f),
                glm::vec3(0.84f, 0.075f, 0.024f), dark);
            add(glm::vec3(0.0f, 0.575f, -0.503f),
                glm::vec3(0.84f, 0.055f, 0.024f), dark);
            if (up & weapon_defs::UPG_SHIELD_WINDOW) {
                const glm::vec3 glass = shield_blocked
                                            ? glm::vec3(0.72f, 0.30f, 0.24f)
                                            : glm::vec3(0.34f, 0.58f, 0.68f);
                add(glm::vec3(-0.245f, 0.035f, -0.502f),
                    glm::vec3(0.017f, 0.095f, 0.014f), glass);
                add(glm::vec3(0.245f, 0.035f, -0.502f),
                    glm::vec3(0.017f, 0.095f, 0.014f), glass);
            }
            if (up & weapon_defs::UPG_SHIELD_FLASH) {
                const float flashGlow = std::max(shield_flash_anim, shield_block_flash);
                const glm::vec3 stripe = glm::mix(
                    glm::vec3(0.96f, 0.82f, 0.20f),
                    glm::vec3(1.0f, 1.0f, 0.95f), flashGlow);
                add(glm::vec3(-0.54f, -0.18f, -0.505f),
                    glm::vec3(0.11f, 0.74f, 0.022f), stripe);
                add(glm::vec3(0.54f, -0.18f, -0.505f),
                    glm::vec3(0.11f, 0.74f, 0.022f), stripe);
            }
            if (up & weapon_defs::UPG_SHIELD_SPIKES) {
                for (int sx = -1; sx <= 1; sx += 2) {
                    for (int sy = 0; sy < 3; ++sy) {
                        add(glm::vec3(sx * 0.38f, -0.57f + sy * 0.13f, -0.495f),
                            glm::vec3(0.095f, 0.095f, 0.12f),
                            glm::vec3(0.68f, 0.72f, 0.76f));
                    }
                }
            }
            if (up & weapon_defs::UPG_SHIELD_SIDEARM) {
                // Exposed right hand / forearm gripping the carried sidearm.
                add(glm::vec3(0.61f, -0.24f, -0.47f),
                    glm::vec3(0.14f, 0.17f, 0.20f), glove);
                add(glm::vec3(0.72f, -0.42f, -0.35f),
                    glm::vec3(0.17f, 0.18f, 0.36f), sleeve);
                add(glm::vec3(0.60f, -0.08f, -0.50f),
                    glm::vec3(0.09f, 0.08f, 0.34f), dark);
            }
            // Left forearm bracing the back of the shield.
            add(glm::vec3(-0.51f, -0.28f, -0.43f),
                glm::vec3(0.16f, 0.18f, 0.26f), sleeve);
            break;
        }
        case RPG: {
            const glm::vec3 metal(0.45f, 0.20f, 0.15f);
            const glm::vec3 tube(0.10f, 0.08f, 0.06f);
            // Simple tube with a fin at the rear.
            add(glm::vec3(0.0f, 0.010f, -0.05f),
                glm::vec3(0.045f, 0.045f, 0.60f), tube);
            add(glm::vec3(0.0f, 0.020f, -0.70f),
                glm::vec3(0.060f, 0.020f, 0.03f), metal, glm::vec3(90.0f, 0.0f, 0.0f));
            break;
        }
        case GRENADE_LAUNCHER: {
            const glm::vec3 metal(0.30f, 0.31f, 0.33f);
            const glm::vec3 dark(0.12f, 0.13f, 0.15f);
            const glm::vec3 shell(0.72f, 0.56f, 0.18f);
            // Short fat launcher tube with a cylinder and sight rails.
            add(glm::vec3(0.0f, 0.025f, -0.30f),
                glm::vec3(0.085f, 0.085f, 0.52f), metal);
            add(glm::vec3(0.0f, 0.025f, -0.58f),
                glm::vec3(0.110f, 0.110f, 0.10f), dark);
            add(glm::vec3(0.0f, 0.025f, -0.50f),
                glm::vec3(0.094f, 0.094f, 0.05f), shell);
            add(glm::vec3(0.0f, -0.080f, 0.000f),
                glm::vec3(0.070f, 0.140f, 0.090f), dark,
                glm::vec3(-12.0f, 0.0f, 0.0f));
            add(glm::vec3(0.0f, 0.085f, -0.30f),
                glm::vec3(0.030f, 0.030f, 0.22f), dark);
            addHands(true);
            if (weaponRecoil_ > 0.50f) {
                add(glm::vec3(0.0f, 0.030f, -0.66f),
                    glm::vec3(0.14f, 0.14f, 0.14f),
                    glm::vec3(1.0f, 0.62f, 0.12f));
            }
            break;
        }
        case GATLING_GUN: {
            const glm::vec3 metal(0.30f, 0.32f, 0.36f);
            const glm::vec3 dark(0.16f, 0.17f, 0.19f);
            const glm::vec3 steel(0.55f, 0.57f, 0.60f);
            // Fixed rear receiver / motor housing (does NOT spin).
            add(glm::vec3(0.0f, 0.010f, -0.02f),
                glm::vec3(0.090f, 0.075f, 0.30f), metal);
            // Fixed clamp/support under the barrel compartment.
            add(glm::vec3(0.0f, -0.045f, -0.42f),
                glm::vec3(0.060f, 0.030f, 0.22f), dark);

            // The whole FRONT barrel compartment spins together. Everything
            // below is positioned in a frame rotated by gatlingSpinAngle_
            // around the bore axis (Z), so the entire cluster turns as one
            // piece rather than a few extra sticks.
            const float s = std::sin(gatlingSpinAngle_);
            const float c = std::cos(gatlingSpinAngle_);
            auto spinOffset = [&](float x, float y, float z) {
                // Rotate (x,y) around Z by the barrel spin, keep z.
                return glm::vec3(c * x - s * y, s * x + c * y, z);
            };
            const glm::vec3 hub(0.0f, 0.010f, -0.50f);

            // Central bore shaft of the spinning compartment.
            add(hub, glm::vec3(0.028f, 0.028f, 0.34f), dark,
                glm::vec3(0.0f, 0.0f, gatlingSpinAngle_));
            // Six barrels arranged around the shaft (all part of the spin).
            for (int b = 0; b < 6; ++b) {
                const float a = gatlingSpinAngle_ +
                                static_cast<float>(b) * (3.14159265f / 3.0f);
                const float r = 0.040f;
                const glm::vec3 offset(std::cos(a) * r, std::sin(a) * r, 0.0f);
                add(hub + offset, glm::vec3(0.018f, 0.018f, 0.36f), steel);
            }
            // Front and rear retaining rings of the compartment (spin with it).
            add(hub + glm::vec3(0.0f, 0.0f, -0.17f),
                glm::vec3(0.075f, 0.075f, 0.025f), metal,
                glm::vec3(0.0f, 0.0f, gatlingSpinAngle_));
            add(hub + glm::vec3(0.0f, 0.0f, 0.16f),
                glm::vec3(0.070f, 0.070f, 0.025f), metal,
                glm::vec3(0.0f, 0.0f, gatlingSpinAngle_));
            // A single offset lug on the front ring so the rotation is easy to
            // read even when the barrels are near-identical.
            add(hub + spinOffset(0.055f, 0.0f, -0.20f),
                glm::vec3(0.022f, 0.022f, 0.05f), dark);

            if (weaponRecoil_ > 0.30f) {
                add(hub + glm::vec3(0.0f, 0.0f, -0.22f),
                    glm::vec3(0.10f, 0.10f, 0.10f), glm::vec3(1.0f, 0.72f, 0.16f));
            }
            break;
        }
        case FLAMETHROWER: {
            const glm::vec3 steel(0.40f, 0.42f, 0.45f);
            const glm::vec3 dark(0.14f, 0.15f, 0.16f);
            const glm::vec3 tankRed(0.42f, 0.13f, 0.09f);
            const glm::vec3 tankGreen(0.17f, 0.27f, 0.16f);
            // Long projector tube, flared nozzle and heat-shield rings.
            add(glm::vec3(0.0f, 0.020f, -0.42f), glm::vec3(0.060f, 0.060f, 0.64f), dark);
            add(glm::vec3(0.0f, 0.020f, -0.77f), glm::vec3(0.100f, 0.100f, 0.10f), steel);
            add(glm::vec3(0.0f, 0.020f, -0.84f), glm::vec3(0.050f, 0.050f, 0.07f), dark);
            for (float z : {-0.30f, -0.43f, -0.56f}) {
                add(glm::vec3(0.0f, 0.020f, z), glm::vec3(0.082f, 0.082f, 0.030f), steel);
            }
            // Receiver and pistol grip.
            add(glm::vec3(0.0f, -0.010f, 0.020f), glm::vec3(0.140f, 0.130f, 0.24f), dark);
            add(glm::vec3(0.0f, -0.120f, 0.035f), glm::vec3(0.070f, 0.180f, 0.090f),
                dark, glm::vec3(-12.0f, 0.0f, 0.0f));
            // Twin pressurized fuel tanks with metal straps (visible behind
            // the receiver on both sides of the projector).
            add(glm::vec3(-0.105f, -0.055f, 0.090f), glm::vec3(0.110f, 0.250f, 0.220f), tankRed);
            add(glm::vec3( 0.105f, -0.055f, 0.090f), glm::vec3(0.110f, 0.250f, 0.220f), tankGreen);
            for (float y : {-0.125f, 0.015f}) {
                add(glm::vec3(-0.105f, y, 0.090f), glm::vec3(0.122f, 0.030f, 0.232f), steel);
                add(glm::vec3( 0.105f, y, 0.090f), glm::vec3(0.122f, 0.030f, 0.232f), steel);
            }
            // Fuel hose looping under the barrel, carry handle and pilot light.
            add(glm::vec3(0.0f, -0.095f, -0.080f), glm::vec3(0.045f, 0.045f, 0.34f), dark);
            add(glm::vec3(0.0f, 0.100f, -0.16f), glm::vec3(0.060f, 0.035f, 0.20f), dark);
            add(glm::vec3(0.0f, 0.020f, -0.885f), glm::vec3(0.030f, 0.030f, 0.03f),
                glm::vec3(1.0f, 0.55f, 0.12f));
            addHands(true);
            if (weaponRecoil_ > 0.035f) {
                add(glm::vec3(0.0f, 0.020f, -0.93f), glm::vec3(0.10f, 0.10f, 0.22f),
                    glm::vec3(1.0f, 0.42f, 0.06f));
                add(glm::vec3(0.0f, 0.020f, -1.02f), glm::vec3(0.045f, 0.045f, 0.14f),
                    glm::vec3(1.0f, 0.88f, 0.45f));
            }
            break;
        }
        case AP_MINE: {
            const glm::vec3 body(0.10f, 0.10f, 0.10f);
            const glm::vec3 pin(0.80f, 0.60f, 0.20f);
            // A small cylindrical mine with a pin sticking up.
            add(glm::vec3(0.0f, 0.010f, -0.03f),
                glm::vec3(0.080f, 0.040f, 0.08f), body);
            add(glm::vec3(0.0f, -0.030f, 0.020f),
                glm::vec3(0.010f, 0.030f, 0.01f), pin);
            break;
        }
    }
    }

    // Magazine: the silhouette shows the fitted upgrade, the coloured stripe
    // shows the loaded round. Melee weapons and throwables have no fixtures.
    drawWeaponMagazine(
        model, weaponIndex,
        currentWeaponInstance ? currentWeaponInstance->getUpgrades()
                              : weapon_defs::UPG_NONE,
        currentWeaponInstance ? currentWeaponInstance->getAmmoType()
                              : ammo::FMJ,
        reloadDrop, true);
}

void Game::renderActorWeapon(const glm::mat4& actorRoot, GltfInstance& actorPose,
                             uint8_t weaponId, float yaw, float pitch,
                             const glm::vec3& tint, bool viewmodelPass) {
    // The pro pistol reuses the starter pistol's model on other actors.
    if (weaponId == 9) weaponId = 0;
    if (weaponId >= weapon_defs::kWeaponCount || !weaponModels_[weaponId] ||
        !weaponModels_[weaponId]->isLoaded()) {
        return;
    }
    if (playerHandRNode_ < 0 || !actorPose.valid()) return;

    // Anchor the grip at the right hand, then point the barrel (-Z in the
    // weapon asset) along the actor's look direction. Using the aim angle
    // rather than the hand bone's rotation keeps the gun honest: you can see
    // the exact direction a remote player or bot is aiming, including pitch.
    const glm::mat4 handLocal = actorPose.globalTransform(playerHandRNode_);
    const glm::vec3 handWorld = glm::vec3(actorRoot * glm::vec4(glm::vec3(handLocal[3]), 1.0f));

    const float yawRad = glm::radians(yaw);
    const float pitchRad = glm::radians(pitch);
    const glm::vec3 aim(std::cos(pitchRad) * std::cos(yawRad),
                        std::sin(pitchRad),
                        std::cos(pitchRad) * std::sin(yawRad));

    glm::vec3 right = glm::cross(aim, glm::vec3(0.0f, 1.0f, 0.0f));
    if (glm::length(right) < 0.0001f) right = glm::vec3(1.0f, 0.0f, 0.0f);
    right = glm::normalize(right);
    const glm::vec3 up = glm::normalize(glm::cross(right, aim));

    // Small palm offset so the grip sits in the hand instead of at the wrist.
    const glm::vec3 origin = handWorld + aim * 0.035f - up * 0.025f + right * 0.01f;

    glm::mat4 weapon(1.0f);
    weapon[0] = glm::vec4(right, 0.0f);
    weapon[1] = glm::vec4(up, 0.0f);
    weapon[2] = glm::vec4(-aim, 0.0f);   // weapon model points down local -Z
    weapon[3] = glm::vec4(origin, 1.0f);
    const float weaponScale = 0.85f;
    weapon = glm::scale(weapon, glm::vec3(weaponScale));

    if (viewmodelPass) {
        renderer.submitViewModelModel(weaponModels_[weaponId].get(),
                                      &weaponModelAnims_[weaponId], weapon, tint);
    } else {
        renderer.submitModel(weaponModels_[weaponId].get(),
                             &weaponModelAnims_[weaponId], weapon, tint);
    }

    // Other actors carry the standard magazine with the default round; their
    // upgrades and ammo are not broadcast to this client.
    drawWeaponMagazine(weapon, weaponId, weapon_defs::UPG_NONE, ammo::FMJ,
                       0.0f, viewmodelPass);
}

void Game::renderBombDefusalHUD() {
    // Bomb defusal draws the bomb-specific elements below. Team deathmatch
    // only needs the team indicator from this HUD, so it returns right after.
    const bool bombMode = bombDefusalMode;
    const bool teamMode = (currentGameMode == TEAM_VS_TEAM);
    if (!bombMode && !teamMode) return;
    
    UIHelpers::setProjection(renderer, window);
    auto _b = UIHelpers::getBounds(window);
    float left=_b.left, right=_b.right, top=_b.top, bottom=_b.bottom;

    auto panel = [&](float cx, float cy, float w, float h, const glm::vec3& color) {
        glm::mat4 m = glm::translate(glm::mat4(1.0f), glm::vec3(cx, cy, 0.0f));
        m = glm::scale(m, glm::vec3(w, h, 1.0f));
        renderer.drawColoredQuad(m, color);
    };
    const glm::vec3 kPanel(0.045f, 0.055f, 0.070f);

    // The general HUD owns the bottom-left health panel, the bottom-right
    // weapon panel, the top-right K/D counters and the top-centre round
    // panel. The mode-specific elements here use the remaining corners so
    // nothing overlaps at any aspect ratio.

    // ── Team + Role indicator (top-left corner) ──
    {
        std::string teamName;
        glm::vec3 teamColor;
        if (playerTeam == 0) {
            teamName = "TEAM A  [";
            teamColor = glm::vec3(1.0f, 0.2f, 0.2f);
        } else {
            teamName = "TEAM B  [";
            teamColor = glm::vec3(0.2f, 0.4f, 1.0f);
        }

        // Role string (bomb defusal) or the mode name (team deathmatch).
        std::string roleStr;
        if (!bombMode) {
            roleStr = "TEAM DEATHMATCH";
        } else if (isDead || spectatorMode) {
            roleStr = "SPECTATOR";
        } else if (playerTeam == attackingTeam) {
            roleStr = "ATTACKING";
        } else {
            roleStr = "DEFENDING";
        }
        teamName += roleStr + "]";

        const float teamWidth = 250.0f;
        const float teamHeight = 30.0f;
        const float teamX = left + 14.0f;
        const float teamY = top + 12.0f;

        // Background bar
        glm::mat4 teamBg = glm::mat4(1.0f);
        teamBg = glm::translate(teamBg, glm::vec3(teamX + teamWidth * 0.5f,
                                                 teamY + teamHeight * 0.5f, 0.0f));
        teamBg = glm::scale(teamBg, glm::vec3(teamWidth, teamHeight, 1.0f));
        glm::vec3 bgColor = teamColor * 0.3f;
        bgColor += glm::vec3(0.1f); // Slight brightness
        renderer.drawColoredQuad(teamBg, bgColor);

        // Team text
        renderer.drawTextFit(teamName, teamX + 10.0f, teamY + 6.0f, teamWidth - 20.0f, 0.45f);
    }

    // Everything below belongs to bomb defusal (round banner, plant/defuse
    // progress, site prompts and bomb distance markers).
    if (!bombMode) return;

    // ── Round end banner (top-centre) ──────────────────────────────────────
    if (roundEndTimer > 0.0f) {
        // A compact top-of-screen result banner instead of the old full-screen
        // dark overlay: the body stays visible (and movable) during the short
        // post-round window, while the result is still unmissable.
        const float popupW = 270.0f;
        const float popupH = 104.0f;
        const float popupX = (left + right) * 0.5f - popupW * 0.5f;
        const float popupY = top + 12.0f;
        const float popupCx = popupX + popupW * 0.5f;

        // Two short centred lines, fitted to the popup width. The old single
        // line was wider than the viewport and got clipped on both sides.
        char reasonLine[64] = "ROUND OVER";
        switch (roundEndReason) {
            case ROUND_END_BOMB_EXPLODED:
                snprintf(reasonLine, sizeof(reasonLine), "BOMB EXPLODED!");
                break;
            case ROUND_END_BOMB_DEFUSED:
                snprintf(reasonLine, sizeof(reasonLine), "BOMB DEFUSED!");
                break;
            case ROUND_END_ATTACKERS_ELIMINATED:
                snprintf(reasonLine, sizeof(reasonLine), "ATTACKERS ELIMINATED!");
                break;
            case ROUND_END_DEFENDERS_ELIMINATED:
                snprintf(reasonLine, sizeof(reasonLine), "DEFENDERS ELIMINATED!");
                break;
            case ROUND_END_TIME_EXPIRED:
                snprintf(reasonLine, sizeof(reasonLine), "TIME EXPIRED!");
                break;
            default:
                snprintf(reasonLine, sizeof(reasonLine), "%s",
                         bomb.defused ? "BOMB DEFUSED!" : "BOMB EXPLODED!");
                break;
        }

        int shownWinner = roundWinner;
        if (shownWinner < 0 && roundEndReason == ROUND_END_NONE) {
            shownWinner = bomb.defused ? 1 - bomb.plantingTeam : bomb.plantingTeam;
        }

        // Personal result, not just the winning team's name: the player wants
        // to know at a glance whether *they* won the round.
        char resultLine[32];
        glm::vec3 resultColor(0.95f);
        if (shownWinner == 0 || shownWinner == 1) {
            if (shownWinner == playerTeam) {
                snprintf(resultLine, sizeof(resultLine), "ROUND WON");
                resultColor = glm::vec3(0.30f, 0.95f, 0.40f);
            } else {
                snprintf(resultLine, sizeof(resultLine), "ROUND LOST");
                resultColor = glm::vec3(1.0f, 0.28f, 0.24f);
            }
        } else {
            snprintf(resultLine, sizeof(resultLine), "ROUND DRAW");
            resultColor = glm::vec3(0.85f);
        }

        panel(popupCx, popupY + popupH * 0.5f, popupW, popupH, kPanel);
        panel(popupCx, popupY + popupH - 2.0f, popupW, 3.0f, resultColor * 0.85f);

        const float maxLineWidth = popupW - 22.0f;
        renderer.drawTextCenteredColored(resultLine, popupCx, popupY + 9.0f,
                                         0.78f, resultColor, maxLineWidth);
        renderer.drawTextCenteredColored(reasonLine, popupCx, popupY + 35.0f,
                                         0.42f, glm::vec3(0.88f), maxLineWidth);

        // Match score: the popup keeps the score visible like the CS round
        // result instead of only naming the winner.
        char scoreLine[64];
        snprintf(scoreLine, sizeof(scoreLine), "TEAM A  %d   :   %d  TEAM B",
                 teamAScore_, teamBScore_);
        renderer.drawTextCenteredColored(scoreLine, popupCx, popupY + 56.0f,
                                         0.34f, glm::vec3(0.82f), maxLineWidth);

        // Countdown text
        char countdownMsg[48];
        snprintf(countdownMsg, sizeof(countdownMsg), "Next round in %d...",
                 static_cast<int>(ceilf(roundEndTimer)));
        renderer.drawTextCenteredColored(countdownMsg, popupCx, popupY + 77.0f,
                                         0.36f, glm::vec3(0.85f), maxLineWidth);
    }
    
    // ── Planting / Defusing progress bar (center of screen) ──
    if (isPlanting) {
        float progress = plantProgress / 3.0f; // 3 seconds to plant
        if (progress > 1.0f) progress = 1.0f;
        
        // Background bar
        glm::mat4 progBg = glm::mat4(1.0f);
        progBg = glm::translate(progBg, glm::vec3((left + right) * 0.5f, (top + bottom) * 0.5f + 60.0f, 0.0f));
        progBg = glm::scale(progBg, glm::vec3(160.0f, 14.0f, 1.0f));
        renderer.drawColoredQuad(progBg, glm::vec3(0.5f, 0.5f, 0.5f));
        
        // Fill bar
        glm::mat4 progFill = glm::mat4(1.0f);
        progFill = glm::translate(progFill, glm::vec3((left + right) * 0.5f - 80.0f + 80.0f * progress, (top + bottom) * 0.5f + 60.0f, 0.0f));
        progFill = glm::scale(progFill, glm::vec3(160.0f * progress, 14.0f, 1.0f));
        renderer.drawColoredQuad(progFill, glm::vec3(1.0f, 0.8f, 0.0f)); // Yellow
        
        renderer.drawTextCentered("PLANTING BOMB...", (left + right) * 0.5f, (top + bottom) * 0.5f + 80.0f, 0.7f);
    }
    
    if (isDefusing) {
        float progress = defuseProgress / 4.0f; // 4 seconds to defuse
        if (progress > 1.0f) progress = 1.0f;
        
        // Background bar
        glm::mat4 progBg = glm::mat4(1.0f);
        progBg = glm::translate(progBg, glm::vec3((left + right) * 0.5f, (top + bottom) * 0.5f + 60.0f, 0.0f));
        progBg = glm::scale(progBg, glm::vec3(160.0f, 14.0f, 1.0f));
        renderer.drawColoredQuad(progBg, glm::vec3(0.1f, 0.1f, 0.1f));
        
        // Fill bar
        glm::mat4 progFill = glm::mat4(1.0f);
        progFill = glm::translate(progFill, glm::vec3((left + right) * 0.5f - 80.0f + 80.0f * progress, (top + bottom) * 0.5f + 60.0f, 0.0f));
        progFill = glm::scale(progFill, glm::vec3(160.0f * progress, 14.0f, 1.0f));
        renderer.drawColoredQuad(progFill, glm::vec3(0.0f, 0.6f, 1.0f)); // Blue
        
        renderer.drawTextCentered("DEFUSING BOMB...", (left + right) * 0.5f, (top + bottom) * 0.5f + 80.0f, 0.7f);
    }
    
    // ── Nearby site / bomb prompt ──
    if (!bomb.planted && !isPlanting && !isDead) {
        int nearbySite = getNearbyBombSite();
        if (nearbySite >= 0 && playerTeam == attackingTeam) {
            char promptStr[48];
            char siteLabel = bombSites[nearbySite].label;
            snprintf(promptStr, sizeof(promptStr), "[%s] Plant Bomb at Site %c",
                     settings::keyName(keyBindings.use).c_str(), siteLabel);
            renderer.drawTextCentered(promptStr, (left + right) * 0.5f, (top + bottom) * 0.5f + 40.0f, 0.7f);
        }
    }
    
    if (bomb.planted && !bomb.defused && bomb.active && !isDefusing && !isDead) {
        if (isNearBomb() && playerTeam != bomb.plantingTeam) {
            const std::string defusePrompt =
                "[" + settings::keyName(keyBindings.use) + "] Defuse Bomb";
            renderer.drawTextCentered(defusePrompt, (left + right) * 0.5f,
                                      (top + bottom) * 0.5f + 40.0f, 0.7f);
        }
    }
    
}