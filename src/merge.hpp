#pragma once
#include "store.hpp"

namespace gitlet {
enum class Choice { Same, Ours, Theirs, Conflict };

// A missing file is represented by an empty ID (an empty blob still has an ID).
inline Choice choose(const Id& base, const Id& ours, const Id& theirs) {
    if (ours == theirs) return Choice::Same;
    if (ours == base) return Choice::Theirs;
    if (theirs == base) return Choice::Ours;
    return Choice::Conflict;
}

enum class Policy { Course, Mark, Lines };
void merge(Repo& repo, const std::string& name, Policy policy = Policy::Course, bool preview = false);
void finishMerge(Repo& r, bool abort);
Tree indexed(const Repo& r);
void syncRemote(Repo& repo, const std::string& command, const std::string& remote,
                const std::string& branch);
Commit snapshot(const Repo& repo, const std::string& message, Tree files, const Id& second = "");
} // namespace gitlet
