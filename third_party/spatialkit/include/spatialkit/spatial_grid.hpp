/**
 * @file spatial_grid.hpp
 * @brief Uniform spatial hash grid for broad-phase overlap and sphere queries.
 *
 * SpatialGrid stores axis-aligned boxes under 32-bit IDs. A box is registered
 * in every grid cell it overlaps, so a query only has to look at the cells of
 * the query volume instead of every object in the scene.
 *
 * The grid is independent of any engine, renderer or window system: it uses
 * only the C++17 standard library and the geometry types in geometry.hpp.
 */

#pragma once

#include "spatialkit/geometry.hpp"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <vector>

namespace spatialkit {

/**
 * @brief Uniform hash grid for axis-aligned bounding boxes.
 *
 * Coordinates are mapped to cells with `floor(coordinate / cellSize)`, which
 * also handles negative coordinates correctly. Objects that overlap several
 * cells are inserted into each of those cells; query results are deduplicated
 * and returned in ascending ID order so two identical runs produce identical
 * output.
 *
 * Cell size is a trade-off: small cells reduce false positives but increase
 * the number of cells per object, large cells do the opposite. One to a few
 * times the typical object size is usually a good starting point.
 */
class SpatialGrid {
public:
    /// @param cellSize edge length of one cubic cell; must be greater than 0
    /// @throws std::invalid_argument when `cellSize <= 0`
    explicit SpatialGrid(float cellSize = 1.0f);

    /**
     * @brief Insert an object or replace the box of an already known ID.
     *
     * A duplicate ID is a programming error and asserts in debug builds. In
     * release builds the previous entry is removed first, so the grid stays
     * consistent either way.
     *
     * @throws std::invalid_argument when the box would cover more than
     *         1'000'000 cells (a bad extent that would otherwise stall the
     *         caller)
     */
    void insert(std::uint32_t id, const AABB& box);

    /// Remove an object. Unknown IDs are ignored.
    void remove(std::uint32_t id);

    /// Move an object to a new box. Equivalent to remove() then insert().
    void update(std::uint32_t id, const AABB& box);

    /**
     * @brief All objects whose box intersects `box`.
     *
     * Touching boxes count as intersecting (see AABB::intersects). The result
     * is sorted ascending and contains no duplicates.
     */
    std::vector<std::uint32_t> queryOverlap(const AABB& box) const;

    /**
     * @brief All objects whose box is within `radius` of `center`.
     *
     * The test is `squaredDistanceTo(center) <= radius * radius`, i.e. the
     * distance to the nearest point of the box. The result is sorted ascending
     * and contains no duplicates. A negative radius returns an empty result.
     */
    std::vector<std::uint32_t> querySphere(const Vec3& center,
                                           float radius) const;

    /// Alias for queryOverlap(), kept for callers that think in boxes.
    std::vector<std::uint32_t> queryBox(const AABB& box) const;

    /// Number of non-empty cells currently in the grid (Kann-Statistik).
    std::size_t cellCount() const;

    /// Edge length of one cell.
    float cellSize() const;

    /**
     * @brief Visit every non-empty cell (inspection helper).
     *
     * `fn` is called as `fn(ix, iy, iz, objectCount)` with the cell coordinates
     * and the number of IDs stored in that cell. Used by the demo to draw the
     * grid and by tools that want statistics; it is not part of the core API.
     */
    template <typename Fn>
    void forEachCell(Fn&& fn) const {
        for (const auto& entry : cells_) {
            fn(entry.first.x, entry.first.y, entry.first.z,
               entry.second.size());
        }
    }

private:
    struct CellKey {
        std::int32_t x = 0;
        std::int32_t y = 0;
        std::int32_t z = 0;
    };

    struct CellKeyHash {
        std::size_t operator()(const CellKey& key) const noexcept;
    };

    struct CellKeyEqual {
        bool operator()(const CellKey& a, const CellKey& b) const noexcept {
            return a.x == b.x && a.y == b.y && a.z == b.z;
        }
    };

    struct CellRange {
        std::int32_t minX = 0;
        std::int32_t minY = 0;
        std::int32_t minZ = 0;
        std::int32_t maxX = 0;
        std::int32_t maxY = 0;
        std::int32_t maxZ = 0;
    };

    using CellMap = std::unordered_map<CellKey, std::vector<std::uint32_t>,
                                       CellKeyHash, CellKeyEqual>;

    static std::int32_t cellIndex(float value, float cellSize);
    static CellRange rangeFor(const AABB& box, float cellSize);
    static bool tooManyCells(const CellRange& range);

    /// Collect, sort and deduplicate the IDs of every cell in `box`.
    std::vector<std::uint32_t> collectCandidates(const AABB& box) const;

    /// Insert or erase `id` in all cells covered by `box`.
    void addToCells(std::uint32_t id, const AABB& box);
    void removeFromCells(std::uint32_t id, const AABB& box);

    float cellSize_;
    CellMap cells_;
    std::unordered_map<std::uint32_t, AABB> boxes_;
};

} // namespace spatialkit
