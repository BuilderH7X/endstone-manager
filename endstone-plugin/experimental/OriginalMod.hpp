#pragma once

#include <string>
#include <utility>

// Original fixture for the source adapter. The mod owns its data and uses no game object types.
class OriginalMod {
public:
    void load(std::string label) { label_ = std::move(label); }
    void enable() { enabled_ = true; }
    void disable() { enabled_ = false; }

    std::string status() const { return enabled_ ? "Source adapter fixture: " + label_ : "Source adapter inactive"; }

private:
    std::string label_;
    bool enabled_ = false;
};
