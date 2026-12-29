#pragma once

#include "graph.hpp"
#include <filesystem>
#include <string_view>
#include <map>
#include <optional>
#include <set>

namespace gitlet {
namespace fs = std::filesystem;
using Tree = std::map<std::string, Id>;
using Names = std::set<std::string>;
using Bytes = std::optional<std::string>;
inline const Id root = "00000000";

struct Commit {
    Id parent, second;
    std::string time, message, branch;
    Tree files;
    std::vector<Id> parents() const;
    std::string payload() const;
    Id id() const;
};

struct Index {
    Tree add;
    Names remove;
    bool empty() const { return add.empty() && remove.empty(); }
};

void require(bool ok, const std::string& message);
void checkFile(const std::string& name);
void checkName(const std::string& name, bool tracking = false);
void checkText(const std::string& text);
Id digest(std::string_view data);
Id lookup(const Tree& t, const std::string& key);
bool unfinishedWrite(const fs::path& p);
Bytes read(const fs::path& p);
std::string mustRead(const fs::path& p);

// Changes are planned before installation. An ordinary write failure rolls
// back the installed prefix. Immutable objects never need to be rolled back.
class Batch {
    struct Change { fs::path path; Bytes before, after; };
    std::vector<Change> entries;
    fs::path base;
public:
    explicit Batch(const fs::path& dir):base(dir) {}
    static void recover(const fs::path& dir);
    void put(const fs::path& p, Bytes data);
    void apply();
};

struct Pending {
    Id head, second;
    std::string name;
    Names unresolved, touched;
    std::string encode() const;
};

class Repo {
    int lockFd = -1;
public:
    const fs::path dir, meta;
    std::string current;
    Tree refs, remotes;
    Index stage;
    std::optional<Pending> pending;
    static void init();
    explicit Repo(const fs::path& folder);
    ~Repo();
    Repo(const Repo&) = delete;
    Repo& operator=(const Repo&) = delete;
    Id head() const { return refs.at(current); }
    Id resolve(const Id& prefix) const;
    Names ids() const;
    Commit load(const Id& id) const;
    std::string blob(const Id& id) const;
    void storeBlob(const std::string& data) const;
    Id storeCommit(const Commit& c) const;
    Edges graph(std::vector<Id> todo, bool full = false) const;
    void saveIndex(Batch& batch, const Index& next) const;
    void saveRemotes() const;
    void setRef(Batch& batch, const std::string& name, const Id& id) const;
    void planFiles(Batch& batch, const Tree& from, const Tree& to,
                   bool reset = false) const;
};
} // namespace gitlet
