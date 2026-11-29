#include "routing/AppPlacement.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace spudmix {

namespace {
bool allDigits(const char* s) {
    if (s == nullptr || *s == '\0' || std::strlen(s) > 19) return false;
    return std::all_of(s, s + std::strlen(s), [](unsigned char c) { return std::isdigit(c) != 0; });
}
}  // namespace

std::optional<std::string> retargetByName(const char* key, const char* value, const OwnDevices& own) {
    if (key == nullptr || !allDigits(value)) return std::nullopt;  // already a name, empty, or deleted
    const auto number = std::strtoull(value, nullptr, 10);
    if (std::strcmp(key, "target.object") == 0) {
        // target.object holds a serial (or, from older clients, an id).
        if (auto it = own.bySerial.find(number); it != own.bySerial.end()) return it->second;
        if (number <= UINT32_MAX) {
            if (auto it = own.byId.find(static_cast<std::uint32_t>(number)); it != own.byId.end()) return it->second;
        }
    } else if (std::strcmp(key, "target.node") == 0 && number <= UINT32_MAX) {
        if (auto it = own.byId.find(static_cast<std::uint32_t>(number)); it != own.byId.end()) return it->second;
    }
    return std::nullopt;
}

AppPlacement::AppPlacement(pw_core* core, std::string prefix) : core_(core), prefix_(std::move(prefix)) {
    static const pw_registry_events kRegistryEvents = {
        .version = PW_VERSION_REGISTRY_EVENTS,
        .global = &AppPlacement::onGlobal,
        .global_remove = &AppPlacement::onGlobalRemove,
    };
    registry_ = pw_core_get_registry(core_, PW_VERSION_REGISTRY, 0);
    pw_registry_add_listener(registry_, &registryListener_, &kRegistryEvents, this);
}

AppPlacement::~AppPlacement() {
    if (metadata_ != nullptr) {
        spa_hook_remove(&metadataListener_);
        pw_proxy_destroy(reinterpret_cast<pw_proxy*>(metadata_));
    }
    if (registry_ != nullptr) {
        spa_hook_remove(&registryListener_);
        pw_proxy_destroy(reinterpret_cast<pw_proxy*>(registry_));
    }
}

void AppPlacement::onGlobal(void* data, std::uint32_t id, std::uint32_t /*permissions*/, const char* type,
                            std::uint32_t /*version*/, const spa_dict* props) {
    auto* self = static_cast<AppPlacement*>(data);
    if (props == nullptr) return;
    if (std::strcmp(type, PW_TYPE_INTERFACE_Node) == 0) {
        const char* name = spa_dict_lookup(props, PW_KEY_NODE_NAME);
        if (name == nullptr || std::strncmp(name, self->prefix_.c_str(), self->prefix_.size()) != 0) return;
        self->own_.byId[id] = name;
        if (const char* serial = spa_dict_lookup(props, PW_KEY_OBJECT_SERIAL); allDigits(serial)) {
            self->own_.bySerial[std::strtoull(serial, nullptr, 10)] = name;
        }
        self->recheckAll();  // a target we could not resolve may point here
        return;
    }
    if (std::strcmp(type, PW_TYPE_INTERFACE_Metadata) == 0 && self->metadata_ == nullptr) {
        const char* mname = spa_dict_lookup(props, PW_KEY_METADATA_NAME);
        if (mname == nullptr || std::strcmp(mname, "default") != 0) return;
        static const pw_metadata_events kMetadataEvents = {
            .version = PW_VERSION_METADATA_EVENTS,
            .property = &AppPlacement::onProperty,
        };
        self->metadata_ = static_cast<pw_metadata*>(
            pw_registry_bind(self->registry_, id, PW_TYPE_INTERFACE_Metadata, PW_VERSION_METADATA, 0));
        self->metadataId_ = id;
        pw_metadata_add_listener(self->metadata_, &self->metadataListener_, &kMetadataEvents, self);
    }
}

void AppPlacement::onGlobalRemove(void* data, std::uint32_t id) {
    auto* self = static_cast<AppPlacement*>(data);
    if (auto it = self->own_.byId.find(id); it != self->own_.byId.end()) {
        const std::string name = it->second;
        self->own_.byId.erase(it);
        std::erase_if(self->own_.bySerial, [&](const auto& kv) { return kv.second == name; });
    }
    // A stream that went away: forget its unresolved targets.
    std::erase_if(self->pending_, [id](const auto& kv) { return kv.first.first == id; });
    if (self->metadata_ != nullptr && id == self->metadataId_) {
        spa_hook_remove(&self->metadataListener_);
        pw_proxy_destroy(reinterpret_cast<pw_proxy*>(self->metadata_));
        self->metadata_ = nullptr;
    }
}

int AppPlacement::onProperty(void* data, std::uint32_t subject, const char* key, const char* /*type*/,
                             const char* value) {
    auto* self = static_cast<AppPlacement*>(data);
    if (key == nullptr) {  // all metadata of the subject cleared
        std::erase_if(self->pending_, [subject](const auto& kv) { return kv.first.first == subject; });
        return 0;
    }
    if (std::strcmp(key, "target.object") != 0 && std::strcmp(key, "target.node") != 0) return 0;
    self->pending_.erase({subject, key});
    if (value != nullptr) self->consider(subject, key, value);
    return 0;
}

void AppPlacement::consider(std::uint32_t subject, const std::string& key, const std::string& value) {
    if (metadata_ == nullptr) return;
    const auto name = retargetByName(key.c_str(), value.c_str(), own_);
    if (!name) {
        if (allDigits(value.c_str())) pending_[{subject, key}] = value;  // maybe a device not seen yet
        return;
    }
    // By name: WirePlumber re-links the app when a device with this name comes
    // back. The numeric target.node is dropped: ids are reused by new objects.
    pw_metadata_set_property(metadata_, subject, "target.object", nullptr, name->c_str());
    pw_metadata_set_property(metadata_, subject, "target.node", nullptr, nullptr);
    ++rewrites_;
}

void AppPlacement::recheckAll() {
    const auto copy = pending_;
    for (const auto& [where, value] : copy) {
        if (retargetByName(where.second.c_str(), value.c_str(), own_)) {
            pending_.erase(where);
            consider(where.first, where.second, value);
        }
    }
}

}  // namespace spudmix
