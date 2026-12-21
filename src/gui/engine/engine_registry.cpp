#include "gui/engine/engine_registry.h"

#include <utility>

#include "gui/engine/hifi/hifi_rack_engine.h"

namespace mycds::gui {

EngineRegistry::EngineRegistry() {
    register_engine(
        UiEngineDescriptor{
            .id = "hifi_rack",
            .display_name = "Hi-Fi Component Rack",
            .description = "Brushed-metal faceplate with 7-segment display, 24-LED VU meter, and rotary knobs.",
        },
        []() { return std::make_unique<HiFiRackEngine>(); });
}

void EngineRegistry::register_engine(UiEngineDescriptor descriptor, Factory factory) {
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].descriptor.id == descriptor.id) {
            entries_[i].descriptor = descriptor;
            entries_[i].factory = std::move(factory);
            descriptors_[i] = descriptor;
            return;
        }
    }
    descriptors_.push_back(descriptor);
    entries_.push_back(Entry{descriptor, std::move(factory)});
}

const std::vector<UiEngineDescriptor>& EngineRegistry::descriptors() const noexcept {
    return descriptors_;
}

const UiEngineDescriptor* EngineRegistry::find_descriptor(std::string_view id) const noexcept {
    for (const auto& d : descriptors_) {
        if (d.id == id) {
            return &d;
        }
    }
    return nullptr;
}

std::unique_ptr<IUiEngine> EngineRegistry::create_engine(std::string_view id) const {
    for (const auto& e : entries_) {
        if (e.descriptor.id == id && e.factory) {
            return e.factory();
        }
    }
    return nullptr;
}

std::unique_ptr<IUiEngine> EngineRegistry::create_engine_or_default(std::string_view id) const {
    if (auto eng = create_engine(id)) {
        return eng;
    }
    if (!entries_.empty() && entries_.front().factory) {
        return entries_.front().factory();
    }
    return nullptr;
}

EngineRegistry& GetEngineRegistry() {
    static EngineRegistry s_registry;
    return s_registry;
}

} // namespace mycds::gui
