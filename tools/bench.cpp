#include "store.hpp"
#include <chrono>
#include <iomanip>
#include <iostream>
#include <unistd.h>
using namespace gitlet;
using namespace std;

namespace {
struct TempRepo {
    fs::path origin=fs::current_path(), folder;
    TempRepo() {
        string t=(fs::temp_directory_path()/"gitlet-bench-XXXXXX").string();
        require(mkdtemp(t.data())!=nullptr,"Could not create temporary directory.");
        folder=t;
        fs::current_path(folder);
        Repo::init();
    }
    ~TempRepo() {
        error_code ec;
        fs::current_path(origin,ec);
        fs::remove_all(folder,ec);
    }
};

void run(int width,int length) {
    TempRepo tmp;
    Repo repo(tmp.folder);
    Tree tree;
    string value="shared\n";
    repo.storeBlob(value);
    for (int j=0;j<width;++j) tree["item-"+to_string(j)+".txt"]=digest(value);
    Id tip=root,half;
    for (int i=1;i<=length;++i) {
        auto data="row="+to_string(i)+"\n";
        repo.storeBlob(data);
        tree["item-0.txt"]=digest(data);
        tip=repo.storeCommit({tip,"",to_string(i),"revision "+to_string(i),"master",tree});
        if (i==length/2) half=tip;
    }
    // Warm both paths and compare the entire adjacency table before timing.
    require(repo.graph({tip},true)==repo.graph({tip},false),"Edge tables differ.");
    vector<double> old,fast;
    for (int pass=0;pass<11;++pass) for (int k=0;k<2;++k) {
        bool full=(k+pass)%2==0;
        auto begin=chrono::steady_clock::now();
        auto g=repo.graph({tip,half},full);
        auto base=splitPoint(g,tip,half);
        auto end=chrono::steady_clock::now();
        require(base.id==half && int(g.size())==length+1,"Bad traversal.");
        (full?old:fast).push_back(chrono::duration<double,milli>(end-begin).count());
    }
    sort(old.begin(),old.end()); sort(fast.begin(),fast.end());
    cout<<length<<','<<width<<','<<length*width<<','<<fixed<<setprecision(3)
        <<old[5]<<','<<fast[5]<<','<<setprecision(2)<<old[5]/fast[5]<<endl;
}
}
int main() {
    cout<<"revisions,paths_per_revision,avoided_file_records,full_ms,edges_ms,speedup\n";
    for (int width : {1,32,128,512}) run(width,256);
}
