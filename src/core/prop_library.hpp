/**
 * @file prop_library.hpp
 * @brief Catalog and lazy loader for placeable glTF map props.
 */
#ifndef WEXYRON_PROP_LIBRARY_HPP
#define WEXYRON_PROP_LIBRARY_HPP

#include "engine/gltf_model.hpp"
#include "engine/map.hpp"

#include <glm/glm.hpp>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

class Map;
class Renderer;

struct PropModelInfo {
    std::string id;
    std::string file;      ///< path relative to assets/models/props/
    std::string category;  ///< forest / rocks / medieval / barn / ...
    bool placeable = true;
    bool solid = true;
    glm::vec3 collisionSize{0.0f};  ///< width, height, depth (local, bottom-centre)
    glm::vec3 modelSize{0.0f};      ///< visual bounds
    std::string variation;          ///< sub-family (e.g. rock material) or "-"
    std::string kind;               ///< size/type (small/large) or "-"
    std::vector<MapCollisionBox> collisionBoxes;  ///< explicit shell boxes
};

class PropLibrary {
public:
    bool loadCatalog(const std::string& path);
    void clear();

    const std::vector<PropModelInfo>& infos() const { return infos_; }
    const PropModelInfo* info(const std::string& id) const;
    const PropModelInfo* infoAt(int index) const;
    int indexOf(const std::string& id) const;

    /// Load (lazily) the glTF for `id`; returns nullptr when unavailable.
    GltfModel* model(const std::string& id);
    GltfModel* modelAt(int index);

    /// Queue every placed prop of `map` into the renderer.
    void submit(Renderer& renderer, const Map& map);

private:
    struct Entry {
        bool attempted = false;
        std::unique_ptr<GltfModel> model;
        std::unique_ptr<GltfInstance> instance;
    };

    std::vector<PropModelInfo> infos_;
    std::vector<Entry> entries_;
    std::unordered_map<std::string, int> index_;
};

#endif // WEXYRON_PROP_LIBRARY_HPP
