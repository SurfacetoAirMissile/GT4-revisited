#pragma once

#include "gt4r/menu/save_editor.h"

#include <optional>
#include <string>

namespace gt4r {

// The common save identity and one independently uploadable section per endpoint. Each field is
// compact JSON so App can add the client envelope without copying game-specific extraction logic.
struct SaveSnapshotSet {
    std::string save_json;
    std::string status_json;
    std::string garage_json;
    std::string events_json;
};

// Reads the active GT mode runtime. The editor view caches disc names and event definitions while
// all changing values are read from the live GameState when build() is called.
class SaveSnapshotBuilder {
public:
    explicit SaveSnapshotBuilder(menu::Runtime& runtime);
    std::optional<SaveSnapshotSet> build();
    bool prepared() const { return prepared_; }

private:
    menu::Runtime& runtime_;
    menu::SaveEditor editor_;
    bool prepared_ = false;
};

} // namespace gt4r
