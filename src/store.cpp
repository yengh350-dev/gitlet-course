#include "store.hpp"
#include <cerrno>
#include <fcntl.h>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <sys/file.h>
#include <unistd.h>

namespace gitlet {
using namespace std;

void require(bool ok, const string& message) {
    if (!ok) throw runtime_error(message);
}

void checkText(const string& text) {
    require(!text.empty() && text.find_first_of("\r\n\0",0,3)==string::npos,
            "Invalid text field.");
}

void checkFile(const string& name) {
    checkText(name);
    require(name!="." && name!=".." && name!=".gitlet" &&
            name.find_first_of("/\\")==string::npos, "Expected a top-level file.");
}

void checkName(const string& name, bool tracking) {
    size_t pos = name.find('/');
    if (tracking && pos != string::npos) {
        checkName(name.substr(0,pos));
        checkName(name.substr(pos+1));
        return;
    }
    checkFile(name);
    require(name.find_first_of(" \t")==string::npos && name[0]!='.',
            "Invalid branch or remote name.");
}

Id digest(string_view data) {
    uint32_t h = 5381;
    for (unsigned char ch : data) h = h*33u + ch;
    ostringstream out;
    out << hex << setfill('0') << setw(8) << h;
    return out.str();
}

static void validId(const Id& id) {
    require(id.size()==8 && id.find_first_not_of("0123456789abcdef")==string::npos,
            "Invalid object ID.");
}

Id lookup(const Tree& t, const string& name) {
    auto it = t.find(name);
    return it == t.end() ? "" : it->second;
}

Bytes read(const fs::path& p) {
    auto status = fs::symlink_status(p);
    if (!fs::exists(status)) return nullopt;
    require(fs::is_regular_file(status), "Not a regular file: "+p.filename().string());
    ifstream in(p, ios::binary | ios::ate);
    auto n = in.tellg();
    require(n >= 0,"Cannot open "+p.string());
    string data(static_cast<size_t>(n), '\0');
    in.seekg(0);
    require(bool(in.read(data.data(), n)), "Read failed: "+p.string());
    return data;
}

string mustRead(const fs::path& p) {
    Bytes data = read(p);
    require(data.has_value(), "Missing file: "+p.filename().string());
    return std::move(*data);
}

bool unfinishedWrite(const fs::path& p) {
    auto name=p.filename().string();
    return name.size()==15 && name.rfind(".writing-",0)==0;
}

static void install(const fs::path& p, const Bytes& data) {
    if (!data) { fs::remove(p); return; }
    string tmp = (p.parent_path()/".writing-XXXXXX").string();
    int fd = mkstemp(tmp.data());
    require(fd>=0, "Cannot create temporary file.");
    try {
        size_t off = 0;
        while (off < data->size()) {
            ssize_t n = write(fd, data->data()+off, data->size()-off);
            if (n<0 && errno==EINTR) continue;
            require(n>0,"Write failed.");
            off += size_t(n);
        }
        int ok = close(fd);
        fd = -1;
        require(ok==0,"Close failed.");
        fs::rename(tmp,p);
    } catch (...) {
        if (fd>=0) close(fd);
        unlink(tmp.c_str());
        throw;
    }
}

void Batch::put(const fs::path& p, Bytes after) {
    auto before = read(p);
    if (before!=after) entries.push_back({p, std::move(before), std::move(after)});
}

// Undo records use length-prefixed binary fields, so NUL and LF in blobs
// cannot terminate a record. Only paths that Batch is allowed to change
// can be restored. Recovery takes place while holding the repository lock.
static void verifyPath(const fs::path& dir,const string& key) {
    if (key.find('/')==string::npos) { checkFile(key); return; }
    if (key==".gitlet/branches.txt" || key==".gitlet/MERGE" ||
        key==".gitlet/staging/staging.txt" || key==".gitlet/staging/objects.txt") return;
    const string prefix=".gitlet/branches/";
    require(key.rfind(prefix,0)==0,"Invalid transaction path.");
    string branch=key.substr(prefix.size());
    checkName(branch,true);
    if (branch.find('/')!=string::npos)
        require(fs::is_directory(fs::symlink_status((dir/key).parent_path())),
                "Invalid tracking directory.");
}

static void pack(string& out,const Bytes& value) {
    if (!value) out+="-\n";
    else { out+=to_string(value->size())+"\n"; out+=*value; }
}

static Bytes unpack(string_view& data) {
    size_t n=data.find('\n');
    require(n>0 && n<=20,"Invalid journal field.");
    string len(data.substr(0,n));
    data.remove_prefix(n+1);
    if (len=="-") return nullopt;
    require(len.find_first_not_of("0123456789")==string::npos,"Bad journal length.");
    auto bytes=stoull(len);
    require(bytes<=data.size(),"Truncated journal.");
    string result(data.substr(0,bytes));
    data.remove_prefix(bytes);
    return result;
}

void Batch::recover(const fs::path& dir) {
    const auto journal=dir/".gitlet/undo";
    auto raw=read(journal);
    if (!raw) return;
    string_view data(*raw);
    require(data.size()>12 && data.substr(0,4)=="GL1\n" &&
            digest(data.substr(12))==data.substr(4,8),"Damaged transaction journal.");
    data.remove_prefix(12);
    vector<Change> entries;
    Names unique;
    while (!data.empty()) {
        auto key=unpack(data);
        require(key && unique.insert(*key).second,"Duplicate or missing journal path.");
        verifyPath(dir,*key);
        Change item{dir/ *key,unpack(data),unpack(data)};
        auto disk=read(item.path);
        require(disk==item.before || disk==item.after,
                "Recovery stopped: file edited after interruption: "+*key);
        if (disk!=item.before) entries.push_back(std::move(item));
    }
    // A second interruption is harmless: restored paths match 'before'.
    for (auto it=entries.rbegin();it!=entries.rend();++it)
        install(it->path,it->before);
    fs::remove(journal);
}

void Batch::apply() {
    if (entries.empty()) return;
    string payload;
    for (const auto& e : entries) {
        string key=e.path.lexically_relative(base).generic_string();
        verifyPath(base,key);
        require(read(e.path)==e.before,"File changed during operation.");
        pack(payload,key);
        pack(payload,e.before);
        pack(payload,e.after);
    }
    const auto journal=base/".gitlet/undo";
    install(journal,"GL1\n"+digest(payload)+payload);
    try {
#ifdef GITLET_TEST_FAULTS
        const char* failure=getenv("GITLET_STOP_AFTER");
        int count=0;
        if (failure && atoi(failure)==0) _exit(86);
#endif
        for (const auto& e : entries) {
            require(read(e.path)==e.before,"File changed during operation.");
            install(e.path,e.after);
#ifdef GITLET_TEST_FAULTS
            if (failure && ++count==atoi(failure)) _exit(86);
#endif
        }
        fs::remove(journal);
    } catch (...) {
        recover(base);
        throw;
    }
}

vector<Id> Commit::parents() const {
    if (parent.empty()) return {};
    if (second.empty()) return {parent};
    return {parent,second};
}

string Commit::payload() const {
    string s = "parent:"+parent+"\nmerge_parent:"+second+"\ntimestamp:"+time+
        "\nmessage:"+message+"\nbranch:"+branch+"\n";
    for (const auto& [name, id] : files) s+="file:"+name+" "+id+"\n";
    return s;
}

static const Commit initial{"","","0","initial commit","master",{}};

Id Commit::id() const {
    if (parent.empty()) {
        require(payload()==initial.payload(),"Invalid root commit.");
        return root;
    }
    Id key = digest(payload());
    require(key!=root,"Reserved commit ID. Change the message.");
    return key;
}

static void immutable(const fs::path& p, const string& data) {
    auto before = read(p);
    if (before) require(*before==data,"Object collision or corruption: "+p.filename().string());
    else install(p,data);
}

Id Repo::storeCommit(const Commit& c) const {
    Id key = c.id();
    immutable(meta/"commits"/key, "hash:"+key+"\n"+c.payload());
    return key;
}

void Repo::storeBlob(const string& data) const {
    immutable(meta/"blobs"/digest(data),data);
}

string Repo::blob(const Id& id) const {
    validId(id);
    auto data = mustRead(meta/"blobs"/id);
    require(digest(data)==id, "Corrupt blob: "+id);
    return data;
}

Commit Repo::load(const Id& id) const {
    validId(id);
    string raw = mustRead(meta/"commits"/id);
    istringstream in(raw);
    string line;
    auto field = [&](const string& key) {
        require(getline(in,line) && line.rfind(key,0)==0,"Invalid commit: "+id);
        return line.substr(key.size());
    };
    require(field("hash:")==id,"Wrong commit ID.");
    Commit c;
    c.parent = field("parent:");
    c.second = field("merge_parent:");
    c.time = field("timestamp:");
    c.message = field("message:");
    c.branch = field("branch:");
    checkName(c.branch,true);
    checkText(c.message);
    require(!c.time.empty() && c.time.find_first_not_of("0123456789")==string::npos,
            "Invalid timestamp.");
    if (!c.parent.empty()) validId(c.parent);
    if (!c.second.empty()) validId(c.second);
    while (getline(in,line)) {
        auto split = line.rfind(' ');
        require(line.rfind("file:",0)==0 && split!=string::npos && split>5,"Bad file record.");
        string name = line.substr(5,split-5), key = line.substr(split+1);
        checkFile(name);
        validId(key);
        c.files[name] = key;
    }
    require(c.id()==id && raw=="hash:"+id+"\n"+c.payload(),"Corrupt commit: "+id);
    return c;
}

void Repo::init() {
    const fs::path meta=".gitlet";
    require(!fs::exists(fs::symlink_status(meta)) && fs::create_directory(meta),
            "A Gitlet version-control system already exists in the current directory.");
    for (auto folder : {"commits","branches","blobs","staging","remotes"})
        fs::create_directory(meta/folder);
    install(meta/"commits"/root,"hash:"+root+"\n"+initial.payload());
    install(meta/"branches/master",root+"\n");
    install(meta/"branches.txt","master\n");
    for (auto p : {"staging/staging.txt","staging/objects.txt","remotes.txt"})
        install(meta/p,"");
}

string Pending::encode() const {
    string data=head+"\n"+second+"\n"+name+"\n";
    for (const auto& path : touched)
        data+=(unresolved.count(path)?"?":"+")+path+"\n";
    return data;
}

static string singleLine(const fs::path& p) {
    string line = mustRead(p);
    if (!line.empty() && line.back()=='\n') line.pop_back();
    checkText(line);
    return line;
}

Repo::Repo(const fs::path& folder) : dir(fs::absolute(folder)), meta(dir/".gitlet") {
    require(fs::is_directory(fs::symlink_status(meta)),"Not in an initialized Gitlet directory.");
    lockFd = open((meta/"lock").c_str(), O_RDWR|O_CREAT|O_NOFOLLOW,0600);
    try {
        require(lockFd>=0 && flock(lockFd,LOCK_EX|LOCK_NB)==0,"Repository busy.");
        for (auto sub : {"commits","branches","blobs","staging","remotes"})
            require(fs::is_directory(fs::symlink_status(meta/sub)),"Invalid repository layout.");
        Batch::recover(dir);
        current = singleLine(meta/"branches.txt");
        checkName(current,true);
        for (auto& e : fs::recursive_directory_iterator(meta/"branches")) {
            require(!e.is_symlink(),"Invalid branch link.");
            if (e.is_directory() || unfinishedWrite(e.path())) continue;
            string name = e.path().lexically_relative(meta/"branches").generic_string();
            checkName(name,true);
            refs[name]=singleLine(e.path());
            validId(refs.at(name));
        }
        require(refs.count(current),"Missing current branch.");
        string line;
        istringstream in(mustRead(meta/"staging/staging.txt"));
        istringstream keys(mustRead(meta/"staging/objects.txt"));
        while (getline(in,line)) {
            require(line.size()>1 && (line[0]=='+' || line[0]=='-'),"Bad index.");
            string name=line.substr(1), key;
            checkFile(name);
            require(!stage.add.count(name) && !stage.remove.count(name),"Duplicate staged file.");
            if (line[0]=='-') stage.remove.insert(name);
            else {
                require(bool(getline(keys,key)),"Missing staged object.");
                validId(key);
                stage.add[name]=key;
            }
        }
        require(!getline(keys,line),"Unexpected staged object.");
        if (auto saved=read(meta/"MERGE")) {
            istringstream state(*saved);
            Pending p;
            require(bool(getline(state,p.head) && getline(state,p.second) && getline(state,p.name)),
                    "Incomplete merge state.");
            validId(p.head);
            validId(p.second);
            checkName(p.name,true);
            require(p.head==head(),"Branch moved during merge.");
            while (getline(state,line)) {
                require(line.size()>1 && (line[0]=='?' || line[0]=='+'),"Bad merge path.");
                checkFile(line.substr(1));
                p.touched.insert(line.substr(1));
                if (line[0]=='?') p.unresolved.insert(line.substr(1));
            }
            require(p.encode()==*saved && !p.touched.empty(),"Invalid merge record.");
            pending=std::move(p);
        }
        istringstream connections(mustRead(meta/"remotes.txt"));
        while (getline(connections,line)) {
            size_t pos=line.find(' ');
            require(pos!=string::npos,"Bad remote record.");
            checkName(line.substr(0,pos));
            checkText(line.substr(pos+1));
            remotes[line.substr(0,pos)]=line.substr(pos+1);
        }
    } catch (...) {
        if (lockFd>=0) close(lockFd);
        throw;
    }
}

Repo::~Repo() { close(lockFd); }

Names Repo::ids() const {
    Names result;
    for (const auto& entry : fs::directory_iterator(meta/"commits")) {
        if (unfinishedWrite(entry.path())) continue;
        string key=entry.path().filename().string();
        validId(key);
        result.insert(key);
    }
    return result;
}

Id Repo::resolve(const Id& prefix) const {
    Id match;
    if (!prefix.empty()) for (const auto& id : ids()) {
        if (id.rfind(prefix,0)!=0) continue;
        require(match.empty(),"Ambiguous commit id.");
        match=id;
    }
    require(!match.empty(),"No commit with that id exists.");
    return match;
}

// History queries only need edges. Still check every byte of the payload,
// but defer building the file map until the snapshot is actually requested.
static vector<Id> readParents(const Repo& repo,const Id& id) {
    if (id==root) return repo.load(id).parents();
    validId(id);
    auto raw=mustRead(repo.meta/"commits"/id);
    string_view view(raw);
    auto field=[&](string_view name) {
        size_t stop=view.find('\n');
        require(stop!=string_view::npos && stop>=name.size() &&
                view.substr(0,name.size())==name,"Malformed commit header: "+id);
        string value(view.substr(name.size(),stop-name.size()));
        view.remove_prefix(stop+1);
        return value;
    };
    require(field("hash:")==id && digest(view)==id,"Corrupt commit: "+id);
    Id first=field("parent:"), second=field("merge_parent:");
    validId(first);
    if (second.empty()) return {first};
    validId(second);
    return {first,second};
}

Edges Repo::graph(vector<Id> todo,bool full) const {
    Edges edges;
    while (!todo.empty()) {
        Id v=todo.back();
        todo.pop_back();
        if (edges.count(v)) continue;
        auto ps=full ? load(v).parents() : readParents(*this,v);
        todo.insert(todo.end(),ps.begin(),ps.end());
        edges.emplace(v,std::move(ps));
    }
    checkAcyclic(edges);
    return edges;
}

void Repo::saveIndex(Batch& batch,const Index& next) const {
    string names, keys;
    for (const auto& [name,id] : next.add) {
        names+="+"+name+"\n";
        keys+=id+"\n";
    }
    for (const auto& name : next.remove) names+="-"+name+"\n";
    batch.put(meta/"staging/staging.txt",names);
    batch.put(meta/"staging/objects.txt",keys);
}

void Repo::saveRemotes() const {
    string data;
    for (const auto& [name,path] : remotes) data+=name+" "+path+"\n";
    install(meta/"remotes.txt",data);
}

void Repo::setRef(Batch& batch,const string& name,const Id& id) const {
    checkName(name,true);
    fs::path path=meta/"branches"/name;
    if (name.find('/')!=string::npos) fs::create_directories(path.parent_path());
    batch.put(path,id+"\n");
}

void Repo::planFiles(Batch& batch,const Tree& from,const Tree& to,bool reset) const {
    Names paths;
    for (const auto& f : from) paths.insert(f.first);
    for (const auto& f : to) paths.insert(f.first);
    for (const auto& name : paths) {
        Id old=lookup(from,name), next=lookup(to,name);
        if (old==next && !reset) continue;
        auto disk=read(dir/name);
        Bytes value=next.empty()?nullopt:Bytes(blob(next));
        if (disk==value) continue;
        if (old.empty())
            require(!disk || (reset && stage.add.count(name)),
                    "There is an untracked file in the way; delete it, or add and commit it first.");
        else if (!reset)
            require(disk && *disk==blob(old),"Local modification would be overwritten: "+name);
        batch.put(dir/name,std::move(value));
    }
}
} // namespace gitlet
