#pragma once
#include <cstddef>
#include <string>
#include <vector>

namespace gitlet {
// Half-open coordinates in the original and replacement texts.
// Insertion [i,i) consumes no source line.
struct Edit {
    size_t first, last, begin, end;
};
struct TextMerge {
    std::string text;
    size_t conflicts = 0, editsLeft = 0, editsRight = 0;
};
std::vector<Edit> edits(const std::string& from, const std::string& to);
std::string diffText(const std::string& from, const std::string& to);
TextMerge reconcile(const std::string& base, const std::string& left, const std::string& right);
} // namespace gitlet
