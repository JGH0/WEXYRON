/**
 * @file prop_library.cpp
 * @brief Catalog and lazy loader for placeable glTF map props.
 */
#include "prop_library.hpp"

#include "engine/map.hpp"
#include "engine/renderer.hpp"

#include <fstream>
#include <glm/gtc/matrix_transform.hpp>
#include <iostream>
#include <sstream>

bool PropLibrary::loadCatalog(const std::string& path) {
    clear();
    std::ifstream in(path);
    if (!in) {
        std::cerr << "[props] could not open catalog " << path << std::endl;
        return false;
    }

    std::string line;
    while (std::getline(in, line)) {
        const size_t hash = line.find('#');
        if (hash != std::string::npos) line.erase(hash);
        std::istringstream ls(line);
        std::string token;
        if (!(ls >> token)) continue;
        if (token == "box") {
            std::string id;
            float cx, cy, cz, sx, sy, sz;
            if ((ls >> id >> cx >> cy >> cz >> sx >> sy >> sz)) {
                auto it = index_.find(id);
                if (it != index_.end()) {
                    infos_[static_cast<size_t>(it->second)].collisionBoxes.emplace_back(
                        glm::vec3(cx, cy, cz), glm::vec3(sx, sy, sz));
                }
            }
            continue;
        }
        PropModelInfo info;
        info.id = token;
        int placeable = 1, solid = 1;
        if (!(ls >> info.file >> info.category >> placeable >> solid)) continue;
        float cw = 0.0f, ch = 0.0f, cd = 0.0f;
        float mw = 0.0f, mh = 0.0f, md = 0.0f;
        ls >> cw >> ch >> cd >> mw >> mh >> md;
        ls >> info.variation >> info.kind;
        if (info.variation.empty() || info.variation == "-") info.variation.clear();
        if (info.kind.empty() || info.kind == "-") info.kind.clear();
        info.placeable = placeable != 0;
        info.solid = solid != 0;
        info.collisionSize = glm::vec3(cw, ch, cd);
        info.modelSize = glm::vec3(mw, mh, md);
        index_[info.id] = static_cast<int>(infos_.size());
        infos_.push_back(info);
    }
    entries_.resize(infos_.size());
    std::cout << "[props] loaded " << infos_.size() << " catalog entries" << std::endl;
    return !infos_.empty();
}

void PropLibrary::clear() {
    infos_.clear();
    entries_.clear();
    index_.clear();
}

const PropModelInfo* PropLibrary::info(const std::string& id) const {
    auto it = index_.find(id);
    if (it == index_.end()) return nullptr;
    return &infos_[static_cast<size_t>(it->second)];
}

const PropModelInfo* PropLibrary::infoAt(int index) const {
    if (index < 0 || index >= static_cast<int>(infos_.size())) return nullptr;
    return &infos_[static_cast<size_t>(index)];
}

int PropLibrary::indexOf(const std::string& id) const {
    auto it = index_.find(id);
    return it == index_.end() ? -1 : it->second;
}

GltfModel* PropLibrary::modelAt(int index) {
    if (index < 0 || index >= static_cast<int>(infos_.size())) return nullptr;
    Entry& entry = entries_[static_cast<size_t>(index)];
    if (!entry.attempted) {
        entry.attempted = true;
        const std::string path =
            "assets/models/props/" + infos_[static_cast<size_t>(index)].file;
        entry.model = std::make_unique<GltfModel>();
        if (!entry.model->load(path)) {
            std::cerr << "[props] " << path << ": " << entry.model->error()
                      << std::endl;
            entry.model.reset();
        } else {
            entry.instance = std::make_unique<GltfInstance>();
            entry.instance->init(entry.model.get());
            entry.instance->setPose(-1, 0.0f, 0.0f);
            entry.instance->update();
        }
    }
    return entry.model.get();
}

GltfModel* PropLibrary::model(const std::string& id) {
    return modelAt(indexOf(id));
}

void PropLibrary::submit(Renderer& renderer, const Map& map) {
    for (const MapProp& prop : map.getProps()) {
        const int index = indexOf(prop.model);
        if (index < 0) continue;
        GltfModel* m = modelAt(index);
        if (!m) continue;
        Entry& entry = entries_[static_cast<size_t>(index)];
        if (!entry.instance) continue;

        glm::mat4 transform(1.0f);
        transform = glm::translate(transform, prop.position);
        transform = glm::rotate(transform, glm::radians(prop.yaw),
                                glm::vec3(0.0f, 1.0f, 0.0f));
        transform = glm::scale(transform, glm::vec3(prop.scale));
        renderer.submitMapModel(m, entry.instance.get(), transform);
    }
}
