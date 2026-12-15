#pragma once
#include "symbols.hpp"
#include "modes.hpp"
#include <cmath>
#include <cstdio>

namespace baizhi::arithmetic {
inline bool active(std::string_view raw) {
    return raw.size()>1 && raw[0]=='v' &&
        ((raw[1]>='0' && raw[1]<='9') || raw[1]=='=' || raw[1]=='(' ||
         raw[1]=='-' || raw[1]=='+' || raw[1]=='.');
}
inline char key(unsigned vk,bool shift,bool started) {
    if(!shift && vk>=VK_NUMPAD0 && vk<=VK_NUMPAD9) return char('0'+vk-VK_NUMPAD0);
    if(!shift && vk>=VK_MULTIPLY && vk<=VK_DIVIDE) {
        const char c="*+\0-./"[vk-VK_MULTIPLY];
        return started || c=='+' || c=='-' || c=='.' ? c : 0;
    }
    const wchar_t c=printable(vk,shift);
    const std::wstring_view allowed=started ? L"0123456789+-*/^().%=" : L"0123456789+-(.=";
    return allowed.find(c)!=allowed.npos ? char(c) : 0;
}

// A bounded decimal expression grammar. No eval, locale-dependent parsing,
// files, variables or code execution. Unary signs bind below exponentiation.
struct Parser {
    std::string_view rest;
    unsigned depth{};
    bool ok=true;
    bool eat(char c) {
        if(rest.empty() || rest.front()!=c) return false;
        rest.remove_prefix(1);return true;
    }
    double valid(double n) {
        if(!std::isfinite(n) || std::abs(n)>1e100) ok=false;
        return ok?n:0;
    }
    double atom() {
        if(eat('(')) {
            double n=expression();
            if(!eat(')')) ok=false;
            return n;
        }
        bool digits=false,point=false;
        double n=0,scale=1;
        while(!rest.empty()) {
            const char c=rest.front();
            if(c=='.' && !point) point=true;
            else if(c>='0' && c<='9') {
                digits=true;n=n*10+(c-'0');if(point) scale*=10;
            } else break;
            rest.remove_prefix(1);
        }
        if(!digits) ok=false;
        return valid(n/scale);
    }
    double power() {
        if(!ok || depth>=24) {ok=false;return 0;}
        ++depth;
        double n;
        if(eat('-')) n=-power();
        else if(eat('+')) n=power();
        else {
            n=atom();
            if(eat('%')) n/=100;
            if(ok && eat('^')) {
                const double exponent=power();
                if(std::abs(exponent)>1000 || (n==0 && exponent<=0) ||
                   (n<0 && std::trunc(exponent)!=exponent)) ok=false;
                if(ok) n=valid(std::pow(n,exponent));
            }
        }
        --depth;return n;
    }
    double product() {
        auto n=power();
        while(ok) {
            if(eat('*')) n=valid(n*power());
            else if(eat('/')) {
                auto divisor=power();
                if(divisor==0) {ok=false;return 0;}
                n=valid(n/divisor);
            } else break;
        }
        return n;
    }
    double expression() {
        auto n=product();
        while(ok) {
            if(eat('+')) n=valid(n+product());
            else if(eat('-')) n=valid(n-product());
            else break;
        }
        return n;
    }
    std::wstring solve() {
        const double n=expression();
        if(!ok || !rest.empty()) return {};
        char buf[48]{};
        const int len=std::snprintf(buf,sizeof buf,"%.12g",n==0?0.:n);
        if(len<1 || len>=int(sizeof buf)) return {};
        std::replace(buf,buf+len,',','.');
        return {buf,buf+len};
    }
};
inline void update(std::string_view raw,std::vector<Candidate>& out,std::wstring& title) {
    out.clear();
    auto put=[&](std::wstring text){
        out.push_back({std::move(text),unsigned(raw.size()),0,0,false,true});
    };
    auto exp=raw.substr(1);
    const bool explicitMath=exp.starts_with('=');
    if(explicitMath) exp.remove_prefix(1);
    if(!explicitMath && exp.size()<=2 && (exp.size()==1 || exp.front()!='0') &&
       exp.find_first_not_of("0123456789")==exp.npos) {
        const unsigned n=exp.size()==1?unsigned(exp[0]-'0'):unsigned(exp[0]-'0')*10+exp[1]-'0';
        if(n<=50) {
            title=L"序号";
            if(n<=20) symbols::split(symbols::rows[n?n-1:20].words,[&](auto w){put(std::wstring(w));});
            else put(std::wstring(1,wchar_t(n<=35 ? 0x3251+n-21 : 0x32b1+n-36)));
            put(std::wstring(exp.begin(),exp.end()));
            return;
        }
    }
    title=L"算式";
    if(exp.empty()) return;
    auto answer=Parser{exp}.solve();
    if(answer.empty()) {
        if(std::string_view("+-*/^(.").find(exp.back())==exp.npos) title=L"请检查算式";
        return;
    }
    std::wstring formula(exp.begin(),exp.end());
    std::replace(formula.begin(),formula.end(),L'*',L'×');
    std::replace(formula.begin(),formula.end(),L'/',L'÷');
    if(exp.find_first_not_of("0123456789.")==exp.npos) {put(formula);return;}
    put(answer);
    put(formula+L"="+answer);
    if(formula!=answer) put(formula);
}
} // namespace baizhi::arithmetic
