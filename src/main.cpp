#include "merge.hpp"
#include "lines.hpp"
#include <ctime>
#include <iomanip>
#include <iostream>

namespace gitlet {
using namespace std;
using Args=vector<string>;

static void stageFile(Repo& r, const string& file, bool remove) {
    checkFile(file);
    if (r.pending) require(r.pending->touched.count(file),"Only merge paths may be staged.");
    auto tracked=lookup(r.load(r.head()).files,file);
    auto& idx=r.stage;
    Batch tx(r.dir);
    if (remove) {
        Id staged=lookup(idx.add,file);
        bool added=idx.add.erase(file);
        require(added || !tracked.empty(),"No reason to remove the file.");
        if (!tracked.empty() || (r.pending && added)) {
            if (!tracked.empty()) idx.remove.insert(file);
            auto bytes=read(r.dir/file);
            if (bytes) require((!tracked.empty() && *bytes==r.blob(tracked)) || (added && *bytes==r.blob(staged)),
                               "Local modification would be overwritten: "+file);
            tx.put(r.dir/file,nullopt);
        }
    } else {
        auto bytes=read(r.dir/file);
        require(bool(bytes),"File does not exist.");
        if (r.pending && r.pending->unresolved.count(file)) {
            string data="\n"+*bytes+"\n";
            require(data.find("\n<<<<<<< HEAD\n")==string::npos &&
                    data.find("\n||||||| BASE\n")==string::npos &&
                    data.find("\n>>>>>>> OTHER\n")==string::npos,
                    "Conflict markers remain.");
        }
        r.storeBlob(*bytes);
        auto key=digest(*bytes);
        idx.remove.erase(file);
        if (key==tracked) idx.add.erase(file);
        else idx.add[file]=key;
    }
    if (r.pending) {
        r.pending->unresolved.erase(file);
        tx.put(r.meta/"MERGE",r.pending->encode());
    }
    r.saveIndex(tx,idx);
    tx.apply();
}

static void commit(Repo& r, const string& msg) {
    require(msg.find_first_not_of(" \t")!=string::npos,"Please enter a commit message.");
    require(!r.stage.empty(),"No changes added to the commit.");
    Tree files=r.load(r.head()).files;
    for (const auto& [name,id] : r.stage.add) {
        r.blob(id);
        files[name]=id;
    }
    for (const auto& name : r.stage.remove) files.erase(name);
    Id next=r.storeCommit(snapshot(r,msg,std::move(files)));
    Batch tx(r.dir);
    r.saveIndex(tx,{});
    r.setRef(tx,r.current,next);
    tx.apply();
    cout<<"commit "<<next<<"\n";
}

static void status(const Repo& r) {
    auto files=r.load(r.head()).files;
    if (r.pending) {
        cout<<"=== Merge in progress: "<<r.pending->name<<" ===\n";
        for (const auto& f : r.pending->unresolved) cout<<"unresolved  "<<f<<"\n";
    }
    cout<<"=== Branches ===\n";
    for (const auto& [name,id] : r.refs) cout<<(name==r.current?"*":"")<<name<<"\n";
    cout<<"\n=== Staged Files ===\n";
    for (const auto& [name,id] : r.stage.add) {
        cout<<name<<"\n";
        files[name]=id;
    }
    cout<<"\n=== Removed Files ===\n";
    for (const auto& name : r.stage.remove) {
        cout<<name<<"\n";
        files.erase(name);
    }
    cout<<"\n=== Modifications Not Staged For Commit ===\n";
    for (const auto& [name,id] : files) {
        auto bytes=read(r.dir/name);
        if (!bytes) cout<<name<<" (deleted)\n";
        else if (*bytes!=r.blob(id)) cout<<name<<" (modified)\n";
    }
    cout<<"\n=== Untracked Files ===\n";
    Names other;
    for (const auto& f : fs::directory_iterator(r.dir)) {
        auto name=f.path().filename().string();
        if (f.is_regular_file() && !files.count(name)) other.insert(name);
    }
    for (const auto& name : other) cout<<name<<"\n";
}

static void printCommit(const Id& id,const Commit& c) {
    cout<<"===\ncommit "<<id<<"\n";
    if (!c.second.empty()) cout<<"Merge: "<<c.parent<<" "<<c.second<<"\n";
    time_t t=stoll(c.time);
    auto stamp=gmtime(&t);
    require(stamp,"Invalid commit date.");
    cout<<"Date: "<<put_time(stamp,"%a %b %d %T %Y +0000")<<"\n"<<c.message<<"\n\n";
}

static void history(const Repo& r,const Args& args) {
    if (args[0]=="log") {
        unordered_set<Id> visited;
        for (Id id=r.head();!id.empty();) {
            require(visited.insert(id).second,"Cycle in history.");
            auto c=r.load(id);
            printCommit(id,c);
            id=c.parent;
        }
        return;
    }
    bool found=false;
    for (const auto& id : r.ids()) {
        auto c=r.load(id);
        if (args[0]=="find") {
            if (c.message==args[1]) { found=true; cout<<id<<"\n"; }
        } else if (args[0]=="graph") {
            cout<<id<<" <- "<<(c.parent.empty()?"ROOT":c.parent);
            if (!c.second.empty()) cout<<" + "<<c.second;
            cout<<"  "<<c.message;
            for (const auto& [k,v] : r.refs)
                if (v==id) cout<<" ["<<(k==r.current?"*":"")<<k<<"]";
            cout<<"\n";
        } else printCommit(id,c);
    }
    if (args[0]=="find") require(found,"Found no commit with that message.");
}

static void restore(Repo& r, const Args& args) {
    Batch tx(r.dir);
    if (args.size()>2) {
        require(args[args.size()-2]=="--","Incorrect operands.");
        const auto& file=args.back();
        checkFile(file);
        auto files=r.load(args.size()==3?r.head():r.resolve(args[1])).files;
        require(files.count(file),"File does not exist in that commit.");
        tx.put(r.dir/file,r.blob(files.at(file)));
    } else if (args[0]=="reset") {
        Id next=r.resolve(args[1]);
        r.planFiles(tx,r.load(r.head()).files,r.load(next).files,true);
        r.saveIndex(tx,{});
        r.setRef(tx,r.current,next);
    } else {
        const auto& target=args[1];
        require(r.refs.count(target),"No such branch exists.");
        require(target!=r.current,"No need to checkout the current branch.");
        require(r.stage.empty(),"You have uncommitted changes.");
        r.planFiles(tx,r.load(r.head()).files,r.load(r.refs.at(target)).files);
        tx.put(r.meta/"branches.txt",target+"\n");
    }
    tx.apply();
}

static void verify(const Repo& r) {
    Names ids=r.ids(), blobs;
    auto graph=r.graph(vector<Id>(ids.begin(),ids.end()));
    for (const auto& [name,id] : r.refs) require(graph.count(id),"Dangling branch.");
    for (const auto& [name,id] : r.stage.add) r.blob(id);
    for (const auto& e : fs::directory_iterator(r.meta/"blobs")) {
        if (unfinishedWrite(e.path())) continue;
        auto id=e.path().filename().string();
        r.blob(id);
        blobs.insert(id);
    }
    size_t links=0, merges=0;
    for (const Id& id : ids) {
        auto c=r.load(id);
        merges+=!c.second.empty();
        for (const auto& [name,object] : c.files) {
            require(blobs.count(object),"Missing blob: "+object);
            ++links;
        }
    }
    cout<<"OK  commits="<<ids.size()<<"  merges="<<merges<<"  blobs="<<blobs.size()
        <<"  file_refs="<<links<<"  branches="<<r.refs.size()<<"\n";
}

static void diffFile(const Repo& r,const string& name,bool staged) {
    checkFile(name);
    auto head=r.load(r.head()).files, index=indexed(r);
    auto get=[&](const Tree& t)->Bytes {
        return t.count(name)?Bytes(r.blob(t.at(name))):nullopt;
    };
    auto a=staged?get(head):get(index);
    auto b=staged?get(index):read(r.dir/name);
    require(a || b,"File does not exist.");
    if (a==b) return;
    auto patch=diffText(a.value_or(""),b.value_or(""));
    cout<<"--- "<<(a?(staged?"HEAD/":"index/")+name:"/dev/null")<<"\n"
        <<"+++ "<<(b?(staged?"index/":"work/")+name:"/dev/null")<<"\n"<<patch;
}

static void run(const Args& a) {
    require(!a.empty(),"Please enter a command.");
    const auto& op=a[0];
    if (op=="help") {
        cout<<"gitlet init | add FILE | rm FILE | commit MESSAGE | status\n"
              "       log | global-log | find MESSAGE | graph | fsck\n"
              "       branch NAME | rm-branch NAME | reset ID\n"
              "       checkout NAME | checkout [ID] -- FILE\n"
              "       diff [--staged] FILE | preview [--auto] NAME\n"
              "       merge [--mark|--auto] NAME | merge --continue | merge --abort\n"
              "       add-remote NAME PATH/.gitlet | rm-remote NAME\n"
              "       push REMOTE BRANCH | fetch REMOTE BRANCH | pull REMOTE BRANCH\n";
        return;
    }
    auto count=[&](size_t n){require(a.size()==n,"Incorrect operands.");};
    if (op=="init") { count(1); Repo::init(); return; }
    Repo r(fs::current_path());
    bool finish=op=="merge" && a.size()==2 && (a[1]=="--abort" || a[1]=="--continue");
    if (finish) { finishMerge(r,a[1]=="--abort"); return; }
    static const Names duringMerge{"add","rm","status","diff","log","graph","global-log","find","fsck"};
    require(!r.pending || duringMerge.count(op),"Merge in progress. Use merge --continue or merge --abort.");
    if (op=="diff") {
        bool staged=a.size()==3 && a[1]=="--staged";
        count(staged?3:2);
        diffFile(r,a.back(),staged);
    } else if (op=="add" || op=="rm") { count(2); stageFile(r,a[1],op=="rm"); }
    else if (op=="commit") {
        require(a.size()>1,"Please enter a commit message.");
        count(2); commit(r,a[1]);
    } else if (op=="status") { count(1); status(r); }
    else if (op=="fsck") { count(1); verify(r); }
    else if (op=="log" || op=="global-log" || op=="find" || op=="graph") {
        count(op=="find"?2:1); history(r,a);
    } else if (op=="branch" || op=="rm-branch") {
        count(2);
        const auto& name=a[1];
        checkName(name,op=="rm-branch");
        Batch tx(r.dir);
        if (op=="branch") {
            require(!r.refs.count(name),"A branch with that name already exists.");
            r.setRef(tx,name,r.head());
        } else {
            require(r.refs.count(name),"A branch with that name does not exist.");
            require(name!=r.current,"Cannot remove the current branch.");
            tx.put(r.meta/"branches"/name,nullopt);
        }
        tx.apply();
    } else if (op=="reset" || op=="checkout") {
        if (op=="reset") count(2);
        require(a.size()>=2 && a.size()<=4,"Incorrect operands.");
        restore(r,a);
    } else if (op=="merge" || op=="preview") {
        bool mark=op=="merge" && a.size()==3 && a[1]=="--mark";
        bool lines=a.size()==3 && a[1]=="--auto";
        count(mark||lines?3:2);
        merge(r,a.back(),lines?Policy::Lines:mark?Policy::Mark:Policy::Course,op=="preview");
    } else if (op=="add-remote" || op=="rm-remote") {
        count(op=="add-remote"?3:2);
        checkName(a[1]);
        if (op=="add-remote") {
            checkText(a[2]);
            require(!r.remotes.count(a[1]),"A remote with that name already exists.");
            r.remotes[a[1]]=a[2];
        } else require(r.remotes.erase(a[1]),"A remote with that name does not exist.");
        r.saveRemotes();
    } else if (op=="push" || op=="fetch" || op=="pull") {
        count(3); syncRemote(r,op,a[1],a[2]);
    } else throw runtime_error("No command with that name exists.");
}
} // namespace gitlet

int main(int argc,char** argv) {
    try { gitlet::run({argv+1,argv+argc}); }
    catch (const std::exception& e) { std::cerr<<e.what()<<'\n'; return 1; }
    return 0;
}
