# SpatialKit (vendored snapshot)

This directory is a copy of the parts of the SpatialKit project that WEXYRON
uses:

- `include/spatialkit/geometry.hpp` — ray/segment/swept AABB tests,
- `include/spatialkit/spatial_grid.hpp` and `src/spatial_grid.cpp` — uniform
  broad-phase grid,
- `physics/` — the optional `skphysics` rigid-body module (box SAT, sequential
  impulses, friction, sleeping and CCD).

The Linux Makefile and CMake prefer a live checkout when one is configured
(`SPATIALKIT_DIR`), so day-to-day changes there are picked up directly. This
snapshot keeps CI and fresh clones building without the sibling checkout.

The repository next to this one is not necessarily the project's current path;
set `SPATIALKIT_DIR` (Makefile or CMake cache variable) to the live checkout
when developing SpatialKit and WEXYRON together.

To refresh the snapshot after changing SpatialKit:

```sh
cp -r ../Einzelkleinprojekt/spartialkit/include/spatialkit \
      third_party/spatialkit/include/
cp    ../Einzelkleinprojekt/spartialkit/src/spatial_grid.cpp \
      third_party/spatialkit/src/
rm -rf third_party/spatialkit/physics
cp -r ../Einzelkleinprojekt/spartialkit/physics \
      third_party/spatialkit/
```
