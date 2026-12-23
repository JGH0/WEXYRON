/**
 * @file flamethrower.hpp
 * @brief Tuning data for the flamethrower fuel jet and burning ground.
 *
 * The flamethrower is a continuous stream of burning fuel rather than a
 * bullet. Every emitted puff is a short-lived fluid particle: it leaves the
 * nozzle fast, slows under drag (linear + quadratic), rises as the hot gas
 * cools, churns with turbulence and expands as it mixes with air. Puffs that
 * reach a walkable surface leave a short-lived fuel fire on the ground.
 *
 * Keeping the numbers in one dependency-free header lets the weapon, physics
 * and tests agree without duplicating magic constants.
 */

#ifndef FLAMETHROWER_HPP
#define FLAMETHROWER_HPP

namespace flamethrower {

/// Seconds between fuel emissions while the trigger is held.
constexpr float kEmissionInterval = 0.05f;
/// Fuel units in one tank (one unit is emitted per trigger tick).
constexpr int kFuelPerTank = 100;
/// Puffs spawned per fuel unit (one main jet plus a smaller wisp).
constexpr int kPuffsPerEmission = 2;

/// Muzzle velocity (m/s) and speed jitter of the fuel jet.
constexpr float kInitialSpeed = 24.0f;
constexpr float kSpeedJitter = 0.14f;
/// Jet cone half-angle (radians) before weapon-control spread.
constexpr float kSpread = 0.055f;

/// Flight time (seconds) and variation of one burning puff.
constexpr float kParticleLifetime = 0.90f;
constexpr float kLifetimeJitter = 0.18f;

/// Radius of a puff at ignition and at the end of its life (metres).
constexpr float kStartRadius = 0.10f;
constexpr float kEndRadius = 0.44f;

/// Air drag: linear (1/s) plus quadratic (1/m) so the jet brakes quickly and
/// then hangs in the air instead of flying like a bullet.
constexpr float kDragLinear = 1.25f;
constexpr float kDragQuadratic = 0.018f;
/// Thermal buoyancy (m/s^2) of hot combustion gas once it has ignited.
constexpr float kBuoyancy = 3.0f;
/// Turbulent churn (m/s^2) that makes the flame billow.
constexpr float kTurbulence = 0.70f;
/// Ignition delay and heat ramp (seconds): fuel is still a liquid jet briefly.
constexpr float kIgnitionDelay = 0.035f;
constexpr float kHeatRamp = 0.22f;

/// Direct damage of one puff at point blank (scaled by damageScale/energy).
constexpr float kDirectDamage = 2.0f;
/// Extra wisp per emission carries half damage and no separate fuel cost.
constexpr float kWispDamageScale = 0.45f;
/// Burn applied by a direct flame hit (damage per second / seconds).
constexpr float kBurnDps = 5.0f;
constexpr float kBurnDuration = 2.5f;

/// Ground fire created where burning fuel lands on a surface.
constexpr float kPatchRadius = 0.95f;
constexpr float kPatchLifetime = 3.8f;
constexpr float kPatchDps = 9.0f;
/// A body is kept burning for this long after leaving / while standing in it.
constexpr float kPatchBurnRefresh = 0.35f;

/// Muzzle position relative to the camera (forward/right/down metres).
constexpr float kMuzzleForward = 0.42f;
constexpr float kMuzzleRight = 0.10f;
constexpr float kMuzzleDown = 0.08f;

} // namespace flamethrower

#endif // FLAMETHROWER_HPP
