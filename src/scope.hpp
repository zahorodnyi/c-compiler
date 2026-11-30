#pragma once

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace cc {

template <typename T>
class ScopeStack {
public:
    void push() { scopes_.emplace_back(); }
    void pop() { scopes_.pop_back(); }
    void clear() { scopes_.clear(); }

    bool declare(const std::string& name, T value) {
        return scopes_.back().emplace(name, std::move(value)).second;
    }

    T* lookup(const std::string& name) {
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            if (auto found = it->find(name); found != it->end()) {
                return &found->second;
            }
        }
        return nullptr;
    }

    const T* lookup(const std::string& name) const {
        for (auto it = scopes_.rbegin(); it != scopes_.rend(); ++it) {
            if (auto found = it->find(name); found != it->end()) {
                return &found->second;
            }
        }
        return nullptr;
    }

private:
    std::vector<std::unordered_map<std::string, T>> scopes_;
};

} // namespace cc
