#pragma once

#include <algorithm>
#include <list>
#include <stdexcept>
#include <string>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace gitlet {
using Id = std::string;
using Distance = std::unordered_map<Id, size_t>;
using Edges = std::unordered_map<Id, std::vector<Id>>;

// A node is enqueued once per search. The same edge table serves both heads.
inline Distance distances(const Edges& parents, const Id& head) {
    Distance dist{{head, 0}};
    std::list<Id> queue{head};
    while (!queue.empty()) {
        Id v = queue.front();
        queue.pop_front();
        size_t next = dist.at(v) + 1;
        for (const Id& p : parents.at(v))
            if (dist.emplace(p, next).second) queue.push_back(p);
    }
    return dist;
}

struct Split {
    Id id;
    size_t left = 0, right = 0, candidates = 0;
};

inline Split splitPoint(const Edges& parents, const Id& a, const Id& b) {
    const auto x = distances(parents, a), y = distances(parents, b);
    std::unordered_set<Id> older;
    // Common ancestry is closed under taking parents. Marking just the
    // immediate parents of all common vertices removes every dominated one.
    for (const auto& [v, d] : x)
        if (y.count(v))
            for (const auto& p : parents.at(v)) older.insert(p);
    Split best;
    auto rank = [](size_t i, size_t j, const Id& v) {
        return std::make_tuple(std::max(i, j), i+j, v);
    };
    for (const auto& [v, i] : x) {
        auto it = y.find(v);
        if (it == y.end() || older.count(v)) continue;
        size_t j = it->second;
        ++best.candidates;
        if (best.id.empty() || rank(i,j,v) < rank(best.left,best.right,best.id)) {
            best.id = v;
            best.left = i;
            best.right = j;
        }
    }
    if (best.id.empty()) throw std::runtime_error("No valid common ancestor.");
    return best;
}

// Kahn's algorithm, with edges pointing from child to parent.
inline void checkAcyclic(const Edges& edges) {
    Distance degree;
    for (const auto& [v, ps] : edges) {
        degree.emplace(v, 0);
        for (const auto& p : ps) ++degree[p];
    }
    std::vector<Id> ready;
    for (const auto& [v, d] : degree)
        if (!d) ready.push_back(v);
    size_t count = 0;
    while (!ready.empty()) {
        Id v = ready.back();
        ready.pop_back();
        ++count;
        for (const auto& p : edges.at(v))
            if (!--degree.at(p)) ready.push_back(p);
    }
    if (count != degree.size()) throw std::runtime_error("Invalid commit graph.");
}
} // namespace gitlet
