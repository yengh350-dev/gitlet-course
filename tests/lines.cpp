#include "lines.hpp"
#include <algorithm>
#include <cassert>
#include <iostream>
#include <random>
#include <stdexcept>
using namespace gitlet;
using namespace std;

static string text(const string& symbols) {
    string out;
    for (char c:symbols) { out+=c; out+='\n'; }
    return out;
}

// Independent dense DP oracle. Verify both optimality and exact reconstruction.
static void compare(const string& a,const string& b) {
    vector<vector<int>> dp(a.size()+1,vector<int>(b.size()+1));
    for (size_t i=1;i<=a.size();++i)
        for (size_t j=1;j<=b.size();++j)
            dp[i][j]=a[i-1]==b[j-1]?1+dp[i-1][j-1]:max(dp[i-1][j],dp[i][j-1]);
    string rebuilt;
    size_t old=0,now=0,kept=0;
    for (const auto& e : edits(text(a),text(b))) {
        assert(old<=e.first && e.first<=e.last && e.last<=a.size());
        assert(now<=e.begin && e.begin<=e.end && e.end<=b.size());
        assert(e.first-old==e.begin-now);
        kept+=e.first-old;
        rebuilt+=a.substr(old,e.first-old)+b.substr(e.begin,e.end-e.begin);
        old=e.last; now=e.end;
    }
    rebuilt+=a.substr(old);
    kept+=a.size()-old;
    assert(rebuilt==b && int(kept)==dp.back().back());
}

int main() {
    vector<string> seq{""};
    for (int n=1;n<=6;++n)
        for (int mask=0;mask<(1<<n);++mask) {
            string s;
            for (int i=0;i<n;++i) s+=char('a'+((mask>>i)&1));
            seq.push_back(s);
        }
    for (const string& a:seq) for (const string& b:seq) compare(a,b);
    mt19937 engine(93851);
    auto sample=[&]{
        string s(engine()%42,'a');
        for (char& c:s) c+=engine()%6;
        return s;
    };
    for (int i=0;i<5000;++i) {
        auto a=sample(),b=sample(),c=sample();
        compare(a,b);
        a=text(a); b=text(b); c=text(c);
        assert(reconcile(a,b,a).text==b && reconcile(a,b,b).text==b);
        auto m=reconcile(a,b,c),n=reconcile(a,c,b);
        assert(m.conflicts==n.conflicts);
        if (!m.conflicts) assert(m.text==n.text);
    }
    const string base="ABCDEF";
    int count=0;
    for (size_t i=0;i<base.size();++i)
        for (size_t j=0;j<base.size();++j) {
            auto l=base,r=base,goal=base;
            l[i]='x'; r[j]='y'; goal[i]='x'; goal[j]='y';
            auto m=reconcile(text(base),text(l),text(r));
            if (i==j) assert(m.conflicts==1);
            else assert(!m.conflicts && m.text==text(goal));
            ++count;
        }
    assert(reconcile("a\nb\n","a\nx\nb\n","a\ny\nb\n").conflicts==1);
    assert(reconcile("a\nb\n","a\nx\nb\n","a\ny\n").text=="a\nx\ny\n");
    assert(reconcile("a\nb\nc\n","a\nc\n","a\nz\nc\n").conflicts==1);
    assert(reconcile("一\r\n二","甲\r\n二","一\r\n乙").text=="甲\r\n乙");
    assert(reconcile("a\nb\nc\nd\ne\n","A\nb\nC\nd\nE\n","all\n").conflicts==1);
    assert(diffText("x","x\n").find("No newline")!=string::npos);
    bool refused=false;
    try { reconcile(text(string(5001,'a')),text(string(5001,'b')),""); }
    catch (const runtime_error&) { refused=true; }
    assert(refused);
    auto longText=text(string(100000,'a'));
    assert(edits(longText+"b",longText+"c").size()==1);
    cout<<"LCS oracle: "<<seq.size()*seq.size()+5000<<" pairs, "<<count
        <<" replacement pairs, 5000 symmetry trials\n";
}
