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

#include "heavyir/Builder.h"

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
    Parser(std::vector<Tok> t, Module &m) : t_(std::move(t)), m_(m), builder_(m) {}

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
    Builder builder_; // IR'ı yalnız bu kurar: ayrıştırıcı ile frontend aynı kuralları paylaşır (issue #310)
    std::unordered_map<unsigned, unsigned> fileIds_;

    Function *fn_ = nullptr;
    std::unordered_map<std::string, Value *> locals_;
    std::unordered_map<std::string, Tok> blockFirstUse_;
    struct Fixup {
        Instruction *I;
        size_t idx;
        Tok tok;
    };
    std::vector<Fixup> fixups_;
    // Ayrıştırılmakta olan komutun operandları (metindeki sırayla) ve henüz tanımlanmamış %geçici başvuruları
    std::vector<Value *> ops_;
    std::vector<std::pair<size_t, Tok>> pendingOps_;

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
                fileIds_[id] = builder_.addFile(next().s);
            } else skipLine();
        } else if (atId("struct") || atId("obj")) {
            if (pass == 1) {
                bool obj = next().s == "obj";
                auto nt = cur();
                std::string n = expectIdent();
                if (Builder::isReservedTypeName(n)) fail(nt, "'" + n + "' tip adı olarak kullanılamaz");
                if (builder_.findType(n)) fail(nt, "tip " + n + " iki kez tanımlandı");
                auto *d = obj ? builder_.declareObject(n) : builder_.declareStruct(n);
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
            auto *d = builder_.findType(tn);
            if (!d) fail(tt, "debug: tanımsız tip '" + tn + "'");
            if (what == "field") {
                int fi = d->fieldIndex(fname);
                if (fi < 0) fail(tt, "debug: " + tn + " tipinde '" + fname + "' alanı yok");
                dup(!d->fields[fi].dbgName.empty(), tt, tn + "." + fname);
                expectId("name");
                builder_.setFieldDebugName(d, fi, debugStr("name"));
                return;
            }
            dup(!d->dbgName.empty() || !d->dbgKind.empty(), tt, tn);
            bool any = false;
            while (at(TK::Ident)) {
                auto k = next();
                if (k.s == "name") builder_.setTypeDebugName(d, debugStr("name"));
                else if (k.s == "kind") builder_.setTypeDebugKind(d, debugStr("kind"));
                else fail(k, "debug type: bilinmeyen anahtar '" + k.s + "' (name, kind)");
                any = true;
            }
            if (!any) fail(tt, "debug type en az bir anahtar ister");
            return;
        }
        if (what == "func" || what == "var") {
            if (!at(TK::Global)) fail("@fonksiyon bekleniyor");
            auto ft = next();
            auto *f = builder_.findFunction(ft.s);
            if (!f) fail(ft, "debug: tanımsız fonksiyon @" + ft.s);
            if (what == "var") {
                if (!at(TK::Var)) fail("$değişken bekleniyor");
                auto vt = next();
                auto *v = f->getVar(vt.s); // başka fonksiyonun değişkeni: Builder açık fonksiyon ister, doğrudan okunur
                if (!v) fail(vt, "debug: @" + ft.s + " içinde tanımsız değişken $" + vt.s);
                dup(!v->dbgName.empty() || v->dbgArtificial, vt, "$" + vt.s);
                bool any = false;
                while (at(TK::Ident)) {
                    auto k = next();
                    if (k.s == "name") builder_.setVariableDebugName(v, debugStr("name"));
                    else if (k.s == "artificial") builder_.markVariableArtificial(v);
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
                if (k.s == "name") builder_.setFunctionDebugName(f, debugStr("name"));
                else if (k.s == "kind") builder_.setFunctionDebugKind(f, debugStr("kind"));
                else if (k.s == "owner") {
                    auto ot = cur();
                    std::string on = expectIdent();
                    TypeDef *owner = builder_.findType(on);
                    if (!owner) fail(ot, "debug: tanımsız sahip tip '" + on + "'");
                    builder_.setFunctionDebugOwner(f, owner);
                } else if (k.s == "self") builder_.setFunctionDebugSelf(f, (int)expectUInt());
                else fail(k, "debug func: bilinmeyen anahtar '" + k.s + "' (name, kind, owner, self)");
                any = true;
            }
            if (!any) fail(ft, "debug func en az bir anahtar ister");
            return;
        }
        fail(kt, "debug: 'type', 'field', 'func' veya 'var' bekleniyor");
    }

    void parseFields() {
        ++p_;
        auto *d = builder_.findType(expectIdent());
        expectP("{");
        skipNl();
        if (!atP("}")) do {
                skipNl();
                auto ft = cur();
                std::string fname = expectIdent();
                expectP(":");
                Type *fieldType = parseType();
                builder_.addField(d, fname, fieldType);
                (void)ft;
                skipNl();
            } while (acceptP(","));
        skipNl();
        expectP("}");
    }

    // ---- tipler
    Type *parseType() {
        auto t = cur();
        if (!at(TK::Ident)) fail("tip bekleniyor, '" + describe(t) + "' bulundu");
        ++p_;
        const std::string &s = t.s;
        if (s == "void") return builder_.voidType();
        if (s == "bool") return builder_.boolType();
        if (s == "string") return builder_.stringType();
        if (s == "f32") return builder_.floatType(32);
        if (s == "f64") return builder_.floatType(64);
        if (s == "array" || s == "opt") {
            expectP("<");
            Type *e = parseType();
            expectP(">");
            return s == "array" ? builder_.arrayType(e) : builder_.optType(e);
        }
        if (s == "fn") {
            expectP("(");
            std::vector<Type *> ps;
            if (!atP(")")) do ps.push_back(parseType()); while (acceptP(","));
            expectP(")");
            expectP("->");
            Type *returnType = parseType();
            return builder_.functionType(returnType, ps);
        }
        if (s.size() > 1 && (s[0] == 'i' || s[0] == 'u') && std::all_of(s.begin() + 1, s.end(), digit)) {
            unsigned b = (unsigned)std::stoul(s.substr(1));
            if (b == 8 || b == 16 || b == 32 || b == 64) return builder_.intType(b, s[0] == 'i');
        }
        if (auto *d = builder_.findType(s)) return d->type;
        fail(t, "tanımsız tip '" + s + "'");
    }

    // ---- değerler
    bool atValue() const {
        if (at(TK::Local) || at(TK::Var) || at(TK::Num)) return true;
        return atId("true") || atId("false") || atId("null") || atId("zeroinit");
    }

    Value *constant(const Tok &t, Type *ty) {
        if (t.k == TK::Num) {
            if (ty->isFloat()) return builder_.constFloat(ty, std::strtod(t.s.c_str(), nullptr));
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
            return builder_.constInt(ty, neg ? (u128)(-(__int128)v) : v);
        }
        if (t.s == "true" || t.s == "false") {
            if (!ty->isBool()) fail(t, t.s + " sadece bool olabilir");
            return builder_.constBool(t.s == "true");
        }
        if (t.s == "null") return builder_.constNull(ty);   // opt dışı ise verifier yakalar
        if (t.s == "zeroinit") return builder_.constZero(ty); // zeroable değilse verifier yakalar
        fail(t, "değer bekleniyor, '" + describe(t) + "' bulundu");
    }

    Var *varRef(const Tok &t) {
        auto *v = builder_.findVariable(t.s);
        if (!v) fail(t, "tanımsız değişken $" + t.s + " (fonksiyon başında 'var T $" + t.s + " = ...' ile bildirin)");
        return v;
    }

    // Operandı ops_'a ekler; henüz tanımlanmamış %geçici ise nullptr koyar ve sonradan doldurmak üzere kaydeder
    void operand(Type *ty) {
        if (!atValue()) fail("değer bekleniyor, '" + describe(cur()) + "' bulundu");
        auto t = next();
        if (t.k == TK::Var) { ops_.push_back(varRef(t)); return; }
        if (t.k == TK::Local) {
            auto it = locals_.find(t.s);
            if (it != locals_.end()) ops_.push_back(it->second);
            else {
                ops_.push_back(nullptr);
                pendingOps_.push_back({ops_.size() - 1, t});
            }
            return;
        }
        ops_.push_back(constant(t, ty));
    }
    void typedOperand() { operand(parseType()); }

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
        if (!create) return builder_.findFunction(nt.s);
        if (builder_.findFunction(nt.s)) fail(nt, "@" + nt.s + " iki kez tanımlandı");
        auto *f = ext ? builder_.declareExternFunction(nt.s, ret, ps, names) : builder_.declareFunction(nt.s, ret, ps, names);
        builder_.setLocation(f, loc);
        f->textLine = kw.line;
        return f;
    }

    Block *blockNamed(const Tok &n) {
        blockFirstUse_.emplace(n.s, n); // yalnız ilk başvuru: "tanımsız blok" hatası oraya işaret eder
        return builder_.declareBlock(n.s);
    }
    Block *blockRef() {
        if (!at(TK::Ident)) fail("blok adı bekleniyor, '" + describe(cur()) + "' bulundu");
        return blockNamed(next());
    }

    void parseVar() {
        auto kw = next();
        Type *t = parseType();
        if (!at(TK::Var)) fail("değişken adı ($ad) bekleniyor");
        auto nt = next();
        if (builder_.findVariable(nt.s)) fail(nt, "$" + nt.s + " iki kez bildirildi");
        if (!atP("=")) fail(nt, "$" + nt.s + " başlangıç değeri zorunlu ('var T $" + nt.s + " = ...') (geç başlatma için '= uninit' yazın)");
        ++p_;
        if (atId("uninit")) {
            ++p_;
            auto *v = builder_.declareUninitializedVariable(t, nt.s);
            v->textLine = kw.line;
            v->textCol = kw.col;
            if (atLoc()) builder_.setLocation(v, parseLoc());
            return;
        }
        Value *init = nullptr;
        Instruction *initInst = nullptr;
        auto it = cur();
        Op iop;
        if (at(TK::Ident) && lookupOp(it.s, iop)) { // +1 sahipli sonuç dönen komut (verifier denetler)
            ++p_;
            builder_.setInsertionInitializers();
            initInst = parseBody(iop, it.s, it, "");
            initInst->textLine = it.line;
            initInst->textCol = it.col;
            builder_.setInsertionBlock(builder_.entryBlock()); // 'var' bildirimleri entry'den önce gelir
        } else if (at(TK::Str)) init = builder_.constString(next().s);
        else if (at(TK::Local)) {
            ++p_;
            auto l = locals_.find(it.s);
            if (l == locals_.end() || l->second->vkind != ValueKind::Param)
                fail(it, "başlangıç değeri olarak sadece %parametre kullanılabilir");
            init = l->second;
        } else if (atValue() && !at(TK::Var)) init = constant(next(), t);
        else fail("başlangıç değeri sabit, %parametre veya \"string\" olmalı");
        auto *v = initInst ? builder_.declareVariableFrom(t, nt.s, initInst) : builder_.declareVariable(t, nt.s, init);
        v->textLine = kw.line;
        v->textCol = kw.col;
        if (atLoc()) builder_.setLocation(v, parseLoc());
    }

    void parseFunction() {
        bool ext = atId("extern");
        Function *f = parseFuncHeader(false);
        if (ext) {
            if (atP("{")) fail("extern fonksiyon gövde alamaz");
            return;
        }
        fn_ = f;
        builder_.beginFunction(f); // entry bloğunu açar ve ekleme noktası yapar
        locals_.clear();
        blockFirstUse_.clear();
        fixups_.clear();
        for (auto &p : f->params)
            if (!p->name.empty()) {
                if (locals_.count(p->name)) fail("parametre adı %" + p->name + " tekrarlanıyor");
                locals_[p->name] = p.get();
            }
        auto open = cur();
        expectP("{");
        skipNl();
        Block *entry = builder_.entryBlock();
        entry->textLine = open.line;
        entry->textCol = open.col;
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
                    if (builder_.isPlaced(b)) fail(n, "blok '" + n.s + "' iki kez tanımlandı");
                    builder_.placeBlock(b);
                }
                b->textLine = n.line;
                b->textCol = n.col;
                builder_.setInsertionBlock(b);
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
            builder_.replaceOperand(fx.I, fx.idx, it->second);
        }
        for (Block *b : builder_.unplacedBlocks()) fail(blockFirstUse_[b->name], "tanımsız blok '" + b->name + "'");
        builder_.endFunction();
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
        Var *dest = toVar ? varRef(res) : nullptr; // gövdeden önce: tanımsız $değişken hatası önce gelir
        Instruction *I = parseBody(op, kw, opTok, toVar ? "" : res.s);
        I->textLine = stmt.line;
        I->textCol = stmt.col;
        if (dest) builder_.assignTo(I, dest);
        if (atLoc()) builder_.setLocation(I, parseLoc());

        bool callLike = I->op == Op::Call || I->op == Op::CallIndirect;
        if (res.s.empty() && !I->type->isVoid() && !callLike)
            fail(stmt, kw + " bir değer üretir; sonucu '%ad = ...' veya '$ad = ...' ile alınmalı");
        if (!res.s.empty() && !toVar) {
            if (I->type->isVoid()) fail(res, kw + " değer üretmiyor, %" + res.s + " atanamaz");
            if (locals_.count(res.s)) fail(res, "%" + res.s + " iki kez tanımlandı");
            locals_[res.s] = I;
        }
    }

    // Komutun "<op> ..." kısmını okuyup Builder ile üretir (sonuç ataması ve konum hariç). Operandlar ops_'ta
    // toplanır; tanımsız %geçici başvuruları üretimden sonra düzeltme listesine (fixups_) girer.
    Instruction *parseBody(Op op, const std::string &kw, const Tok &opTok, const std::string &name) {
        ops_.clear();
        pendingOps_.clear();
        Instruction *I = buildInstruction(op, kw, opTok, name);
        for (auto &[index, tok] : pendingOps_) fixups_.push_back({I, index, tok});
        return I;
    }

    Instruction *buildInstruction(Op op, const std::string &kw, const Tok &opTok, const std::string &name) {
        switch (op) {
        case Op::Add: case Op::Sub: case Op::Mul: case Op::Div: case Op::Rem:
        case Op::AddWrap: case Op::SubWrap: case Op::MulWrap:
        case Op::And: case Op::Or: case Op::Xor: case Op::Shl: case Op::Shr: {
            Type *type = parseType();
            operand(type);
            expectP(",");
            operand(type);
            return builder_.binary(op, type, ops_[0], ops_[1], name);
        }
        case Op::Eq: case Op::Ne: case Op::Lt: case Op::Le: case Op::Gt: case Op::Ge: {
            Type *type = parseType();
            operand(type);
            expectP(",");
            operand(type);
            return builder_.compare(op, type, ops_[0], ops_[1], name);
        }
        case Op::Neg: case Op::Not: {
            Type *type = parseType();
            operand(type);
            return builder_.unary(op, type, ops_[0], name);
        }
        case Op::Conv: {
            Type *from = parseType();
            operand(from);
            expectId("to");
            Type *to = parseType();
            return builder_.conv(from, ops_[0], to, name);
        }
        case Op::Copy: {
            Type *type = parseType();
            operand(type);
            return builder_.copy(type, ops_[0], name);
        }
        case Op::Select: {
            Type *type = parseType();
            operand(builder_.boolType());
            expectP(",");
            operand(type);
            expectP(",");
            operand(type);
            return builder_.select(type, ops_[0], ops_[1], ops_[2], name);
        }
        case Op::StructNew: case Op::ObjNew: return buildNew(op, name);
        case Op::FieldGet: case Op::FieldSet: return buildFieldAccess(op, name);
        case Op::Retain: case Op::Release: {
            Type *type = parseType();
            operand(type);
            return op == Op::Retain ? builder_.retain(type, ops_[0]) : builder_.release(type, ops_[0]);
        }
        case Op::Init: {
            Type *type = parseType();
            operand(type);
            expectP(",");
            operand(type);
            return builder_.init(type, ops_[0], ops_[1]); // ops_[0] $değişken değilse verify() yakalar
        }
        case Op::FnRef: case Op::Call: return buildCallLike(op, name);
        case Op::Ret: {
            Type *type = parseType();
            if (type->isVoid()) return builder_.retVoid();
            operand(type);
            return builder_.ret(ops_[0]);
        }
        case Op::Br: return buildBranch();
        case Op::Unreachable: return builder_.unreachable();
        default: break;
        }
        if (op >= Op::StringConst && op <= Op::StringGet) return buildString(op, name);
        if (op >= Op::ArrayNew && op <= Op::ArrayPush) return buildArray(op, name);
        if (op >= Op::OptNone && op <= Op::OptUnwrap) return buildOptional(op, name);
        fail(opTok, "'" + kw + "' burada kullanılamaz");
    }

    Instruction *buildNew(Op op, const std::string &name) {
        auto typeToken = cur();
        Type *type = parseType();
        TypeDef *d = defOf(type, typeToken);
        std::vector<int> fieldOrder;
        expectP("{");
        if (!atP("}")) do {
                fieldOrder.push_back(fieldRef(d));
                expectP(":");
                typedOperand();
            } while (acceptP(","));
        expectP("}");
        std::vector<FieldValue> fields;
        for (size_t i = 0; i < fieldOrder.size(); ++i) fields.push_back({fieldOrder[i], ops_[i]});
        return op == Op::StructNew ? builder_.structNew(type, fields, name) : builder_.objNew(type, fields, name);
    }

    Instruction *buildFieldAccess(Op op, const std::string &name) {
        auto typeToken = cur();
        Type *type = parseType();
        TypeDef *d = defOf(type, typeToken);
        operand(type);
        expectP(",");
        int field = fieldRef(d);
        if (op == Op::FieldGet) return builder_.fieldGet(type, ops_[0], field, name);
        expectP(",");
        typedOperand();
        return builder_.fieldSet(type, ops_[0], field, ops_[1]);
    }

    Instruction *buildString(Op op, const std::string &name) {
        Type *text = builder_.stringType();
        if (op == Op::StringConst) {
            if (!at(TK::Str)) fail("string literal (\"...\") bekleniyor");
            return builder_.stringConst(next().s, name);
        }
        operand(text);
        if (op == Op::StringLen) return builder_.stringLen(ops_[0], name);
        expectP(",");
        if (op == Op::StringGet) {
            operand(builder_.intType(64, true));
            return builder_.stringGet(ops_[0], ops_[1], name);
        }
        operand(text);
        return op == Op::StringConcat ? builder_.stringConcat(ops_[0], ops_[1], name) : builder_.stringEq(ops_[0], ops_[1], name);
    }

    Instruction *buildArray(Op op, const std::string &name) {
        Type *element = parseType();
        Type *i64 = builder_.intType(64, true);
        if (op == Op::ArrayNew || op == Op::ArrayNewZero) {
            operand(i64);
            return op == Op::ArrayNew ? builder_.arrayNew(element, ops_[0], name) : builder_.arrayNewZero(element, ops_[0], name);
        }
        operand(builder_.arrayType(element));
        if (op == Op::ArrayLen) return builder_.arrayLen(element, ops_[0], name);
        expectP(",");
        if (op == Op::ArrayPush) {
            operand(element);
            return builder_.arrayPush(element, ops_[0], ops_[1]);
        }
        operand(i64);
        if (op == Op::ArrayGet) return builder_.arrayGet(element, ops_[0], ops_[1], name);
        expectP(",");
        operand(element);
        return builder_.arraySet(element, ops_[0], ops_[1], ops_[2]);
    }

    Instruction *buildOptional(Op op, const std::string &name) {
        Type *inner = parseType();
        if (op == Op::OptNone) return builder_.optNone(inner, name);
        if (op == Op::OptSome) {
            operand(inner);
            return builder_.optSome(inner, ops_[0], name);
        }
        operand(builder_.optType(inner));
        return op == Op::OptIs ? builder_.optIs(inner, ops_[0], name) : builder_.optUnwrap(inner, ops_[0], name);
    }

    Instruction *buildCallLike(Op op, const std::string &name) {
        Type *type = parseType();
        if (op == Op::FnRef) {
            if (!at(TK::Global)) fail("fonksiyon adı (@ad) bekleniyor");
            auto ft = next();
            Function *callee = builder_.findFunction(ft.s);
            if (!callee) fail(ft, "tanımsız fonksiyon @" + ft.s);
            return builder_.functionReference(type, callee, name);
        }
        Function *callee = nullptr;
        bool indirect = false;
        if (at(TK::Global)) {
            auto ft = next();
            callee = builder_.findFunction(ft.s);
            if (!callee) fail(ft, "tanımsız fonksiyon @" + ft.s);
        } else if (at(TK::Local) || at(TK::Var)) {
            indirect = true;
            operand(nullptr);
        } else fail("çağrılacak @fonksiyon veya fonksiyon pointer'ı bekleniyor");
        expectP("(");
        if (!atP(")")) do typedOperand(); while (acceptP(","));
        expectP(")");
        if (!indirect) return builder_.call(type, callee, ops_, name);
        std::vector<Value *> arguments(ops_.begin() + 1, ops_.end());
        return builder_.callIndirect(type, ops_[0], arguments, name);
    }

    Instruction *buildBranch() {
        if (at(TK::Ident) && !peekP("?") && !atValue()) return builder_.br(blockRef());
        operand(builder_.boolType());
        expectP("?");
        Block *whenTrue = blockRef();
        expectP(":");
        Block *whenFalse = blockRef();
        return builder_.condBr(ops_[0], whenTrue, whenFalse);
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
