/**
 * @file spatial_grid.cpp
 * @brief Implementation of the uniform spatial hash grid.
 */

#include "spatialkit/spatial_grid.hpp"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <stdexcept>

namespace spatialkit {

namespace {

/// Upper bound on the number of cells a single object may cover. A box with a
/// huge extent (or a NaN) would otherwise make insert/remove loop for minutes.
constexpr std::uint64_t kMaxCellsPerObject = 1'000'000;

std::uint64_t cellSpan(std::int32_t low, std::int32_t high) {
    return static_cast<std::uint64_t>(static_cast<std::int64_t>(high) -
                                      static_cast<std::int64_t>(low)) +
           1ULL;
}

} // namespace

SpatialGrid::SpatialGrid(float cellSize) : cellSize_(cellSize) {
    if (!(cellSize > 0.0f) || !std::isfinite(cellSize)) {
        throw std::invalid_argument(
            "SpatialGrid: cellSize must be finite and greater than 0");
    }
}

std::size_t SpatialGrid::CellKeyHash::operator()(const CellKey& key) const
    noexcept {
    // FNV-style 64-bit mix with xor-shifts; enough to keep the three integer
    // coordinates well distributed in the unordered_map.
    std::uint64_t hash = 0x9E3779B97F4A7C15ull;
    const auto mix = [&hash](std::int32_t value) {
        hash ^= static_cast<std::uint64_t>(static_cast<std::uint32_t>(value));
        hash *= 0x100000001B3ull;
        hash ^= hash >> 29;
    };
    mix(key.x);
    mix(key.y);
    mix(key.z);
    return static_cast<std::size_t>(hash);
}

std::int32_t SpatialGrid::cellIndex(float value, float cellSize) {
    const double scaled =
        std::floor(static_cast<double>(value) / static_cast<double>(cellSize));
    // Keep the coordinate in int32 range. Values this far out are not a
    // realistic scene, but clamping avoids undefined behaviour on bad input.
    constexpr double kLimit = 1.0e9;
    if (scaled < -kLimit) return -1'000'000'000;
    if (scaled > kLimit) return 1'000'000'000;
    return static_cast<std::int32_t>(scaled);
}

SpatialGrid::CellRange SpatialGrid::rangeFor(const AABB& box, float cellSize) {
    CellRange range;
    range.minX = cellIndex(box.min.x, cellSize);
    range.minY = cellIndex(box.min.y, cellSize);
    range.minZ = cellIndex(box.min.z, cellSize);
    range.maxX = cellIndex(box.max.x, cellSize);
    range.maxY = cellIndex(box.max.y, cellSize);
    range.maxZ = cellIndex(box.max.z, cellSize);
    return range;
}

bool SpatialGrid::tooManyCells(const CellRange& range) {
    const std::uint64_t nx = cellSpan(range.minX, range.maxX);
    const std::uint64_t ny = cellSpan(range.minY, range.maxY);
    const std::uint64_t nz = cellSpan(range.minZ, range.maxZ);
    if (nx > kMaxCellsPerObject || ny > kMaxCellsPerObject ||
        nz > kMaxCellsPerObject) {
        return true;
    }
    const std::uint64_t nxy = nx * ny;
    return nxy > kMaxCellsPerObject || nz > kMaxCellsPerObject / nxy;
}

void SpatialGrid::addToCells(std::uint32_t id, const AABB& box) {
    const CellRange range = rangeFor(box, cellSize_);
    if (tooManyCells(range)) {
        throw std::invalid_argument(
            "SpatialGrid: AABB spans more than 1000000 cells");
    }
    for (std::int32_t x = range.minX; x <= range.maxX; ++x) {
        for (std::int32_t y = range.minY; y <= range.maxY; ++y) {
            for (std::int32_t z = range.minZ; z <= range.maxZ; ++z) {
                cells_[CellKey{x, y, z}].push_back(id);
            }
        }
    }
}

void SpatialGrid::removeFromCells(std::uint32_t id, const AABB& box) {
    const CellRange range = rangeFor(box, cellSize_);
    for (std::int32_t x = range.minX; x <= range.maxX; ++x) {
        for (std::int32_t y = range.minY; y <= range.maxY; ++y) {
            for (std::int32_t z = range.minZ; z <= range.maxZ; ++z) {
                auto cell = cells_.find(CellKey{x, y, z});
                if (cell == cells_.end()) continue;
                std::vector<std::uint32_t>& ids = cell->second;
                ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
                if (ids.empty()) cells_.erase(cell);
            }
        }
    }
}

void SpatialGrid::insert(std::uint32_t id, const AABB& box) {
#ifndef NDEBUG
    assert(!box.isEmpty() && "SpatialGrid::insert: invalid AABB (min > max)");
#endif
    if (box.isEmpty()) {
        // No volume means no cells; drop a previous entry so the registry and
        // the cells cannot disagree.
        remove(id);
        return;
    }

    // Validate before touching the registry: a rejected box must not leave a
    // half-inserted object behind.
    if (tooManyCells(rangeFor(box, cellSize_))) {
        throw std::invalid_argument(
            "SpatialGrid: AABB spans more than 1000000 cells");
    }

    const auto existing = boxes_.find(id);
#ifndef NDEBUG
    assert(existing == boxes_.end() && "SpatialGrid::insert: duplicate id");
#endif
    if (existing != boxes_.end()) {
        // Duplicate insert is a debug error; release replaces the old box.
        removeFromCells(id, existing->second);
        boxes_.erase(existing);
    }

    boxes_.emplace(id, box);
    addToCells(id, box);
}

void SpatialGrid::remove(std::uint32_t id) {
    const auto existing = boxes_.find(id);
    if (existing == boxes_.end()) return;

    removeFromCells(id, existing->second);
    boxes_.erase(existing);
}

void SpatialGrid::update(std::uint32_t id, const AABB& box) {
    remove(id);
    insert(id, box);
}

std::vector<std::uint32_t> SpatialGrid::collectCandidates(const AABB& box) const {
    std::vector<std::uint32_t> ids;
    const CellRange range = rangeFor(box, cellSize_);
    for (std::int32_t x = range.minX; x <= range.maxX; ++x) {
        for (std::int32_t y = range.minY; y <= range.maxY; ++y) {
            for (std::int32_t z = range.minZ; z <= range.maxZ; ++z) {
                const auto cell = cells_.find(CellKey{x, y, z});
                if (cell == cells_.end()) continue;
                ids.insert(ids.end(), cell->second.begin(), cell->second.end());
            }
        }
    }
    std::sort(ids.begin(), ids.end());
    ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
    return ids;
}

std::vector<std::uint32_t> SpatialGrid::queryOverlap(const AABB& box) const {
    std::vector<std::uint32_t> result;
    if (box.isEmpty()) return result;

    result = collectCandidates(box);
    result.erase(std::remove_if(result.begin(), result.end(),
                                [this, &box](std::uint32_t id) {
                                    const auto entry = boxes_.find(id);
                                    return entry == boxes_.end() ||
                                           !entry->second.intersects(box);
                                }),
                 result.end());
    return result;
}

std::vector<std::uint32_t> SpatialGrid::querySphere(const Vec3& center,
                                                    float radius) const {
    std::vector<std::uint32_t> result;
    if (!(radius >= 0.0f) || !std::isfinite(radius)) return result;

    const Vec3 extent(radius, radius, radius);
    const AABB searchBox = AABB::fromCenterHalfExtents(center, extent);
    const float radiusSquared = radius * radius;

    result = collectCandidates(searchBox);
    result.erase(std::remove_if(result.begin(), result.end(),
                                [this, &center, radiusSquared](std::uint32_t id) {
                                    const auto entry = boxes_.find(id);
                                    return entry == boxes_.end() ||
                                           entry->second.squaredDistanceTo(center) >
                                               radiusSquared;
                                }),
                 result.end());
    return result;
}

std::vector<std::uint32_t> SpatialGrid::queryBox(const AABB& box) const {
    return queryOverlap(box);
}

std::size_t SpatialGrid::cellCount() const { return cells_.size(); }

float SpatialGrid::cellSize() const { return cellSize_; }

} // namespace spatialkit
