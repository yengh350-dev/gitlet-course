#include "merge.hpp"
#include <cassert>
#include <iostream>
#include <random>
using namespace gitlet;
using namespace std;

// Independent oracle: Floyd-Warshall, followed by exhaustive dominance checks.
static void randomized() {
    mt19937 rng(20261229);
    constexpr int n=14, inf=1000;
    size_t checks=0, ties=0;
    for (int trial=0;trial<200;++trial) {
        int d[n][n];
        Edges graph;
        for (int i=0;i<n;++i) {
            auto& ps=graph[to_string(i)];
            for (int j=0;j<n;++j) d[i][j]=(i==j?0:inf);
            if (i==0) continue;
            for (int k=0;k<2;++k) {
                int p=rng()%i;
                if (d[i][p]==1 || (k==1 && rng()%2)) continue;
                ps.push_back(to_string(p));
                d[i][p]=1;
            }
        }
        checkAcyclic(graph);
        for (int k=0;k<n;++k)
            for (int i=0;i<n;++i)
                for (int j=0;j<n;++j)
                    d[i][j]=min(d[i][j],d[i][k]+d[k][j]);
        for (int i=0;i<n;++i) for (int j=0;j<n;++j) {
            vector<tuple<int,int,string>> ranks;
            auto common=[&](int k){ return d[i][k]<inf && d[j][k]<inf; };
            for (int k=0;k<n;++k) if (common(k)) {
                bool old=false;
                for (int h=0;h<n;++h)
                    if (h!=k && common(h) && d[h][k]<inf) old=true;
                if (!old) ranks.emplace_back(max(d[i][k],d[j][k]),d[i][k]+d[j][k],to_string(k));
            }
            auto got=splitPoint(graph,to_string(i),to_string(j));
            sort(ranks.begin(),ranks.end());
            assert(got.id==get<2>(ranks.front()) && got.candidates==ranks.size());
            ++checks;
            ties+=got.candidates>1;
        }
    }
    cout<<"DAG oracle: "<<checks<<" pairs, "<<ties<<" with multiple bases\n";
}

int main() {
    // A direct shortcut to R must not defeat the newer common ancestor B.
    Edges g{{"R",{}},{"B",{"R"}},{"L",{"B"}},{"T",{"B"}},
            {"X",{"L","R"}},{"Y",{"T","R"}}};
    assert(splitPoint(g,"X","Y").id=="B");
    g["R"]={"X"};
    bool rejected=false;
    try { checkAcyclic(g); } catch (const runtime_error&) { rejected=true; }
    assert(rejected);
    randomized();
    Edges chain;
    for (int n=0;n<50000;++n) {
        auto& ps=chain[to_string(n)];
        if (n) ps.push_back(to_string(n-1));
    }
    checkAcyclic(chain);
    assert(splitPoint(chain,"49999","24999").id=="24999");
    auto dist=distances(chain,"49999");
    assert(dist.size()==50000 && dist.at("0")==49999);
    cout<<"Deep chain: "<<dist.size()<<" vertices, "<<dist.at("0")<<" edges\n";
    int cases=0, conflicts=0;
    for (Id o:{"","a","b","c"}) for (Id x:{"","a","b","c"}) for (Id y:{"","a","b","c"}) {
        auto pick=choose(o,x,y);
        bool conflict=(x!=o && y!=o && x!=y);
        assert((pick==Choice::Conflict)==conflict);
        assert((pick==Choice::Same)==(x==y));
        assert((pick==Choice::Ours)==(x!=o && y==o));
        assert((pick==Choice::Theirs)==(x==o && y!=o));
        ++cases;
        conflicts+=conflict;
    }
    cout<<"Merge table: "<<cases<<" triples, "<<conflicts<<" conflicts\n";
}
