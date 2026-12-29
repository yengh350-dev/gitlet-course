#include "lines.hpp"
#include <algorithm>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <unordered_map>

namespace gitlet {
namespace {
using namespace std;
using Lines = vector<string_view>;
using Symbols = vector<size_t>;
using Matches = vector<pair<size_t, size_t>>;

// Line terminators belong to the lines. A missing final LF is a real change.
Lines lines(const string& text) {
    if (text.find('\0')!=string::npos)
        throw runtime_error("Binary input: cannot compare by line.");
    Lines result;
    for (size_t i=0; i<text.size();) {
        size_t j=text.find('\n',i);
        j=(j==string::npos ? text.size() : j+1);
        result.emplace_back(text.data()+i,j-i);
        i=j;
    }
    return result;
}

struct Span {
    const Symbols& ids;
    size_t first, last;
    size_t size() const { return last-first; }
    size_t at(size_t i,bool reverse) const {
        return ids[reverse ? last-1-i : first+i];
    }
};

// One DP row. "diag" holds the old row's value at column j-1.
Symbols scores(Span a, Span b, bool reverse) {
    Symbols row(b.size()+1);
    for (size_t i=0;i<a.size();++i) {
        size_t diag=0;
        for (size_t j=1;j<=b.size();++j) {
            size_t old=row[j];
            row[j]=(a.at(i,reverse)==b.at(j-1,reverse)) ?
                diag+1 : max(old,row[j-1]);
            diag=old;
        }
    }
    return row;
}

void alignLines(Span a, Span b, Matches& pairs) {
    while (a.size() && b.size() && a.ids[a.first]==b.ids[b.first]) {
        pairs.emplace_back(a.first++,b.first++);
    }
    size_t tail=0;
    while (a.size() && b.size() && a.ids[a.last-1]==b.ids[b.last-1]) {
        --a.last; --b.last; ++tail;
    }
    if (a.size() && b.size()) {
        if (a.size()>25000000/b.size())
            throw runtime_error("Unmatched region exceeds 25 million cells. Split the change.");
        if (a.size()==1) {
            for (size_t j=b.first;j<b.last;++j)
                if (a.ids[a.first]==b.ids[j]) { pairs.emplace_back(a.first,j); break; }
        } else {
            size_t mid=a.first+a.size()/2, cut=b.first;
            Span top{a.ids,a.first,mid}, bottom{a.ids,mid,a.last};
            // Release both rows before descending. Equal scores choose the leftmost cut.
            {
                auto f=scores(top,b,false), g=scores(bottom,b,true);
                size_t best=0;
                for (size_t j=0;j<=b.size();++j) {
                    size_t value=f[j]+g[b.size()-j];
                    if (value>best) { best=value; cut=b.first+j; }
                }
            }
            alignLines(top,{b.ids,b.first,cut},pairs);
            alignLines(bottom,{b.ids,cut,b.last},pairs);
        }
    }
    for (size_t i=0;i<tail;++i) pairs.emplace_back(a.last+i,b.last+i);
}

vector<Edit> changes(const Lines& a,const Lines& b) {
    unordered_map<string_view,size_t> intern;
    auto encode=[&](const Lines& input) {
        Symbols result;
        result.reserve(input.size());
        for (auto s : input) result.push_back(intern.emplace(s,intern.size()).first->second);
        return result;
    };
    auto x=encode(a),y=encode(b);
    Matches pairs;
    alignLines({x,0,x.size()},{y,0,y.size()},pairs);
    pairs.emplace_back(x.size(),y.size());
    size_t i=0,j=0;
    vector<Edit> out;
    for (auto [u,v] : pairs) {
        if (i!=u || j!=v) out.push_back({i,u,j,v});
        i=u+1; j=v+1;
    }
    return out;
}

string join(const Lines& text,size_t first,size_t last) {
    string out;
    for (size_t i=first;i<last;++i) out+=text[i];
    return out;
}

struct Piece { Edit e; bool right; };

string applySide(const Lines& base,const Lines& side,const vector<Piece>& items,
                 size_t lo,size_t hi,size_t start,size_t stop,bool right) {
    string result;
    for (size_t i=lo;i<hi;++i) if (items[i].right==right) {
        const auto& e=items[i].e;
        result+=join(base,start,e.first);
        result+=join(side,e.begin,e.end);
        start=e.last;
    }
    return result+join(base,start,stop);
}

string terminated(string s) {
    if (!s.empty() && s.back()!='\n') s+='\n';
    return s;
}
} // namespace

std::vector<Edit> edits(const std::string& from,const std::string& to) {
    return changes(lines(from),lines(to));
}

std::string diffText(const std::string& from,const std::string& to) {
    auto x=lines(from),y=lines(to);
    std::ostringstream out;
    auto emit=[&](char sign,std::string_view line) {
        out<<sign<<line;
        if (line.back()!='\n') out<<"\n\\ No newline at end of file\n";
    };
    for (auto e : changes(x,y)) {
        out<<"@@ -"<<e.first+(e.first!=e.last)<<","<<e.last-e.first
           <<" +"<<e.begin+(e.begin!=e.end)<<","<<e.end-e.begin<<" @@\n";
        for (auto i=e.first;i<e.last;++i) emit('-',x[i]);
        for (auto i=e.begin;i<e.end;++i) emit('+',y[i]);
    }
    return out.str();
}

TextMerge reconcile(const std::string& base,const std::string& left,const std::string& right) {
    auto b=lines(base),l=lines(left),r=lines(right);
    auto x=changes(b,l),y=changes(b,r);
    TextMerge out{"",0,x.size(),y.size()};
    std::vector<Piece> pieces;
    // Both scripts are sorted. Insertions precede replacements at the same gap.
    auto less=[](const Edit& a,const Edit& c) {
        return a.first<c.first || (a.first==c.first && a.last<c.last);
    };
    for (size_t i=0,j=0;i<x.size() || j<y.size();) {
        if (j==y.size() || (i<x.size() && less(x[i],y[j]))) pieces.push_back({x[i++],false});
        else pieces.push_back({y[j++],true});
    }
    size_t cursor=0;
    for (size_t i=0;i<pieces.size();) {
        size_t start=pieces[i].e.first, stop=pieces[i].e.last,j=i+1;
        // Overlap is transitive. Adjacent replacements are independent, but
        // insertions at the very same gap compete for ordering.
        while (j<pieces.size()) {
            const auto& e=pieces[j].e;
            if (e.first>=stop && !(start==stop && e.first==start && e.last==start)) break;
            stop=std::max(stop,e.last);
            ++j;
        }
        out.text+=join(b,cursor,start);
        auto old=join(b,start,stop);
        auto a=applySide(b,l,pieces,i,j,start,stop,false);
        auto c=applySide(b,r,pieces,i,j,start,stop,true);
        if (a==c || c==old) out.text+=a;
        else if (a==old) out.text+=c;
        else {
            ++out.conflicts;
            if (!out.text.empty() && out.text.back()!='\n') out.text+='\n';
            out.text+="<<<<<<< HEAD\n"+terminated(a)+"||||||| BASE\n"+terminated(old)+
                      "=======\n"+terminated(c)+">>>>>>> OTHER\n";
        }
        cursor=stop;
        i=j;
    }
    out.text+=join(b,cursor,b.size());
    return out;
}
} // namespace gitlet
