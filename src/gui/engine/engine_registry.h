#pragma once

#include <functional>
#include <memory>
#include <string_view>
#include <vector>

#include "gui/engine/ui_engine.h"

namespace mycds::gui {

/// Registry of available UI engines (factories + descriptors).
class EngineRegistry {
public:
    using Factory = std::function<std::unique_ptr<IUiEngine>()>;

    EngineRegistry();

    void register_engine(UiEngineDescriptor descriptor, Factory factory);

    [[nodiscard]] const std::vector<UiEngineDescriptor>& descriptors() const noexcept;
    [[nodiscard]] const UiEngineDescriptor* find_descriptor(std::string_view id) const noexcept;
    [[nodiscard]] std::unique_ptr<IUiEngine> create_engine(std::string_view id) const;
    [[nodiscard]] std::unique_ptr<IUiEngine> create_engine_or_default(std::string_view id) const;

private:
    struct Entry {
        UiEngineDescriptor descriptor{};
        Factory factory{};
    };
    std::vector<Entry> entries_{};
    std::vector<UiEngineDescriptor> descriptors_{};
};

/// Accesses the process-wide default UI engine registry.
[[nodiscard]] EngineRegistry& GetEngineRegistry();

} // namespace mycds::gui
