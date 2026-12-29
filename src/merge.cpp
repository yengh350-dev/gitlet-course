#include "merge.hpp"
#include "lines.hpp"
#include <ctime>
#include <iostream>

namespace gitlet {
using namespace std;

Commit snapshot(const Repo& repo, const string& message, Tree files, const Id& second) {
    checkText(message);
    return {repo.head(),second,to_string(time(nullptr)),message,repo.current,std::move(files)};
}

static string marked(Repo& r, const Id& a, const Id& b) {
    auto side=[&](const Id& id) {
        string s=id.empty()?"":r.blob(id);
        require(s.find('\0')==string::npos,"Cannot mark a binary conflict.");
        if (!s.empty() && s.back()!='\n') s+='\n';
        return s;
    };
    return "<<<<<<< HEAD\n"+side(a)+"=======\n"+side(b)+">>>>>>>\n";
}

Tree indexed(const Repo& r) {
    Tree t=r.load(r.head()).files;
    for (const auto& [file,id] : r.stage.add) t[file]=id;
    for (const auto& file : r.stage.remove) t.erase(file);
    return t;
}

// A pending merge owns only paths changed by the plan. Unrelated edits survive.
static void suspendMerge(const Repo& r, Batch& tx, const Tree& before, const Tree& after,
                         Pending& pending) {
    Index next;
    for (const auto& [name,id] : after) if (lookup(before,name)!=id) {
        next.add[name]=id;
        pending.touched.insert(name);
    }
    for (const auto& [name,id] : before) if (!after.count(name)) {
        next.remove.insert(name);
        pending.touched.insert(name);
    }
    // Even if an existing untracked file equals the incoming content, an
    // abort must not silently delete it. Require the pre-merge snapshot here.
    for (const auto& file : pending.touched) {
        Bytes original;
        if (before.count(file)) original=r.blob(before.at(file));
        require(read(r.dir/file)==original,"Merge would claim local changes: "+file);
    }
    r.saveIndex(tx,next);
    tx.put(r.meta/"MERGE",pending.encode());
    tx.apply();
    cout<<"Paused: "<<pending.unresolved.size()<<" unresolved file(s). "
        <<"Edit and add, then merge --continue, or merge --abort.\n";
}

void finishMerge(Repo& r, bool abort) {
    require(r.pending.has_value(),"No merge in progress.");
    const Pending& p=*r.pending;
    require(abort || p.unresolved.empty(),"Resolve all conflicts first.");
    auto result=indexed(r);
    for (const auto& file : p.touched) {
        Bytes expected;
        if (result.count(file)) expected=r.blob(result.at(file));
        require(read(r.dir/file)==expected,"Unstaged edit in merge path: "+file);
    }
    Batch tx(r.dir);
    if (abort) {
        r.planFiles(tx,result,r.load(p.head).files);
    } else {
        r.load(p.second);
        auto c=snapshot(r,"Merged "+p.name+" into "+r.current+".",std::move(result),p.second);
        r.setRef(tx,r.current,r.storeCommit(c));
    }
    r.saveIndex(tx,{});
    tx.put(r.meta/"MERGE",nullopt);
    tx.apply();
    cout<<(abort?"Merge aborted.":"Merge completed.")<<"\n";
}

void merge(Repo& r, const string& name, Policy policy, bool preview) {
    require(r.refs.count(name),"A branch with that name does not exist.");
    require(name!=r.current,"Cannot merge a branch with itself.");
    require(preview || r.stage.empty(),"You have uncommitted changes.");
    const Id a=r.head(), b=r.refs.at(name);
    auto split=splitPoint(r.graph({a,b}),a,b);
    cout<<"base "<<split.id<<"  distances "<<split.left<<"/"<<split.right
        <<"  candidates "<<split.candidates<<"\n";
    if (split.id==b) {
        cout<<"Given branch is an ancestor of the current branch.\n";
        return;
    }
    Tree base=r.load(split.id).files, left=r.load(a).files, right=r.load(b).files;
    Batch tx(r.dir);
    if (split.id==a) {
        if (preview) { cout<<"fast-forward to "<<b<<"\n"; return; }
        r.planFiles(tx,left,right);
        r.setRef(tx,r.current,b);
        tx.apply();
        cout<<"Current branch fast-forwarded.\n";
        return;
    }
    Tree result;
    Names paths;
    for (auto tree : {&base,&left,&right})
        for (const auto& f : *tree) paths.insert(f.first);
    Pending pending{a,b,name,{},{}};
    map<string,string> generated;
    size_t conflicts=0;
    for (const auto& path : paths) {
        Id o=lookup(base,path), x=lookup(left,path), y=lookup(right,path);
        Choice pick=choose(o,x,y);
        Id value=x;
        string action="same";
        if (pick==Choice::Ours) action="ours";
        if (pick==Choice::Theirs) { action="theirs"; value=y; }
        if (pick==Choice::Conflict) {
            action="conflict";
            value=y;
            if (policy==Policy::Lines) {
                require(!x.empty() && !y.empty(),"Delete/modify conflict: "+path);
                auto m=reconcile(o.empty()?"":r.blob(o),r.blob(x),r.blob(y));
                if (m.conflicts) pending.unresolved.insert(path);
                action=m.conflicts ? "overlap" : "combined";
                cout<<"edits "<<m.editsLeft<<"/"<<m.editsRight
                    <<"  overlaps "<<m.conflicts<<"  "<<path<<"\n";
                value=digest(m.text);
                generated[path]=std::move(m.text);
            } else {
                ++conflicts;
                if (policy==Policy::Mark && !preview) {
                    generated[path]=marked(r,x,y);
                    value=digest(generated.at(path));
                }
            }
        }
        if (!value.empty()) result[path]=value;
        if (preview || pick==Choice::Conflict)
            cout<<action<<"  "<<path<<"\n";
    }
    if (preview) return;
    for (const auto& [file,bytes] : generated) r.storeBlob(bytes);
    r.planFiles(tx,left,result);
    if (!pending.unresolved.empty()) {
        suspendMerge(r,tx,left,result,pending);
        return;
    }
    auto c=snapshot(r,"Merged "+name+" into "+r.current+".",std::move(result),b);
    Id next=r.storeCommit(c);
    r.setRef(tx,r.current,next);
    tx.apply();
    cout<<"merge "<<next<<"  parents "<<a<<" "<<b<<"\n";
    if (conflicts) cout<<(policy==Policy::Mark?"Encountered a merge conflict.":"Conflict policy: theirs.")<<"\n";
}

// Transfer the full reachable closure, including second parents. Destination
// names are published only after checking the bytes of existing objects.
static void transfer(const Repo& src, Repo& dst, const Edges& edges) {
    unordered_set<Id> seen;
    for (const auto& [key, ps] : edges) {
        Commit c=src.load(key);
        for (const auto& [file, id] : c.files)
            if (seen.insert(id).second) dst.storeBlob(src.blob(id));
        dst.storeCommit(c);
    }
}

void syncRemote(Repo& r, const string& cmd, const string& remote, const string& branch) {
    checkName(remote);
    checkName(branch);
    require(r.remotes.count(remote),"A remote with that name does not exist.");
    fs::path meta=fs::absolute(r.remotes.at(remote)).lexically_normal();
    if (meta.filename().empty()) meta=meta.parent_path();
    require(meta.filename()==".gitlet" && fs::is_directory(fs::symlink_status(meta)),
            "Remote directory not found.");
    require(!fs::equivalent(meta,r.meta),"Cannot sync a repository with itself.");
    Repo other(meta.parent_path());
    Batch tx(cmd=="push" ? other.dir : r.dir);
    if (cmd=="push") {
        require(!other.pending,"Remote merge in progress.");
        auto edges=r.graph({r.head()});
        require(!other.refs.count(branch) || edges.count(other.refs.at(branch)),
                "Please pull down remote changes before pushing.");
        transfer(r,other,edges);
        if (other.current==branch) {
            require(other.stage.empty(),"Remote index is not empty.");
            other.planFiles(tx,other.load(other.head()).files,r.load(r.head()).files);
        }
        other.setRef(tx,branch,r.head());
        tx.apply();
        cout<<"pushed "<<r.head()<<" -> "<<remote<<"/"<<branch<<"\n";
    } else {
        require(other.refs.count(branch),"That remote does not have that branch.");
        string name=remote+"/"+branch;
        Id id=other.refs.at(branch);
        require(r.current!=name,"Switch off the tracking branch before fetching.");
        transfer(other,r,other.graph({id}));
        r.setRef(tx,name,id);
        tx.apply();
        r.refs[name]=id;
        cout<<"fetched "<<name<<" "<<id<<"\n";
        if (cmd=="pull") merge(r,name);
    }
}
} // namespace gitlet
