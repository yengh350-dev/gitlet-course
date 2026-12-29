#include "lines.hpp"
#include <iostream>
#include <random>
using namespace std;
int main() {
    mt19937 rng(70321);
    auto sample=[&] {
        string s;
        for (int i=rng()%14;i>0;--i) {
            s+=char('A'+rng()%4);
            s+='\n';
        }
        if (!s.empty() && rng()%3==0) s.pop_back();
        return s;
    };
    auto field=[](const string& s){
        for (auto c:s) if (c=='\n') cout<<"\\n"; else cout<<c;
        cout<<'\t';
    };
    for (int i=0;i<5000;++i) {
        auto a=sample(),b=sample(),c=sample();
        auto m=gitlet::reconcile(a,b,c);
        field(a);field(b);field(c);field(m.text);
        cout<<m.conflicts<<'\n';
    }
}
