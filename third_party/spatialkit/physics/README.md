# skphysics – optional rigid-body module

`skphysics` is the small rigid-body layer used by the SpatialKit demo and by
WEXYRON. It is deliberately **not** part of the `spatialkit` library: the
library remains a pure spatial-query/broad-phase library, while `skphysics`
adds collision response on top of it.

```
physics/
├── include/skphysics/
│   ├── math.hpp          Vec3 helpers, quaternions, 3x3 matrices
│   ├── body.hpp          RigidBody state, mass and inertia
│   └── world.hpp         PhysicsWorld, contacts, configuration, stats
├── src/world.cpp         broad phase, SAT, manifold clipping, solver
└── tests/physics_tests.cpp
```

## Features

- Oriented boxes (`OBB`) with SAT collision and a clipped contact manifold
  (up to four points per pair).
- Uniform-grid broad phase from `spatialkit::SpatialGrid` (the same grid as the
  library), including candidate-pair statistics.
- Sequential-impulse velocity solver with accumulated normal/tangent impulses.
- Warm starting from the previous frame's contacts.
- Coulomb friction, restitution with a velocity threshold, and Baumgarte
  position correction.
- Sleeping with spatial-cluster timers and automatic wake-up on contact.
- Fixed-step integration with a maximum sub-step count.
- Simple swept CCD against static boxes for fast bodies.
- Deterministic pair ordering and no dependencies outside SpatialKit/C++17.

## Performance: spatial clusters and sleep

The solver uses a coarse **spatial cluster** grid for sleep decisions:

- only awake bodies are queried in the broad phase,
- the solver phases iterate an awake-index list, so sleeping bodies are not
  visited by forces, integration, CCD or contact damping,
- sleeping bodies keep their grid entries and are not re-inserted every step,
- a sleeping body behaves like static support: contacts never push it without
  waking it. This matters for deep piles, because a body that is moved while
  asleep would leave a stale broad-phase box behind and the pile could slowly
  sink through the floor,
- nearby bodies are grouped into stable spatial clusters; the cluster key is
  anchored so a box on a cell boundary does not flip cells every frame,
- each body also keeps its own sleep timer. It only accumulates while the body
  is supported by a contact and stays inside a small radius
  (`sleepMoveTolerance`), so slow contact creep does not keep a pile awake,
- a cluster sleeps when the average speed of its supported bodies is low for a
  short time; a global calm check and a timed safety net catch the last
  stragglers,
- fast outliers (falling or thrown boxes) are split out and stay simulated,
- a sleeping body is woken only by a body that is actually moving,
- contact damping removes residual jitter before the sleep check.

Escaped bodies are removed instead of recycled in the demo's large scenes:
respawning them keeps dropping new boxes into the pile and waking whole
clusters again.

For very large active scenes the demo also switches to a 60 Hz step with fewer
solver iterations. Once the pile settles, the sleeper makes the step almost
free. A 10'000-box pile starts as a spaced lattice, most of it is asleep within
about 20–30 seconds, and a settled physics step then costs well under 0.1 ms
(measured headless; rendering the 10'000 boxes is usually the larger cost in
the demo). A 2000-box scene drops from tens of milliseconds per step to a few
milliseconds after about ten seconds, and to well under a millisecond a few
seconds later.

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build -R skphysics --output-on-failure
```

Or disable it with `-DSPATIALKIT_BUILD_PHYSICS=OFF`. The demo target links
`SpatialKit::skphysics`; the library and its tests do not.

## Using it

```cpp
skphysics::WorldConfig config;
config.gravity = spatialkit::Vec3(0.0f, -9.81f, 0.0f);
skphysics::PhysicsWorld world(config);

world.addStaticBox(1000, spatialkit::Vec3(0.0f, -0.5f, 0.0f),
                   spatialkit::Vec3(10.0f, 0.5f, 10.0f));
skphysics::RigidBody& box =
    world.addBox(1, spatialkit::Vec3(0.0f, 3.0f, 0.0f),
                 spatialkit::Vec3(0.5f), 1.0f);

for (int i = 0; i < 600; ++i) world.stepFixed(1.0f / 120.0f);
```

`PhysicsWorld::step(dt)` runs an accumulator with fixed sub-steps; use
`stepFixed(dt)` when a test or replay needs exact stepping.

## Scope

The module is intentionally small enough for a school project and a game
prototype. It does not implement joints, soft bodies, convex hulls beyond boxes,
or GPU simulation. For production-scale dynamics, use Bullet, Jolt or PhysX.
