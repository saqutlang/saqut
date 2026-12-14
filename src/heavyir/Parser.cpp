// .hir ayrıştırıcısı.
//
//   file #1 "src/list.sqt"
//   obj Node { val: i64, next: opt<Node> }
//   extern void @print_i64(i64)
//
//   func i64 @sum(Node %head) @1:3:1 {
//     var i64 $s = 0
//     var opt<Node> $cur = null
//     $cur = opt_some Node %head
//     br loop
//     loop {
//       %has = opt_is Node $cur
//       br %has ? body : done
//     }
//     body {
//       %n = opt_unwrap Node $cur
//       %v = field_get Node %n, val
//       $s = add i64 $s, %v                @1:5:9
//       $cur = field_get Node %n, next
//       br loop
//     }
//     done {
//       ret i64 $s
//     }
//   }

#include "heavyir/Parser.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace saqut::hir {

namespace {

enum class TK : uint8_t { Eof, Nl, Ident, Local, Var, Global, Num, Str, Punct };

struct Tok {
    TK k = TK::Eof;
    std::string s;
    unsigned line = 0, col = 0;
};

struct ParseError {
    unsigned line, col;
    std::string msg;
};

bool identStart(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }
bool digit(char c) { return c >= '0' && c <= '9'; }
bool identChar(char c) { return identStart(c) || digit(c) || c == '.'; }
int hexVal(char c) {
    if (digit(c)) return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::vector<Tok> lex(const std::string &src) {
    std::vector<Tok> out;
    unsigned line = 1, col = 1;
    size_t i = 0, n = src.size();
    auto push = [&](TK k, std::string s, unsigned l, unsigned c) {
        if (k == TK::Nl && (out.empty() || out.back().k == TK::Nl)) return;
        out.push_back({k, std::move(s), l, c});
    };
    auto adv = [&] {
        if (src[i] == '\n') { ++line; col = 1; }
        else ++col;
        ++i;
    };
    while (i < n) {
        char c = src[i];
        unsigned l = line, cc = col;
        if (c == '\n') { push(TK::Nl, "", l, cc); adv(); continue; }
        if (c == ' ' || c == '\t' || c == '\r') { adv(); continue; }
        if (c == ';') { while (i < n && src[i] != '\n') adv(); continue; }
        if (c == '%' || c == '@' || c == '$') {
            adv();
            std::string s;
            while (i < n && identChar(src[i])) { s += src[i]; adv(); }
            if (s.empty()) throw ParseError{l, cc, std::string("'") + c + "' sonrasında isim bekleniyor"};
            push(c == '%' ? TK::Local : c == '$' ? TK::Var : TK::Global, s, l, cc);
            continue;
        }
        if (c == '"') {
            adv();
            std::string s;
            while (true) {
                if (i >= n || src[i] == '\n') throw ParseError{l, cc, "kapanmamış string"};
                if (src[i] == '"') { adv(); break; }
                if (src[i] == '\\') {
                    adv();
                    if (i + 1 < n && hexVal(src[i]) >= 0 && hexVal(src[i + 1]) >= 0) {
                        s += (char)(hexVal(src[i]) * 16 + hexVal(src[i + 1]));
                        adv();
                        adv();
                    } else if (i < n) { s += src[i]; adv(); }
                    continue;
                }
                s += src[i];
                adv();
            }
            push(TK::Str, s, l, cc);
            continue;
        }
        if (c == '-' && i + 1 < n && src[i + 1] == '>') { push(TK::Punct, "->", l, cc); adv(); adv(); continue; }
        if (digit(c) || (c == '-' && i + 1 < n && digit(src[i + 1]))) {
            std::string s(1, c);
            adv();
            while (i < n) {
                char d = src[i];
                bool expSign = (d == '+' || d == '-') && (s.back() == 'e' || s.back() == 'E');
                if (digit(d) || d == '.' || d == '_' || d == 'e' || d == 'E' || expSign) { s += d; adv(); }
                else break;
            }
            push(TK::Num, s, l, cc);
            continue;
        }
        if (identStart(c)) {
            std::string s;
            while (i < n && identChar(src[i])) { s += src[i]; adv(); }
            push(TK::Ident, s, l, cc);
            continue;
        }
        if (std::strchr("=,()[]{}:?#<>", c)) { push(TK::Punct, std::string(1, c), l, cc); adv(); continue; }
        throw ParseError{l, cc, std::string("beklenmeyen karakter '") + c + "'"};
    }
    push(TK::Nl, "", line, col);
    out.push_back({TK::Eof, "", line, col});
    return out;
}

class Parser {
public:
    Parser(std::vector<Tok> t, Module &m) : t_(std::move(t)), m_(m) {}

    void run() {
        // 1) dosyalar + tip adları  2) tip alanları  3) fonksiyon imzaları  4) gövdeler
        // 5) debug etiketleri (tüm tanımlar hazır olduktan sonra)
        for (int pass = 1; pass <= 5; ++pass) {
            p_ = 0;
            while (true) {
                skipNl();
                if (at(TK::Eof)) break;
                topLevel(pass);
            }
        }
    }

private:
    std::vector<Tok> t_;
    size_t p_ = 0;
    Module &m_;
    std::unordered_map<unsigned, unsigned> fileIds_;

    Function *fn_ = nullptr;
    Block *bb_ = nullptr;
    std::unordered_map<std::string, Value *> locals_;
    std::vector<std::unique_ptr<Block>> allBlocks_;
    std::unordered_map<std::string, Block *> blockByName_;
    std::unordered_map<std::string, Tok> blockFirstUse_;
    std::vector<Block *> order_;
    struct Fixup {
        Instruction *I;
        size_t idx;
        Tok tok;
    };
    std::vector<Fixup> fixups_;

    // ---- token yardımcıları
    const Tok &cur() const { return t_[p_]; }
    const Tok &peek(size_t k = 1) const { return t_[std::min(p_ + k, t_.size() - 1)]; }
    bool at(TK k) const { return cur().k == k; }
    bool atP(const char *s) const { return cur().k == TK::Punct && cur().s == s; }
    bool atId(const char *s) const { return cur().k == TK::Ident && cur().s == s; }
    bool peekP(const char *s, size_t k = 1) const { return peek(k).k == TK::Punct && peek(k).s == s; }
    Tok next() { return t_[p_ < t_.size() - 1 ? p_++ : p_]; }
    void skipNl() { while (at(TK::Nl)) ++p_; }
    [[noreturn]] void fail(const Tok &t, const std::string &m) { throw ParseError{t.line, t.col, m}; }
    [[noreturn]] void fail(const std::string &m) { fail(cur(), m); }
    static std::string describe(const Tok &t) {
        switch (t.k) {
        case TK::Eof: return "dosya sonu";
        case TK::Nl: return "satır sonu";
        case TK::Local: return "%" + t.s;
        case TK::Var: return "$" + t.s;
        case TK::Global: return "@" + t.s;
        case TK::Str: return "\"" + t.s + "\"";
        default: return t.s;
        }
    }
    void expectP(const char *s) {
        if (!atP(s)) fail(std::string("'") + s + "' bekleniyor, '" + describe(cur()) + "' bulundu");
        ++p_;
    }
    void expectId(const char *s) {
        if (!atId(s)) fail(std::string("'") + s + "' bekleniyor, '" + describe(cur()) + "' bulundu");
        ++p_;
    }
    bool acceptP(const char *s) { return atP(s) ? (++p_, true) : false; }
    bool acceptId(const char *s) { return atId(s) ? (++p_, true) : false; }
    std::string expectIdent() {
        if (!at(TK::Ident)) fail("isim bekleniyor, '" + describe(cur()) + "' bulundu");
        return next().s;
    }
    void expectEol() {
        if (!at(TK::Nl) && !at(TK::Eof)) fail("satır sonu bekleniyor, '" + describe(cur()) + "' bulundu");
        skipNl();
    }
    uint64_t expectUInt() {
        if (!at(TK::Num)) fail("sayı bekleniyor, '" + describe(cur()) + "' bulundu");
        auto t = next();
        char *e = nullptr;
        uint64_t v = std::strtoull(t.s.c_str(), &e, 10);
        if (*e) fail(t, "geçersiz tamsayı '" + t.s + "'");
        return v;
    }
    void skipLine() {
        while (!at(TK::Nl) && !at(TK::Eof)) {
            if (atP("{")) { skipBraces(); continue; }
            ++p_;
        }
    }
    void skipBraces() {
        int d = 0;
        do {
            if (atP("{")) ++d;
            else if (atP("}")) --d;
            else if (at(TK::Eof)) fail("kapanmamış '{'");
            ++p_;
        } while (d > 0);
    }

    bool atLoc() const { return at(TK::Global) && peekP(":") && std::all_of(cur().s.begin(), cur().s.end(), digit); }
    SrcLoc parseLoc() {
        auto t = next();
        unsigned id = (unsigned)std::strtoul(t.s.c_str(), nullptr, 10);
        auto it = fileIds_.find(id);
        if (it == fileIds_.end()) fail(t, "tanımsız dosya #" + t.s + " (modül başında 'file #" + t.s + " \"...\"' gerekli)");
        expectP(":");
        SrcLoc l;
        l.file = it->second;
        l.line = (unsigned)expectUInt();
        expectP(":");
        l.col = (unsigned)expectUInt();
        return l;
    }

    // ---- üst seviye
    void topLevel(int pass) {
        if (atId("debug")) {
            if (pass == 5) parseDebug();
            else skipLine();
        } else if (atId("file")) {
            if (pass == 1) {
                ++p_;
                expectP("#");
                auto nt = cur();
                unsigned id = (unsigned)expectUInt();
                if (!at(TK::Str)) fail("dosya yolu bekleniyor");
                if (fileIds_.count(id)) fail(nt, "dosya #" + std::to_string(id) + " iki kez tanımlandı");
                fileIds_[id] = m_.addFile(next().s);
            } else skipLine();
        } else if (atId("struct") || atId("obj")) {
            if (pass == 1) {
                bool obj = next().s == "obj";
                auto nt = cur();
                std::string n = expectIdent();
                if (builtinType(n)) fail(nt, "'" + n + "' tip adı olarak kullanılamaz");
                if (m_.types.getDef(n)) fail(nt, "tip " + n + " iki kez tanımlandı");
                auto *d = m_.types.addDef(n, obj);
                d->textLine = nt.line;
                d->textCol = nt.col;
                skipLine();
            } else if (pass == 2) parseFields();
            else skipLine();
        } else if (atId("func") || atId("extern")) {
            if (pass == 3) { parseFuncHeader(true); skipLine(); }
            else if (pass == 4) parseFunction();
            else skipLine();
        } else {
            fail("üst seviyede beklenmeyen '" + describe(cur()) + "' (file/struct/obj/func/extern bekleniyor)");
        }
        expectEol();
    }

    // debug type T ... | debug field T.f ... | debug func @f ... | debug var @f $v ...
    std::string debugStr(const char *key) {
        if (!at(TK::Str)) fail(std::string("'") + key + "' için \"metin\" bekleniyor");
        auto t = next();
        if (t.s.empty()) fail(t, std::string("'") + key + "' boş olamaz");
        return t.s;
    }
    void parseDebug() {
        ++p_;
        auto kt = cur();
        std::string what = expectIdent();
        auto dup = [&](bool already, const Tok &t, const std::string &n) {
            if (already) fail(t, n + " için debug etiketi iki kez verildi");
        };
        if (what == "type" || what == "field") {
            auto tt = cur();
            std::string tn = expectIdent();
            std::string fname;
            if (what == "field") {
                auto dot = tn.find('.');
                if (dot == std::string::npos) fail(tt, "debug field Tip.alan bekleniyor");
                fname = tn.substr(dot + 1);
                tn = tn.substr(0, dot);
            }
            auto *d = m_.types.getDef(tn);
            if (!d) fail(tt, "debug: tanımsız tip '" + tn + "'");
            if (what == "field") {
                int fi = d->fieldIndex(fname);
                if (fi < 0) fail(tt, "debug: " + tn + " tipinde '" + fname + "' alanı yok");
                dup(!d->fields[fi].dbgName.empty(), tt, tn + "." + fname);
                expectId("name");
                d->fields[fi].dbgName = debugStr("name");
                return;
            }
            dup(!d->dbgName.empty() || !d->dbgKind.empty(), tt, tn);
            bool any = false;
            while (at(TK::Ident)) {
                auto k = next();
                if (k.s == "name") d->dbgName = debugStr("name");
                else if (k.s == "kind") d->dbgKind = debugStr("kind");
                else fail(k, "debug type: bilinmeyen anahtar '" + k.s + "' (name, kind)");
                any = true;
            }
            if (!any) fail(tt, "debug type en az bir anahtar ister");
            return;
        }
        if (what == "func" || what == "var") {
            if (!at(TK::Global)) fail("@fonksiyon bekleniyor");
            auto ft = next();
            auto *f = m_.getFunction(ft.s);
            if (!f) fail(ft, "debug: tanımsız fonksiyon @" + ft.s);
            if (what == "var") {
                if (!at(TK::Var)) fail("$değişken bekleniyor");
                auto vt = next();
                auto *v = f->getVar(vt.s);
                if (!v) fail(vt, "debug: @" + ft.s + " içinde tanımsız değişken $" + vt.s);
                dup(!v->dbgName.empty() || v->dbgArtificial, vt, "$" + vt.s);
                bool any = false;
                while (at(TK::Ident)) {
                    auto k = next();
                    if (k.s == "name") v->dbgName = debugStr("name");
                    else if (k.s == "artificial") v->dbgArtificial = true;
                    else fail(k, "debug var: bilinmeyen anahtar '" + k.s + "' (name, artificial)");
                    any = true;
                }
                if (!any) fail(vt, "debug var en az bir anahtar ister");
                return;
            }
            dup(!f->dbgName.empty() || !f->dbgKind.empty() || f->dbgOwner || f->dbgSelf >= 0, ft, "@" + ft.s);
            bool any = false;
            while (at(TK::Ident)) {
                auto k = next();
                if (k.s == "name") f->dbgName = debugStr("name");
                else if (k.s == "kind") f->dbgKind = debugStr("kind");
                else if (k.s == "owner") {
                    auto ot = cur();
                    std::string on = expectIdent();
                    f->dbgOwner = m_.types.getDef(on);
                    if (!f->dbgOwner) fail(ot, "debug: tanımsız sahip tip '" + on + "'");
                } else if (k.s == "self") f->dbgSelf = (int)expectUInt();
                else fail(k, "debug func: bilinmeyen anahtar '" + k.s + "' (name, kind, owner, self)");
                any = true;
            }
            if (!any) fail(ft, "debug func en az bir anahtar ister");
            return;
        }
        fail(kt, "debug: 'type', 'field', 'func' veya 'var' bekleniyor");
    }

    static bool builtinType(const std::string &s) {
        static const char *r[] = {"void", "bool", "string", "array", "opt", "fn", "f32", "f64", "true", "false", "null", "zeroinit"};
        for (auto *x : r)
            if (s == x) return true;
        return s.size() > 1 && (s[0] == 'i' || s[0] == 'u') && std::all_of(s.begin() + 1, s.end(), digit);
    }

    void parseFields() {
        ++p_;
        auto *d = m_.types.getDef(expectIdent());
        expectP("{");
        skipNl();
        if (!atP("}")) do {
                skipNl();
                auto ft = cur();
                std::string fname = expectIdent();
                expectP(":");
                d->fields.push_back({fname, parseType(), ""});
                (void)ft;
                skipNl();
            } while (acceptP(","));
        skipNl();
        expectP("}");
    }

    // ---- tipler
    Type *parseType() {
        auto &tc = m_.types;
        auto t = cur();
        if (!at(TK::Ident)) fail("tip bekleniyor, '" + describe(t) + "' bulundu");
        ++p_;
        const std::string &s = t.s;
        if (s == "void") return tc.voidTy();
        if (s == "bool") return tc.boolTy();
        if (s == "string") return tc.stringTy();
        if (s == "f32") return tc.floatTy(32);
        if (s == "f64") return tc.floatTy(64);
        if (s == "array" || s == "opt") {
            expectP("<");
            Type *e = parseType();
            expectP(">");
            return s == "array" ? tc.arrayTy(e) : tc.optTy(e);
        }
        if (s == "fn") {
            expectP("(");
            std::vector<Type *> ps;
            if (!atP(")")) do ps.push_back(parseType()); while (acceptP(","));
            expectP(")");
            expectP("->");
            return tc.fnTy(parseType(), ps);
        }
        if (s.size() > 1 && (s[0] == 'i' || s[0] == 'u') && std::all_of(s.begin() + 1, s.end(), digit)) {
            unsigned b = (unsigned)std::stoul(s.substr(1));
            if (b == 8 || b == 16 || b == 32 || b == 64) return tc.intTy(b, s[0] == 'i');
        }
        if (auto *d = tc.getDef(s)) return d->type;
        fail(t, "tanımsız tip '" + s + "'");
    }

    // ---- değerler
    bool atValue() const {
        if (at(TK::Local) || at(TK::Var) || at(TK::Num)) return true;
        return atId("true") || atId("false") || atId("null") || atId("zeroinit");
    }

    Value *constant(const Tok &t, Type *ty) {
        if (t.k == TK::Num) {
            if (ty->isFloat()) return m_.constFloat(ty, std::strtod(t.s.c_str(), nullptr));
            if (!ty->isInt()) fail(t, "sayı " + ty->str() + " tipine verilemez");
            if (t.s.find_first_of(".eE") != std::string::npos) fail(t, ty->str() + " için tamsayı bekleniyor");
            bool neg = t.s[0] == '-';
            if (neg && !ty->isSigned) fail(t, "işaretsiz " + ty->str() + " negatif olamaz");
            u128 v = 0;
            for (size_t i = neg ? 1 : 0; i < t.s.size(); ++i)
                if (t.s[i] != '_') v = v * 10 + (u128)(t.s[i] - '0');
            // aralık kontrolü (sabitler de daraltma kuralına tabi)
            unsigned bits = ty->bits;
            u128 limit = ty->isSigned ? ((u128)1 << (bits - 1)) - (neg ? 0 : 1) : (((u128)1 << bits) - 1);
            if (v > limit) fail(t, t.s + " " + ty->str() + " aralığına sığmıyor");
            return m_.constInt(ty, neg ? (u128)(-(__int128)v) : v);
        }
        if (t.s == "true" || t.s == "false") {
            if (!ty->isBool()) fail(t, t.s + " sadece bool olabilir");
            return m_.constBool(t.s == "true");
        }
        if (t.s == "null") return m_.constNull(ty);   // opt dışı ise verifier yakalar
        if (t.s == "zeroinit") return m_.constZero(ty); // zeroable değilse verifier yakalar
        fail(t, "değer bekleniyor, '" + describe(t) + "' bulundu");
    }

    Var *varRef(const Tok &t) {
        auto *v = fn_->getVar(t.s);
        if (!v) fail(t, "tanımsız değişken $" + t.s + " (fonksiyon başında 'var T $" + t.s + " = ...' ile bildirin)");
        return v;
    }

    void operand(Instruction *I, Type *ty) {
        if (!atValue()) fail("değer bekleniyor, '" + describe(cur()) + "' bulundu");
        auto t = next();
        if (t.k == TK::Var) { I->ops.push_back(varRef(t)); return; }
        if (t.k == TK::Local) {
            auto it = locals_.find(t.s);
            if (it != locals_.end()) I->ops.push_back(it->second);
            else {
                I->ops.push_back(nullptr);
                fixups_.push_back({I, I->ops.size() - 1, t});
            }
            return;
        }
        I->ops.push_back(constant(t, ty));
    }
    void typedOperand(Instruction *I) { operand(I, parseType()); }

    // ---- fonksiyonlar
    Function *parseFuncHeader(bool create) {
        auto kw = next();
        bool ext = kw.s == "extern";
        Type *ret = parseType();
        if (!at(TK::Global)) fail("fonksiyon adı (@ad) bekleniyor");
        auto nt = next();
        expectP("(");
        std::vector<Type *> ps;
        std::vector<std::string> names;
        if (!atP(")")) do {
                ps.push_back(parseType());
                names.push_back(at(TK::Local) ? next().s : "");
            } while (acceptP(","));
        expectP(")");
        SrcLoc loc;
        if (atLoc()) loc = parseLoc();
        if (!create) return m_.getFunction(nt.s);
        if (m_.getFunction(nt.s)) fail(nt, "@" + nt.s + " iki kez tanımlandı");
        auto *f = m_.addFunction(nt.s, ret, ps);
        f->isExtern = ext;
        f->loc = loc;
        f->textLine = kw.line;
        for (size_t i = 0; i < names.size(); ++i) f->params[i]->name = names[i];
        return f;
    }

    Block *blockNamed(const Tok &n) {
        auto it = blockByName_.find(n.s);
        if (it != blockByName_.end()) return it->second;
        allBlocks_.push_back(std::make_unique<Block>(n.s, fn_));
        blockByName_[n.s] = allBlocks_.back().get();
        blockFirstUse_[n.s] = n;
        return allBlocks_.back().get();
    }
    Block *blockRef() {
        if (!at(TK::Ident)) fail("blok adı bekleniyor, '" + describe(cur()) + "' bulundu");
        return blockNamed(next());
    }
    bool ordered(Block *b) const { return std::find(order_.begin(), order_.end(), b) != order_.end(); }

    void parseVar() {
        auto kw = next();
        Type *t = parseType();
        if (!at(TK::Var)) fail("değişken adı ($ad) bekleniyor");
        auto nt = next();
        if (fn_->getVar(nt.s)) fail(nt, "$" + nt.s + " iki kez bildirildi");
        if (!atP("=")) fail(nt, "$" + nt.s + " başlangıç değeri zorunlu ('var T $" + nt.s + " = ...') (geç başlatma için '= uninit' yazın)");
        ++p_;
        if (atId("uninit")) {
            ++p_;
            auto *v = fn_->addVar(t, nt.s, nullptr);
            v->uninit = true;
            v->textLine = kw.line;
            v->textCol = kw.col;
            if (atLoc()) v->loc = parseLoc();
            return;
        }
        Value *init = nullptr;
        Instruction *initInst = nullptr;
        auto it = cur();
        Op iop;
        if (at(TK::Ident) && lookupOp(it.s, iop)) { // +1 sahipli sonuç dönen komut (verifier denetler)
            ++p_;
            fn_->initInsts.push_back(std::make_unique<Instruction>(iop, m_.types.voidTy()));
            initInst = fn_->initInsts.back().get();
            initInst->textLine = it.line;
            initInst->textCol = it.col;
            parseBody(initInst, iop, it.s, it);
        } else if (at(TK::Str)) init = m_.constStr(next().s);
        else if (at(TK::Local)) {
            ++p_;
            auto l = locals_.find(it.s);
            if (l == locals_.end() || l->second->vkind != ValueKind::Param)
                fail(it, "başlangıç değeri olarak sadece %parametre kullanılabilir");
            init = l->second;
        } else if (atValue() && !at(TK::Var)) init = constant(next(), t);
        else fail("başlangıç değeri sabit, %parametre veya \"string\" olmalı");
        auto *v = fn_->addVar(t, nt.s, init);
        v->initInst = initInst;
        v->textLine = kw.line;
        v->textCol = kw.col;
        if (atLoc()) v->loc = parseLoc();
    }

    void parseFunction() {
        bool ext = atId("extern");
        Function *f = parseFuncHeader(false);
        if (ext) {
            if (atP("{")) fail("extern fonksiyon gövde alamaz");
            return;
        }
        fn_ = f;
        locals_.clear();
        allBlocks_.clear();
        blockByName_.clear();
        blockFirstUse_.clear();
        order_.clear();
        fixups_.clear();
        for (auto &p : f->params)
            if (!p->name.empty()) {
                if (locals_.count(p->name)) fail("parametre adı %" + p->name + " tekrarlanıyor");
                locals_[p->name] = p.get();
            }
        auto open = cur();
        expectP("{");
        skipNl();
        Tok et = open;
        et.s = "entry";
        Block *entry = blockNamed(et);
        entry->textLine = open.line;
        entry->textCol = open.col;
        order_.push_back(entry);
        bb_ = entry;
        bool inBlock = false, seenBlock = false, seenInst = false;
        while (true) {
            skipNl();
            if (at(TK::Eof)) fail(open, "fonksiyon gövdesi kapanmadı");
            if (atP("}")) {
                ++p_;
                if (inBlock) { inBlock = false; expectEol(); continue; }
                break;
            }
            if (atId("var") && !peekP("{")) {
                if (seenInst || seenBlock) fail("'var' bildirimleri fonksiyonun başında olmalı");
                parseVar();
                expectEol();
                continue;
            }
            if (at(TK::Ident) && peekP("{")) {
                auto n = cur();
                if (inBlock) fail(n, "bloklar iç içe olamaz");
                p_ += 2;
                Block *b = blockNamed(n);
                if (b == entry) {
                    if (seenBlock || !entry->insts.empty()) fail(n, "'entry' bloğu zaten var");
                } else {
                    if (ordered(b)) fail(n, "blok '" + n.s + "' iki kez tanımlandı");
                    order_.push_back(b);
                }
                b->textLine = n.line;
                b->textCol = n.col;
                bb_ = b;
                inBlock = seenBlock = true;
                expectEol();
                continue;
            }
            if (seenBlock && !inBlock) fail("bloklar arasında komut olamaz (bir blok içine yazın)");
            parseInstruction();
            seenInst = true;
            expectEol();
        }
        for (auto &fx : fixups_) {
            auto it = locals_.find(fx.tok.s);
            if (it == locals_.end()) fail(fx.tok, "tanımsız değer %" + fx.tok.s);
            fx.I->ops[fx.idx] = it->second;
        }
        for (auto &b : allBlocks_)
            if (!ordered(b.get())) fail(blockFirstUse_[b->name], "tanımsız blok '" + b->name + "'");
        for (auto *b : order_)
            for (auto &own : allBlocks_)
                if (own.get() == b) f->blocks.push_back(std::move(own));
        allBlocks_.clear();
        fn_ = nullptr;
    }

    // ---- komutlar
    static bool lookupOp(const std::string &s, Op &op) {
        for (unsigned i = 0; i < OP_COUNT; ++i) {
            auto o = (Op)i;
            if (o == Op::CondBr || o == Op::CallIndirect) continue;
            if (s == opName(o)) { op = o; return true; }
        }
        return false;
    }

    int fieldRef(TypeDef *d) {
        auto ft = cur();
        std::string n = expectIdent();
        int fi = d->fieldIndex(n);
        if (fi < 0) fail(ft, d->name + " tipinde '" + n + "' alanı yok");
        return fi;
    }

    TypeDef *defOf(Type *t, const Tok &where) {
        if (!t->def) fail(where, t->str() + " alanları olan bir struct/obj değil");
        return t->def;
    }

    void parseInstruction() {
        auto &tc = m_.types;
        const Tok stmt = cur();
        Tok res;
        bool toVar = false;
        if ((at(TK::Local) || at(TK::Var)) && peekP("=")) {
            res = next();
            toVar = res.k == TK::Var;
            ++p_;
        }
        auto opTok = cur();
        std::string kw = expectIdent();
        Op op;
        if (!lookupOp(kw, op)) fail(opTok, "bilinmeyen komut '" + kw + "'");
        auto I = std::make_unique<Instruction>(op, tc.voidTy());
        Instruction *ip = I.get();
        I->textLine = stmt.line;
        I->textCol = stmt.col;
        if (toVar) I->dest = varRef(res);
        parseBody(ip, op, kw, opTok);
        if (atLoc()) I->loc = parseLoc();

        bool callLike = I->op == Op::Call || I->op == Op::CallIndirect;
        if (res.s.empty() && !I->type->isVoid() && !callLike)
            fail(stmt, kw + " bir değer üretir; sonucu '%ad = ...' veya '$ad = ...' ile alınmalı");
        if (!res.s.empty() && !toVar) {
            if (I->type->isVoid()) fail(res, kw + " değer üretmiyor, %" + res.s + " atanamaz");
            if (locals_.count(res.s)) fail(res, "%" + res.s + " iki kez tanımlandı");
            I->name = res.s;
            locals_[res.s] = ip;
        }
        I->parent = bb_;
        bb_->insts.push_back(std::move(I));
    }

    // Komutun "<op> ..." kısmı (sonuç ataması ve konum hariç)
    void parseBody(Instruction *ip, Op op, const std::string &kw, const Tok &opTok) {
        auto &tc = m_.types;
        Instruction *I = ip;
        switch (op) {
        case Op::Add: case Op::Sub: case Op::Mul: case Op::Div: case Op::Rem:
        case Op::AddWrap: case Op::SubWrap: case Op::MulWrap:
        case Op::And: case Op::Or: case Op::Xor: case Op::Shl: case Op::Shr:
            I->aux = I->type = parseType();
            operand(ip, I->aux);
            expectP(",");
            operand(ip, I->aux);
            break;
        case Op::Eq: case Op::Ne: case Op::Lt: case Op::Le: case Op::Gt: case Op::Ge:
            I->aux = parseType();
            I->type = tc.boolTy();
            operand(ip, I->aux);
            expectP(",");
            operand(ip, I->aux);
            break;
        case Op::Neg: case Op::Not:
            I->aux = I->type = parseType();
            operand(ip, I->aux);
            break;
        case Op::Conv:
            I->aux = parseType();
            operand(ip, I->aux);
            expectId("to");
            I->type = parseType();
            break;
        case Op::Copy:
            I->aux = I->type = parseType();
            operand(ip, I->aux);
            break;
        case Op::Select:
            I->aux = I->type = parseType();
            operand(ip, tc.boolTy());
            expectP(",");
            operand(ip, I->aux);
            expectP(",");
            operand(ip, I->aux);
            break;
        case Op::StructNew: case Op::ObjNew: {
            auto tt = cur();
            I->aux = I->type = parseType();
            TypeDef *d = defOf(I->aux, tt);
            expectP("{");
            if (!atP("}")) do {
                    I->fieldOrder.push_back(fieldRef(d));
                    expectP(":");
                    typedOperand(ip);
                } while (acceptP(","));
            expectP("}");
            break;
        }
        case Op::FieldGet: case Op::FieldSet: {
            auto tt = cur();
            I->aux = parseType();
            TypeDef *d = defOf(I->aux, tt);
            operand(ip, I->aux);
            expectP(",");
            I->field = fieldRef(d);
            if (op == Op::FieldGet) I->type = d->fields[I->field].type;
            else { expectP(","); typedOperand(ip); }
            break;
        }
        case Op::StringConst:
            if (!at(TK::Str)) fail("string literal (\"...\") bekleniyor");
            I->str = next().s;
            I->type = tc.stringTy();
            break;
        case Op::StringLen:
            operand(ip, tc.stringTy());
            I->type = tc.i64();
            break;
        case Op::StringConcat: case Op::StringEq:
            operand(ip, tc.stringTy());
            expectP(",");
            operand(ip, tc.stringTy());
            I->type = op == Op::StringEq ? tc.boolTy() : tc.stringTy();
            break;
        case Op::StringGet:
            operand(ip, tc.stringTy());
            expectP(",");
            operand(ip, tc.i64());
            I->type = tc.intTy(8, false);
            break;
        case Op::ArrayNew: case Op::ArrayNewZero:
            I->aux = parseType();
            operand(ip, tc.i64());
            I->type = tc.arrayTy(I->aux);
            break;
        case Op::ArrayLen:
            I->aux = parseType();
            operand(ip, tc.arrayTy(I->aux));
            I->type = tc.i64();
            break;
        case Op::ArrayGet: case Op::ArraySet:
            I->aux = parseType();
            operand(ip, tc.arrayTy(I->aux));
            expectP(",");
            operand(ip, tc.i64());
            if (op == Op::ArrayGet) I->type = I->aux;
            else { expectP(","); operand(ip, I->aux); }
            break;
        case Op::ArrayPush:
            I->aux = parseType();
            operand(ip, tc.arrayTy(I->aux));
            expectP(",");
            operand(ip, I->aux);
            break;
        case Op::OptNone:
            I->aux = parseType();
            I->type = tc.optTy(I->aux);
            break;
        case Op::OptSome:
            I->aux = parseType();
            operand(ip, I->aux);
            I->type = tc.optTy(I->aux);
            break;
        case Op::OptIs: case Op::OptUnwrap:
            I->aux = parseType();
            operand(ip, tc.optTy(I->aux));
            I->type = op == Op::OptIs ? tc.boolTy() : I->aux;
            break;
        case Op::Retain: case Op::Release:
            I->aux = parseType();
            operand(ip, I->aux);
            break;
        case Op::Init:
            I->aux = parseType();
            operand(ip, I->aux);
            expectP(",");
            operand(ip, I->aux);
            break;
        case Op::FnRef: {
            I->type = parseType();
            if (!at(TK::Global)) fail("fonksiyon adı (@ad) bekleniyor");
            auto ft = next();
            I->callee = m_.getFunction(ft.s);
            if (!I->callee) fail(ft, "tanımsız fonksiyon @" + ft.s);
            break;
        }
        case Op::Call: {
            I->type = parseType();
            if (at(TK::Global)) {
                auto ft = next();
                I->callee = m_.getFunction(ft.s);
                if (!I->callee) fail(ft, "tanımsız fonksiyon @" + ft.s);
            } else if (at(TK::Local) || at(TK::Var)) {
                I->op = Op::CallIndirect;
                operand(ip, nullptr);
            } else fail("çağrılacak @fonksiyon veya fonksiyon pointer'ı bekleniyor");
            expectP("(");
            if (!atP(")")) do typedOperand(ip); while (acceptP(","));
            expectP(")");
            break;
        }
        case Op::Ret: {
            Type *t = parseType();
            if (!t->isVoid()) operand(ip, t);
            break;
        }
        case Op::Br:
            if (at(TK::Ident) && !peekP("?") && !atValue()) { I->blocks.push_back(blockRef()); break; }
            I->op = Op::CondBr;
            operand(ip, tc.boolTy());
            expectP("?");
            I->blocks.push_back(blockRef());
            expectP(":");
            I->blocks.push_back(blockRef());
            break;
        case Op::Unreachable: break;
        default: fail(opTok, "'" + kw + "' burada kullanılamaz");
        }
    }
};

} // namespace

std::unique_ptr<Module> parse(const std::string &text, const ParseOptions &opts, std::string &error) {
    auto m = std::make_unique<Module>(opts.moduleName);
    try {
        Parser p(lex(text), *m);
        p.run();
    } catch (const ParseError &e) {
        error = std::to_string(e.line) + ":" + std::to_string(e.col) + ": " + e.msg;
        return nullptr;
    }
    return m;
}

} // namespace saqut::hir
