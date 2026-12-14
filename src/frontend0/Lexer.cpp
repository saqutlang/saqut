#include "frontend0/Fe0.h"

#include <cstdlib>

namespace saqut::fe0 {

const char *tokName(T k) {
    switch (k) {
    case T::Eof: return "dosya sonu"; case T::Ident: return "ad"; case T::Int: return "tamsayı"; case T::Float: return "ondalık sayı";
    case T::Str: return "string"; case T::LParen: return "'('"; case T::RParen: return "')'"; case T::LBrace: return "'{'";
    case T::RBrace: return "'}'"; case T::LBrack: return "'['"; case T::RBrack: return "']'"; case T::Comma: return "','";
    case T::Semi: return "';'"; case T::Dot: return "'.'"; case T::Colon: return "':'"; case T::Question: return "'?'";
    case T::Plus: return "'+'"; case T::Minus: return "'-'"; case T::Star: return "'*'"; case T::Slash: return "'/'";
    case T::Percent: return "'%'"; case T::Assign: return "'='"; case T::Eq: return "'=='"; case T::Ne: return "'!='";
    case T::Lt: return "'<'"; case T::Le: return "'<='"; case T::Gt: return "'>'"; case T::Ge: return "'>='";
    case T::AndAnd: return "'&&'"; case T::OrOr: return "'||'"; case T::Bang: return "'!'";
    case T::KwIf: return "'if'"; case T::KwElse: return "'else'"; case T::KwWhile: return "'while'"; case T::KwFor: return "'for'";
    case T::KwBreak: return "'break'"; case T::KwContinue: return "'continue'"; case T::KwReturn: return "'return'";
    case T::KwStruct: return "'struct'"; case T::KwClass: return "'class'"; case T::KwNew: return "'new'";
    case T::KwNull: return "'null'"; case T::KwTrue: return "'true'"; case T::KwFalse: return "'false'";
    }
    return "?";
}

namespace {
bool idStart(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool dig(char c) { return c >= '0' && c <= '9'; }
int hexv(char c) {
    if (dig(c)) return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}
} // namespace

std::vector<Token> lex(const std::string &s) {
    std::vector<Token> out;
    size_t i = 0, n = s.size();
    int line = 1, col = 1;
    auto adv = [&] {
        if (s[i] == '\n') { ++line; col = 1; } else ++col;
        ++i;
    };
    static const std::map<std::string, T> kw = {
        {"if", T::KwIf}, {"else", T::KwElse}, {"while", T::KwWhile}, {"for", T::KwFor}, {"break", T::KwBreak},
        {"continue", T::KwContinue}, {"return", T::KwReturn}, {"struct", T::KwStruct}, {"class", T::KwClass},
        {"new", T::KwNew}, {"null", T::KwNull}, {"true", T::KwTrue}, {"false", T::KwFalse}};
    while (true) {
        while (i < n) {
            if (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r') adv();
            else if (s[i] == '/' && i + 1 < n && s[i + 1] == '/') { while (i < n && s[i] != '\n') adv(); }
            else if (s[i] == '/' && i + 1 < n && s[i + 1] == '*') {
                Pos p{line, col};
                adv(); adv();
                while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) adv();
                if (i + 1 >= n) fail(p, "yorum kapanmadı");
                adv(); adv();
            } else break;
        }
        Token t;
        t.pos = {line, col};
        if (i >= n) { t.k = T::Eof; out.push_back(t); return out; }
        char c = s[i];
        if (idStart(c)) {
            while (i < n && (idStart(s[i]) || dig(s[i]))) { t.s += s[i]; adv(); }
            auto it = kw.find(t.s);
            t.k = it == kw.end() ? T::Ident : it->second;
        } else if (dig(c)) {
            std::string num;
            bool isF = false;
            if (c == '0' && i + 1 < n && (s[i + 1] == 'x' || s[i + 1] == 'X')) {
                adv(); adv();
                unsigned __int128 v = 0;
                int cnt = 0;
                while (i < n && hexv(s[i]) >= 0) {
                    if (v >> 124) fail(t.pos, "tamsayı sabiti çok büyük");
                    v = v * 16 + hexv(s[i]); adv(); ++cnt;
                }
                if (!cnt) fail(t.pos, "onaltılık sabitte rakam yok");
                t.k = T::Int; t.iv = v;
                out.push_back(t);
                continue;
            }
            while (i < n && dig(s[i])) { num += s[i]; adv(); }
            if (i + 1 < n && s[i] == '.' && dig(s[i + 1])) {
                isF = true;
                num += '.'; adv();
                while (i < n && dig(s[i])) { num += s[i]; adv(); }
            }
            if (i < n && (s[i] == 'e' || s[i] == 'E') &&
                (dig(i + 1 < n ? s[i + 1] : 'x') || ((i + 2 < n) && (s[i + 1] == '+' || s[i + 1] == '-') && dig(s[i + 2])))) {
                isF = true;
                num += 'e'; adv();
                if (s[i] == '+' || s[i] == '-') { num += s[i]; adv(); }
                while (i < n && dig(s[i])) { num += s[i]; adv(); }
            }
            if (i < n && idStart(s[i])) fail({line, col}, "sayıdan hemen sonra harf olamaz");
            if (isF) { t.k = T::Float; t.fv = std::strtod(num.c_str(), nullptr); }
            else {
                unsigned __int128 v = 0;
                for (char d : num) {
                    if (v > ((((unsigned __int128)1) << 64))) fail(t.pos, "tamsayı sabiti çok büyük");
                    v = v * 10 + (d - '0');
                }
                t.k = T::Int; t.iv = v;
            }
        } else if (c == '"') {
            adv();
            while (true) {
                if (i >= n || s[i] == '\n') fail(t.pos, "string kapanmadı");
                if (s[i] == '"') { adv(); break; }
                if (s[i] == '\\') {
                    Pos ep{line, col};
                    adv();
                    if (i >= n) fail(ep, "string kapanmadı");
                    char e = s[i];
                    adv();
                    switch (e) {
                    case 'n': t.s += '\n'; break;
                    case 't': t.s += '\t'; break;
                    case 'r': t.s += '\r'; break;
                    case '0': t.s += '\0'; break;
                    case '\\': t.s += '\\'; break;
                    case '"': t.s += '"'; break;
                    case 'x': {
                        if (i + 1 >= n || hexv(s[i]) < 0 || hexv(s[i + 1]) < 0) fail(ep, "\\x iki onaltılık rakam ister");
                        t.s += (char)(hexv(s[i]) * 16 + hexv(s[i + 1]));
                        adv(); adv();
                        break;
                    }
                    default: fail(ep, std::string("bilinmeyen kaçış dizisi '\\") + e + "'");
                    }
                } else { t.s += s[i]; adv(); }
            }
            t.k = T::Str;
        } else {
            auto two = [&](char a, char b) { return c == a && i + 1 < n && s[i + 1] == b; };
            auto one = [&](T k, int len) { t.k = k; for (int j = 0; j < len; ++j) adv(); };
            if (two('=', '=')) one(T::Eq, 2);
            else if (two('!', '=')) one(T::Ne, 2);
            else if (two('<', '=')) one(T::Le, 2);
            else if (two('>', '=')) one(T::Ge, 2);
            else if (two('&', '&')) one(T::AndAnd, 2);
            else if (two('|', '|')) one(T::OrOr, 2);
            else switch (c) {
                case '(': one(T::LParen, 1); break; case ')': one(T::RParen, 1); break;
                case '{': one(T::LBrace, 1); break; case '}': one(T::RBrace, 1); break;
                case '[': one(T::LBrack, 1); break; case ']': one(T::RBrack, 1); break;
                case ',': one(T::Comma, 1); break; case ';': one(T::Semi, 1); break;
                case '.': one(T::Dot, 1); break; case ':': one(T::Colon, 1); break;
                case '?': one(T::Question, 1); break; case '+': one(T::Plus, 1); break;
                case '-': one(T::Minus, 1); break; case '*': one(T::Star, 1); break;
                case '/': one(T::Slash, 1); break; case '%': one(T::Percent, 1); break;
                case '=': one(T::Assign, 1); break; case '<': one(T::Lt, 1); break;
                case '>': one(T::Gt, 1); break; case '!': one(T::Bang, 1); break;
                default: fail(t.pos, std::string("beklenmeyen karakter '") + c + "'");
                }
        }
        out.push_back(t);
    }
}

} // namespace saqut::fe0
