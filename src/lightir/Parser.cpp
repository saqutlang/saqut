// .lir parser: a "dumb" parser that reads what is written and does no type inference.
// The type of constants comes from the instruction's explicitly written type (as in LLVM).
// Semantic checks such as scope, type agreement and terminators are verify()'s job;
// the parser only checks syntax and name resolution (undefined $variable/block/@name).

#include "lightir/Parser.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <unordered_map>

namespace saqut::lir {

namespace {

// ================================================================ Lexer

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
            if (s.empty()) throw ParseError{l, cc, std::string("'") + c + "' must be followed by a name"};
            push(c == '%' ? TK::Local : c == '$' ? TK::Var : TK::Global, s, l, cc);
            continue;
        }
        if (c == '"') {
            adv();
            std::string s;
            while (true) {
                if (i >= n || src[i] == '\n') throw ParseError{l, cc, "unterminated string"};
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
        if (digit(c) || (c == '-' && i + 1 < n && digit(src[i + 1]))) {
            std::string s(1, c);
            adv();
            while (i < n) {
                char d = src[i];
                bool expSign = (d == '+' || d == '-') && (s.back() == 'e' || s.back() == 'E');
                if (digit(d) || d == '.' || d == '_' || d == 'e' || d == 'E' || expSign) { s += d; adv(); }
                else break;
            }
            if (i < n && src[i] == 'd' && !(i + 1 < n && identChar(src[i + 1]))) { s += 'd'; adv(); }
            push(TK::Num, s, l, cc);
            continue;
        }
        if (identStart(c)) {
            std::string s;
            while (i < n && identChar(src[i])) { s += src[i]; adv(); }
            push(TK::Ident, s, l, cc);
            continue;
        }
        if (std::strchr("=,()[]{}:!?#", c)) {
            push(TK::Punct, std::string(1, c), l, cc);
            adv();
            continue;
        }
        throw ParseError{l, cc, std::string("unexpected character '") + c + "'"};
    }
    push(TK::Nl, "", line, col);
    out.push_back({TK::Eof, "", line, col});
    return out;
}

// ================================================================ Parser

class Parser {
public:
    Parser(std::vector<Tok> toks, Module &m, const ParseOptions &o) : t_(std::move(toks)), m_(m), opts_(o) {}

    void run() {
        // 1) file table + types  2) function signatures + global headers  3) bodies + initial values
        // 4) debug lines (ditype definitions in pass 2, func/var tags after the bodies)
        for (int pass = 1; pass <= 4; ++pass) {
            // the .lir file itself enters the table after the file #N entries in the text (so numbers do not shift)
            if (pass == 2 && opts_.lirLinesAsDebug) lirFile_ = m_.addFile(opts_.filePath);
            if (pass == 2) prescanDI();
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
    const ParseOptions &opts_;
    unsigned lirFile_ = 0;
    std::unordered_map<unsigned, unsigned> fileIds_; // #N in the text -> Module::files index
    std::unordered_map<std::string, Type *> named_;
    std::unordered_map<std::string, Global *> globals_;

    // ---- per function
    Function *fn_ = nullptr;
    BasicBlock *bb_ = nullptr;
    std::unordered_map<std::string, Value *> locals_; // %parameters and %temporaries
    std::vector<std::unique_ptr<BasicBlock>> allBlocks_;
    std::unordered_map<std::string, BasicBlock *> blockByName_;
    std::unordered_map<std::string, Tok> blockFirstUse_;
    std::vector<BasicBlock *> order_;
    struct Fixup {
        Instruction *I;
        size_t idx;
        Tok tok;
    };
    std::vector<Fixup> fixups_;

    // ------------------------------------------------------------ token helpers
    const Tok &cur() const { return t_[p_]; }
    const Tok &peek(size_t k = 1) const { return t_[std::min(p_ + k, t_.size() - 1)]; }
    bool at(TK k) const { return cur().k == k; }
    bool atP(const char *s) const { return cur().k == TK::Punct && cur().s == s; }
    bool atId(const char *s) const { return cur().k == TK::Ident && cur().s == s; }
    bool peekP(const char *s, size_t k = 1) const { return peek(k).k == TK::Punct && peek(k).s == s; }
    Tok next() { return t_[p_ < t_.size() - 1 ? p_++ : p_]; }
    void skipNl() { while (at(TK::Nl)) ++p_; }

    [[noreturn]] void fail(const Tok &t, const std::string &msg) { throw ParseError{t.line, t.col, msg}; }
    [[noreturn]] void fail(const std::string &msg) { fail(cur(), msg); }

    static std::string describe(const Tok &t) {
        switch (t.k) {
        case TK::Eof: return "end of file";
        case TK::Nl: return "end of line";
        case TK::Local: return "%" + t.s;
        case TK::Var: return "$" + t.s;
        case TK::Global: return "@" + t.s;
        case TK::Str: return "\"" + t.s + "\"";
        default: return t.s;
        }
    }
    void expectP(const char *s) {
        if (!atP(s)) fail(std::string("expected '") + s + "', found '" + describe(cur()) + "'");
        ++p_;
    }
    void expectId(const char *s) {
        if (!atId(s)) fail(std::string("expected '") + s + "', found '" + describe(cur()) + "'");
        ++p_;
    }
    bool acceptP(const char *s) { return atP(s) ? (++p_, true) : false; }
    bool acceptId(const char *s) { return atId(s) ? (++p_, true) : false; }
    std::string expectIdent() {
        if (!at(TK::Ident)) fail("expected a name, found '" + describe(cur()) + "'");
        return next().s;
    }
    void expectEol() {
        if (!at(TK::Nl) && !at(TK::Eof)) fail("expected end of line, found '" + describe(cur()) + "'");
        skipNl();
    }
    uint64_t expectUInt() {
        if (!at(TK::Num)) fail("expected a number, found '" + describe(cur()) + "'");
        auto t = next();
        char *end = nullptr;
        uint64_t v = std::strtoull(t.s.c_str(), &end, 10);
        if (*end) fail(t, "invalid integer '" + t.s + "'");
        return v;
    }
    void skipLine() {
        while (!at(TK::Nl) && !at(TK::Eof)) {
            if (atP("{")) { skipBraces(); continue; }
            ++p_;
        }
    }
    void skipBraces() {
        int depth = 0;
        do {
            if (atP("{")) ++depth;
            else if (atP("}")) --depth;
            else if (at(TK::Eof)) fail("unclosed '{'");
            ++p_;
        } while (depth > 0);
    }

    // ------------------------------------------------------------ location: @file:line:column
    bool atLoc() const {
        if (!at(TK::Global) || !peekP(":")) return false;
        return std::all_of(cur().s.begin(), cur().s.end(), digit);
    }
    SrcLoc parseLoc() {
        auto t = next();
        unsigned id = (unsigned)std::strtoul(t.s.c_str(), nullptr, 10);
        auto it = fileIds_.find(id);
        if (it == fileIds_.end()) fail(t, "undefined file #" + t.s + " ('file #" + t.s + " \"...\"' is required at the start of the module)");
        expectP(":");
        SrcLoc l;
        l.file = it->second;
        l.line = (unsigned)expectUInt();
        expectP(":");
        l.col = (unsigned)expectUInt();
        return l;
    }

    // ------------------------------------------------------------ top level
    void topLevel(int pass) {
        if (atP("!")) { // !N = ditype ...
            if (pass == 2) parseDIType();
            else skipLine();
        } else if (atId("debug")) {
            if (pass == 4) parseDebugLine();
            else skipLine();
        } else if (atId("type")) {
            if (pass == 1) parseTypeDef();
            else skipLine();
        } else if (atId("file")) {
            if (pass == 1) parseFileDecl();
            else skipLine();
        } else if (atId("func") || atId("extern")) {
            if (pass == 1) skipLine();
            else if (pass == 2) { parseFuncHeader(true); skipLine(); }
            else if (pass == 3) parseFunction();
            else skipLine();
        } else if (at(TK::Global)) {
            if (pass == 2) { parseGlobal(true); skipLine(); }
            else if (pass == 3) parseGlobal(false);
            else skipLine();
        } else {
            fail("unexpected '" + describe(cur()) + "' at top level (expected file/type/func/extern/@global)");
        }
        expectEol();
    }

    void parseFileDecl() {
        expectId("file");
        expectP("#");
        auto nt = cur();
        unsigned id = (unsigned)expectUInt();
        if (!at(TK::Str)) fail("expected a file path (\"...\")");
        auto path = next().s;
        if (fileIds_.count(id)) fail(nt, "file #" + std::to_string(id) + " defined twice");
        fileIds_[id] = m_.addFile(path);
    }

    static bool reservedTypeName(const std::string &s) {
        static const char *r[] = {"void", "ptr", "dec", "f32", "f64", "true", "false", "null", "zeroinit", "inf", "nan", "x"};
        for (auto *x : r)
            if (s == x) return true;
        return s.size() > 1 && s[0] == 'i' && std::all_of(s.begin() + 1, s.end(), digit);
    }

    void parseTypeDef() {
        expectId("type");
        auto name = cur();
        std::string n = expectIdent();
        if (reservedTypeName(n)) fail(name, "'" + n + "' cannot be used as a type name");
        if (named_.count(n)) fail(name, "type " + n + " defined twice");
        expectP("=");
        expectP("{");
        std::vector<Type *> fields;
        if (!atP("}")) do fields.push_back(parseType()); while (acceptP(","));
        expectP("}");
        named_[n] = m_.types.structTy(fields, n);
    }

    // ------------------------------------------------------------ debug types
    std::unordered_map<unsigned, DIType *> di_;
    std::unordered_map<unsigned, Tok> diFirstUse_;
    std::vector<unsigned> diDefined_;
    // !N: created in the order of the definitions in the text (same as the printer's numbering)
    DIType *diRef() {
        if (atId("void")) { ++p_; return nullptr; }
        expectP("!");
        auto t = cur();
        unsigned id = (unsigned)expectUInt();
        auto it = di_.find(id);
        if (it == di_.end()) fail(t, "undefined debug type !" + t.s);
        return it->second;
    }
    void prescanDI() { // create all "!N =" lines in order (for forward references)
        for (size_t k = 0; k + 2 < t_.size(); ++k)
            if ((k == 0 || t_[k - 1].k == TK::Nl) && t_[k].k == TK::Punct && t_[k].s == "!" && t_[k + 1].k == TK::Num &&
                t_[k + 2].k == TK::Punct && t_[k + 2].s == "=") {
                unsigned id = (unsigned)std::strtoul(t_[k + 1].s.c_str(), nullptr, 10);
                if (di_.count(id)) throw ParseError{t_[k].line, t_[k].col, "debug type !" + t_[k + 1].s + " defined twice"};
                di_[id] = m_.addDIType(DIType::Kind::Basic);
            }
    }
    void parseDIType() {
        expectP("!");
        unsigned id = (unsigned)expectUInt();
        DIType *t = di_.at(id);
        expectP("=");
        expectId("ditype");
        auto kt = cur();
        std::string k = expectIdent();
        auto str = [&] {
            if (!at(TK::Str)) fail("expected a \"name\"");
            return next().s;
        };
        if (k == "basic") {
            t->kind = DIType::Kind::Basic;
            t->name = str();
            t->bits = (unsigned)expectUInt();
            auto et = cur();
            std::string e = expectIdent();
            static const char *enc[] = {"signed", "unsigned", "float", "bool", "char"};
            bool ok = false;
            for (unsigned i = 0; i < 5; ++i)
                if (e == enc[i]) { t->enc = (DIType::Enc)i; ok = true; }
            if (!ok) fail(et, "unknown encoding '" + e + "'");
        } else if (k == "pointer") {
            t->kind = DIType::Kind::Pointer;
            t->name = str();
            t->target = diRef();
        } else if (k == "flexarray") {
            t->kind = DIType::Kind::FlexArray;
            t->target = diRef();
        } else if (k == "struct" || k == "class") {
            t->kind = DIType::Kind::Struct;
            t->isClass = k == "class";
            t->name = str();
            expectId("layout");
            auto lt = cur();
            t->layout = parseType();
            if (!t->layout->isStruct()) fail(lt, "layout must be a struct type");
            expectP("{");
            if (!atP("}")) do {
                    DIMember mb;
                    mb.name = str();
                    auto ft = cur();
                    mb.field = (unsigned)expectUInt();
                    if (mb.field >= t->layout->fields.size()) fail(ft, "layout'ta " + std::to_string(mb.field) + ". alan yok");
                    mb.type = diRef();
                    mb.artificial = acceptId("artificial");
                    t->members.push_back(mb);
                } while (acceptP(","));
            expectP("}");
        } else fail(kt, "unknown ditype kind '" + k + "'");
    }
    void parseDebugLine() {
        expectId("debug");
        auto kt = cur();
        std::string what = expectIdent();
        if (!at(TK::Global)) fail("expected a @function");
        auto ft = next();
        auto *f = m_.getFunction(ft.s);
        if (!f) fail(ft, "debug: undefined function @" + ft.s);
        auto str = [&] {
            if (!at(TK::Str)) fail("expected a \"text\"");
            return next().s;
        };
        if (what == "func") {
            while (at(TK::Ident)) {
                auto k = next();
                if (k.s == "name") f->dbgName = str();
                else if (k.s == "owner") f->dbgOwner = diRef();
                else if (k.s == "self") f->dbgSelf = (int)expectUInt();
                else if (k.s == "ret") f->dbgRet = diRef();
                else if (k.s == "params") {
                    expectP("[");
                    if (!atP("]")) do {
                            f->dbgParams.push_back(diRef()); // void = from the LightIR type
                        } while (acceptP(","));
                    expectP("]");
                } else fail(k, "debug func: unknown key '" + k.s + "'");
            }
        } else if (what == "var") {
            if (!at(TK::Var)) fail("expected a $variable");
            auto vt = next();
            auto *v = f->getVar(vt.s);
            if (!v) fail(vt, "debug: undefined variable $" + vt.s + " in @" + ft.s);
            while (at(TK::Ident)) {
                auto k = next();
                if (k.s == "type") v->dbgType = diRef();
                else if (k.s == "name") v->dbgName = str();
                else if (k.s == "artificial") v->dbgArtificial = true;
                else fail(k, "debug var: unknown key '" + k.s + "'");
            }
        } else fail(kt, "debug: expected 'func' or 'var'");
    }

    // ------------------------------------------------------------ types
    Type *parseType() {
        Type *t = parseBaseType();
        if (atP("(")) { // function type: RET (P1, P2)
            ++p_;
            std::vector<Type *> ps;
            if (!atP(")")) do ps.push_back(parseType()); while (acceptP(","));
            expectP(")");
            t = m_.types.funcTy(t, ps);
        }
        return t;
    }

    Type *parseBaseType() {
        auto &tc = m_.types;
        if (acceptP("[")) {
            uint64_t n = expectUInt();
            expectId("x");
            Type *e = parseType();
            expectP("]");
            return tc.arrayTy(e, n);
        }
        if (acceptP("{")) {
            std::vector<Type *> fs;
            if (!atP("}")) do fs.push_back(parseType()); while (acceptP(","));
            expectP("}");
            return tc.structTy(fs);
        }
        if (!at(TK::Ident)) fail("expected a type, found '" + describe(cur()) + "'");
        auto t = next();
        if (t.s == "void") return tc.voidTy();
        if (t.s == "ptr") return tc.ptr();
        if (t.s == "dec") return tc.dec();
        if (t.s == "f32") return tc.f32();
        if (t.s == "f64") return tc.f64();
        if (auto it = named_.find(t.s); it != named_.end()) return it->second;
        if (t.s.size() > 1 && t.s[0] == 'i') {
            char *end = nullptr;
            unsigned long b = std::strtoul(t.s.c_str() + 1, &end, 10);
            if (!*end && b >= 1 && b <= 128) return tc.intTy((unsigned)b);
        }
        fail(t, "unknown type '" + t.s + "'");
    }

    // ------------------------------------------------------------ values
    // Constant / global / function address. `ty` = the written type of this position (constants take it).
    Value *constant(const Tok &t, Type *ty) {
        switch (t.k) {
        case TK::Global: {
            if (auto g = globals_.find(t.s); g != globals_.end()) return g->second;
            if (auto *f = m_.getFunction(t.s)) return m_.funcAddr(f);
            fail(t, "undefined @" + t.s);
        }
        case TK::Num: {
            std::string s = t.s;
            if (s.back() == 'd') {
                s.pop_back();
                i128 raw;
                if (!parseDecimal(s, raw)) fail(t, "invalid dec constant");
                return m_.constDecRaw(raw);
            }
            if (ty->isDec()) fail(t, "a dec constant is written with a 'd' suffix (e.g. " + s + "d)");
            if (ty->isFloat()) return m_.constFloat(ty, std::strtod(s.c_str(), nullptr));
            if (ty->isInt()) {
                if (s.find_first_of(".eE") != std::string::npos) fail(t, "expected an integer for " + ty->str());
                bool neg = s[0] == '-';
                u128 v = 0;
                for (size_t i = neg ? 1 : 0; i < s.size(); ++i)
                    if (s[i] != '_') v = v * 10 + (u128)(s[i] - '0');
                return m_.constInt(ty, neg ? (u128)(-(i128)v) : v);
            }
            fail(t, "a number cannot be given to type " + ty->str());
        }
        case TK::Ident:
            if (t.s == "true" || t.s == "false") return m_.constBool(t.s == "true");
            if (t.s == "null") return m_.constNull();
            if (t.s == "zeroinit") return m_.constZero(ty);
            if ((t.s == "inf" || t.s == "nan") && ty->isFloat())
                return m_.constFloat(ty, t.s == "inf" ? __builtin_inf() : __builtin_nan(""));
            fail(t, "expected a value, found '" + t.s + "'");
        default: fail(t, "expected a value, found '" + describe(t) + "'");
        }
    }

    bool atValue() const {
        if (at(TK::Local) || at(TK::Var) || at(TK::Global) || at(TK::Num) || at(TK::Str)) return true;
        if (!at(TK::Ident)) return false;
        const auto &s = cur().s;
        return s == "true" || s == "false" || s == "null" || s == "zeroinit" || s == "inf" || s == "nan" ||
               s == "sizeof" || s == "offsetof";
    }

    // Multi-token constants: sizeof(T), offsetof(T, i), "byte array"
    bool atConstExpr() const { return atId("sizeof") || atId("offsetof") || at(TK::Str); }
    Value *constExpr(Type *ty) {
        auto t = next();
        if (t.k == TK::Str) {
            if (!ty || ty->kind != TypeKind::Array || !ty->elem->isInt(8) || ty->count != t.s.size())
                fail(t, "a byte-array constant requires type [" + std::to_string(t.s.size()) + " x i8]");
            return m_.constBytes(t.s);
        }
        expectP("(");
        Type *of = parseType();
        if (t.s == "sizeof") { expectP(")"); return m_.sizeOf(of); }
        expectP(",");
        auto ft = cur();
        unsigned f = (unsigned)expectUInt();
        expectP(")");
        if (!of->isStruct() || f >= of->fields.size()) fail(ft, "offsetof: " + of->str() + " tipinde " + std::to_string(f) + ". alan yok");
        return m_.offsetOf(of, f);
    }

    Variable *varRef(const Tok &t) {
        auto *v = fn_->getVar(t.s);
        if (!v) fail(t, "undefined variable $" + t.s + " (declare it at the start of the function with 'var T $" + t.s + "')");
        return v;
    }

    // Read an operand and add it to the instruction. If the %temporary has not been seen yet it is bound later
    // (scope/order errors are reported with the verifier's location).
    void operand(Instruction *I, Type *ty) {
        if (!atValue()) fail("expected a value, found '" + describe(cur()) + "'");
        if (atConstExpr()) { I->ops.push_back(constExpr(ty)); return; }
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

    // ------------------------------------------------------------ globals
    void parseGlobal(bool header) {
        auto nameTok = next();
        expectP("=");
        Linkage link = Linkage::Export;
        if (acceptId("internal")) link = Linkage::Internal;
        else if (acceptId("extern")) link = Linkage::Extern;
        bool isConst;
        if (acceptId("const")) isConst = true;
        else if (acceptId("global")) isConst = false;
        else fail("expected 'const' or 'global'");
        Type *vt = parseType();
        unsigned align = 0;
        if (acceptId("align")) align = (unsigned)expectUInt();
        std::string section;
        if (acceptId("section")) {
            if (!at(TK::Str)) fail("expected a section name (\"...\")");
            section = next().s;
        }

        if (header) {
            if (globals_.count(nameTok.s) || m_.getFunction(nameTok.s)) fail(nameTok, "@" + nameTok.s + " defined twice");
            auto *g = m_.addGlobal(nameTok.s, vt, isConst);
            g->linkage = link;
            g->align = align;
            g->section = section;
            globals_[nameTok.s] = g;
            return;
        }
        auto *g = globals_.at(nameTok.s);
        if (link == Linkage::Extern || at(TK::Nl)) return;
        if (at(TK::Str)) {
            auto st = next();
            g->bytes.assign(st.s.begin(), st.s.end());
            if (vt->kind != TypeKind::Array || vt->count != st.s.size())
                fail(st, "string " + std::to_string(st.s.size()) + " bayt, tip " + vt->str());
        } else if (acceptP("[")) {
            if (!atP("]")) do {
                    Type *et = parseType();
                    if (!atValue() || at(TK::Local) || at(TK::Var)) fail("a global initial value must be a constant");
                    g->elems.push_back(atConstExpr() ? constExpr(et) : constant(next(), et));
                } while (acceptP(","));
            expectP("]");
        } else if (!acceptId("zeroinit")) {
            if (!atValue() || at(TK::Local) || at(TK::Var)) fail("a global initial value must be a constant");
            g->init = constant(next(), vt);
        }
    }

    // ------------------------------------------------------------ functions
    Function *parseFuncHeader(bool create) {
        auto kw = next();
        bool ext = kw.s == "extern";
        Linkage link = ext ? Linkage::Extern : Linkage::Export;
        if (!ext && acceptId("internal")) link = Linkage::Internal;
        CallConv cc = acceptId("fastcc") ? CallConv::Fast : CallConv::C;
        Type *ret = parseType();
        if (!at(TK::Global)) fail("expected a function name (@name)");
        auto nameTok = next();
        expectP("(");
        std::vector<Type *> ps;
        std::vector<ParamAttrs> pas;
        std::vector<std::string> names;
        if (!atP(")")) do {
                ParamAttrs pa;
                while (true) {
                    if (acceptId("noalias")) pa.noAlias = true;
                    else if (acceptId("nonnull")) pa.nonNull = true;
                    else if (acceptId("readonly")) pa.readOnly = true;
                    else if (acceptId("nocapture")) pa.noCapture = true;
                    else if (acceptId("deref")) { expectP("("); pa.dereferenceable = expectUInt(); expectP(")"); }
                    else if (atId("align") && peekP("(")) { ++p_; expectP("("); pa.align = (unsigned)expectUInt(); expectP(")"); }
                    else break;
                }
                ps.push_back(parseType());
                pas.push_back(pa);
                names.push_back(at(TK::Local) ? next().s : "");
            } while (acceptP(","));
        expectP(")");
        uint32_t attrs = 0;
        unsigned gcSlots = 0;
        int gcCtx = -1;
        SrcLoc loc;
        while (true) {
            if (acceptId("noinline")) attrs |= FnAttr::NoInline;
            else if (acceptId("alwaysinline")) attrs |= FnAttr::AlwaysInline;
            else if (acceptId("cold")) attrs |= FnAttr::Cold;
            else if (acceptId("hot")) attrs |= FnAttr::Hot;
            else if (acceptId("noreturn")) attrs |= FnAttr::NoReturn;
            else if (acceptId("readnone")) attrs |= FnAttr::ReadNone;
            else if (acceptId("readonly")) attrs |= FnAttr::ReadOnly;
            else if (acceptId("returns")) attrs |= FnAttr::Returns;
            else if (acceptId("minsize")) attrs |= FnAttr::MinSize;
            else if (acceptId("gc")) {
                expectP("(");
                gcSlots = (unsigned)expectUInt();
                expectP(",");
                expectId("ctx");
                expectP("=");
                gcCtx = (int)expectUInt();
                expectP(")");
            } else if (atLoc()) loc = parseLoc();
            else break;
        }
        if (!create) return m_.getFunction(nameTok.s);

        if (m_.getFunction(nameTok.s) || globals_.count(nameTok.s)) fail(nameTok, "@" + nameTok.s + " defined twice");
        auto *f = m_.addFunction(nameTok.s, ret, ps, link);
        f->cc = cc;
        f->attrs = attrs;
        f->paramAttrs = pas;
        f->gcSlots = gcSlots;
        f->gcCtxArg = gcCtx;
        f->loc = loc;
        f->textLine = kw.line;
        if (!loc.valid() && lirFile_) f->loc = {lirFile_, kw.line, kw.col};
        for (size_t i = 0; i < names.size(); ++i) f->args[i]->name = names[i];
        return f;
    }

    BasicBlock *blockNamed(const Tok &name) {
        auto it = blockByName_.find(name.s);
        if (it != blockByName_.end()) return it->second;
        allBlocks_.push_back(std::make_unique<BasicBlock>(name.s, fn_));
        blockByName_[name.s] = allBlocks_.back().get();
        blockFirstUse_[name.s] = name;
        return allBlocks_.back().get();
    }
    BasicBlock *blockRef() {
        if (!at(TK::Ident)) fail("expected a block name, found '" + describe(cur()) + "'");
        return blockNamed(next());
    }
    bool isOrdered(BasicBlock *bb) const { return std::find(order_.begin(), order_.end(), bb) != order_.end(); }

    void parseVar() {
        auto kw = next(); // var
        Type *t = parseType();
        if (!at(TK::Var)) fail("expected a variable name ($name)");
        auto nt = next();
        if (fn_->getVar(nt.s)) fail(nt, "$" + nt.s + " declared twice");
        auto *v = fn_->addVar(t, nt.s);
        v->textLine = kw.line;
        v->textCol = kw.col;
        if (acceptP("=")) {
            if (!atValue() || at(TK::Var)) fail("the initial value must be a constant, %parameter or @global");
            auto it = cur();
            if (it.k == TK::Local) {
                ++p_;
                auto l = locals_.find(it.s);
                if (l == locals_.end() || l->second->vkind != ValueKind::Argument)
                    fail(it, "only a parameter can be used as the initial value");
                v->init = l->second;
            } else v->init = constant(next(), t);
        }
        if (atLoc()) v->loc = parseLoc();
        else if (lirFile_) v->loc = {lirFile_, kw.line, kw.col};
    }

    void parseFunction() {
        bool ext = atId("extern");
        Function *f = parseFuncHeader(false);
        if (ext) {
            if (atP("{")) fail("an extern function cannot have a body");
            return;
        }
        fn_ = f;
        locals_.clear();
        allBlocks_.clear();
        blockByName_.clear();
        blockFirstUse_.clear();
        order_.clear();
        fixups_.clear();
        for (auto &a : f->args)
            if (!a->name.empty()) {
                if (locals_.count(a->name)) fail("parameter name %" + a->name + " is repeated");
                locals_[a->name] = a.get();
            }

        auto open = cur();
        expectP("{");
        skipNl();
        Tok entryTok = open;
        entryTok.s = "entry";
        BasicBlock *entry = blockNamed(entryTok);
        entry->textLine = open.line;
        entry->textCol = open.col;
        order_.push_back(entry);
        bb_ = entry;
        bool inBlock = false, seenBlock = false, seenInst = false;

        while (true) {
            skipNl();
            if (at(TK::Eof)) fail(open, "function body is not closed");
            if (atP("}")) {
                ++p_;
                if (inBlock) { inBlock = false; expectEol(); continue; }
                break;
            }
            if (atId("var") && at(TK::Ident) && !peekP("{")) {
                if (seenInst || seenBlock) fail("'var' declarations must be at the start of the function");
                parseVar();
                expectEol();
                continue;
            }
            if (at(TK::Ident) && peekP("{")) { // block start
                auto name = cur();
                if (inBlock) fail(name, "blocks cannot be nested");
                p_ += 2;
                BasicBlock *bb = blockNamed(name);
                if (bb == entry) {
                    if (seenBlock || !entry->insts.empty()) fail(name, "block 'entry' already exists (instructions before the first block belong to entry)");
                } else {
                    if (isOrdered(bb)) fail(name, "block '" + name.s + "' defined twice");
                    order_.push_back(bb);
                }
                bb->textLine = name.line;
                bb->textCol = name.col;
                bb_ = bb;
                inBlock = seenBlock = true;
                expectEol();
                continue;
            }
            if (seenBlock && !inBlock) fail("instructions cannot sit between blocks (write them inside a block)");
            parseInstruction();
            seenInst = true;
            expectEol();
        }

        for (auto &fx : fixups_) {
            auto it = locals_.find(fx.tok.s);
            if (it == locals_.end()) fail(fx.tok, "undefined value %" + fx.tok.s);
            fx.I->ops[fx.idx] = it->second;
        }
        for (auto &bb : allBlocks_)
            if (!isOrdered(bb.get())) fail(blockFirstUse_[bb->name], "undefined block '" + bb->name + "'");
        for (auto *bb : order_)
            for (auto &own : allBlocks_)
                if (own.get() == bb) f->blocks.push_back(std::move(own));
        allBlocks_.clear();
        fn_ = nullptr;
    }

    // ------------------------------------------------------------ instructions
    Ordering parseOrdering(bool required) {
        for (unsigned i = 1; i <= (unsigned)Ordering::SeqCst; ++i)
            if (acceptId(orderingName((Ordering)i))) return (Ordering)i;
        if (required) fail("expected a memory ordering (relaxed/acquire/release/acq_rel/seq_cst)");
        return Ordering::NotAtomic;
    }

    // `arrayheader` / `arrayelement` after a load/store keyword: its alias class
    void parseMemoryClass(Instruction *I) {
        if (acceptId("arrayheader")) I->memoryClass = MemoryClass::ArrayHeader;
        else if (acceptId("arrayelement")) I->memoryClass = MemoryClass::ArrayElement;
        else if (acceptId("isolaterecord")) I->memoryClass = MemoryClass::IsolateRecord;
        else if (acceptId("isolateglobal")) I->memoryClass = MemoryClass::IsolateGlobal;
    }

    static bool lookupOpcode(const std::string &s, Opcode &op) {
        for (unsigned i = 0; i <= (unsigned)Opcode::Unreachable; ++i) {
            auto o = (Opcode)i;
            if (o == Opcode::ICmp || o == Opcode::FCmp || o == Opcode::Call || o == Opcode::CallIndirect ||
                o == Opcode::Intrinsic || o == Opcode::CondBr)
                continue; // these have their own spelling
            if (s == opcodeName(o)) { op = o; return true; }
        }
        return false;
    }

    void parseInstruction() {
        auto &tc = m_.types;
        Tok resTok;
        const Tok stmtTok = cur(); // error location: the start of the statement
        bool toVar = false;
        if ((at(TK::Local) || at(TK::Var)) && peekP("=")) {
            resTok = next();
            toVar = resTok.k == TK::Var;
            ++p_;
        }
        auto opTok = cur();
        auto I = std::make_unique<Instruction>(Opcode::Unreachable, tc.voidTy());
        Instruction *ip = I.get();
        I->textLine = stmtTok.line;
        I->textCol = stmtTok.col;
        if (toVar) I->dest = varRef(resTok);

        if (!at(TK::Ident)) fail("expected an instruction, found '" + describe(cur()) + "'");
        bool tail = acceptId("tail");
        if (tail && !atId("call")) fail("expected 'call' after 'tail'");
        std::string kw = expectIdent();
        I->tail = tail;
        if (kw == "call") parseCall(ip);
        else parseOp(ip, kw, opTok);

        while (atP("!")) {
            ++p_;
            if (acceptId("likely")) I->hint = BranchHint::Likely;
            else if (acceptId("unlikely")) I->hint = BranchHint::Unlikely;
            else fail("expected !likely or !unlikely");
        }
        if (atLoc()) I->loc = parseLoc();
        else if (lirFile_) I->loc = {lirFile_, opTok.line, opTok.col};

        // The result of every value-producing instruction must be named (as in LLVM). Only calls
        // (call/intrinsic/asm/syscall) may ignore the result. atomicrmw/cmpxchg are included.
        bool callLike = I->op == Opcode::Call || I->op == Opcode::CallIndirect || I->op == Opcode::Intrinsic ||
                        I->op == Opcode::InlineAsm || I->op == Opcode::Syscall;
        if (resTok.s.empty() && !I->type->isVoid() && !callLike)
            fail(stmtTok, std::string(I->op == Opcode::ICmp || I->op == Opcode::FCmp ? predName(I->pred) : opcodeName(I->op)) +
                              " produces a value; take its result with '%name = ...' or '$name = ...'");
        if (!resTok.s.empty() && !toVar) {
            if (I->type->isVoid()) fail(resTok, "this instruction produces no value, so %" + resTok.s + " cannot be assigned");
            if (locals_.count(resTok.s)) fail(resTok, "%" + resTok.s + " defined twice");
            I->name = resTok.s;
            locals_[resTok.s] = ip;
        }
        I->parent = bb_;
        bb_->insts.push_back(std::move(I));
    }

    // call RET @f(T a, ...) | call RET %fp(T a, ...) | call RET intrinsic(T a, ...)
    void parseCall(Instruction *I) {
        auto &tc = m_.types;
        I->type = parseType();
        auto ct = cur();
        std::vector<Type *> argTys;
        auto args = [&] {
            expectP("(");
            if (!atP(")")) do {
                    Type *t = parseType();
                    argTys.push_back(t);
                    operand(I, t);
                } while (acceptP(","));
            expectP(")");
        };
        if (at(TK::Global)) {
            auto ft = next();
            if (auto *f = m_.getFunction(ft.s)) {
                I->op = Opcode::Call;
                I->callee = f;
                args();
                return;
            }
            if (!globals_.count(ft.s)) fail(ft, "undefined function @" + ft.s);
            // what is read from the global is not a function pointer but the global itself: an indirect call
            --p_;
        }
        if (at(TK::Local) || at(TK::Var) || at(TK::Global)) { // indirect call; signature = return + argument types
            I->op = Opcode::CallIndirect;
            operand(I, tc.ptr());
            args();
            I->auxType = tc.funcTy(I->type, argTys);
            return;
        }
        if (at(TK::Ident)) {
            auto nt = next();
            bool found = false;
            for (unsigned i = 0; i <= (unsigned)Intrin::StackPointer; ++i)
                if (nt.s == intrinName((Intrin)i)) { I->intrin = (Intrin)i; found = true; }
            if (!found) fail(nt, "unknown intrinsic '" + nt.s + "'");
            I->op = Opcode::Intrinsic;
            args();
            return;
        }
        fail(ct, "expected a @function, %pointer or intrinsic name");
    }

    void parseOp(Instruction *I, const std::string &kw, const Tok &opTok) {
        auto &tc = m_.types;
        Type *ptr = tc.ptr();

        // comparison: the predicate name is the instruction itself: slt i64 %a, %b
        for (unsigned i = 1; i <= (unsigned)Pred::ORD; ++i)
            if (kw == predName((Pred)i)) {
                I->pred = (Pred)i;
                I->op = I->pred <= Pred::UGE ? Opcode::ICmp : Opcode::FCmp;
                Type *t = parseType();
                operand(I, t);
                expectP(",");
                operand(I, t);
                I->type = tc.i1();
                return;
            }

        Opcode op;
        if (kw == "asm") op = Opcode::InlineAsm;
        else if (!lookupOpcode(kw, op)) fail(opTok, "unknown instruction '" + kw + "'");
        I->op = op;

        switch (op) {
        case Opcode::FNeg:
        case Opcode::DNeg:
            I->type = parseType();
            operand(I, I->type);
            return;
        case Opcode::Trunc: case Opcode::ZExt: case Opcode::SExt: case Opcode::FPTrunc: case Opcode::FPExt:
        case Opcode::FPToSI: case Opcode::FPToUI: case Opcode::SIToFP: case Opcode::UIToFP:
        case Opcode::PtrToInt: case Opcode::IntToPtr: case Opcode::Bitcast:
        case Opcode::IntToDec: case Opcode::DecToInt:
            typedOperand(I);
            expectId("to");
            I->type = parseType();
            return;
        case Opcode::Alloca:
            I->auxType = parseType();
            I->type = ptr;
            return;
        case Opcode::Load:
            I->isVolatile = acceptId("volatile");
            I->ordering = parseOrdering(false);
            parseMemoryClass(I);
            I->type = parseType();
            operand(I, ptr);
            return;
        case Opcode::Store:
            I->isVolatile = acceptId("volatile");
            I->ordering = parseOrdering(false);
            parseMemoryClass(I);
            typedOperand(I);
            expectP(",");
            operand(I, ptr);
            return;
        case Opcode::GEP:
            I->auxType = parseType();
            I->type = ptr;
            expectP(",");
            operand(I, ptr);
            while (acceptP(",")) typedOperand(I);
            return;
        case Opcode::AtomicRMW: {
            auto rt = cur();
            std::string rn = expectIdent();
            bool found = false;
            for (unsigned i = 0; i <= (unsigned)RMWOp::UMin; ++i)
                if (rn == rmwName((RMWOp)i)) { I->rmw = (RMWOp)i; found = true; }
            if (!found) fail(rt, "unknown atomicrmw operation '" + rn + "'");
            I->type = parseType();
            operand(I, ptr);
            expectP(",");
            operand(I, I->type);
            I->ordering = parseOrdering(true);
            return;
        }
        case Opcode::CmpXchg: {
            Type *t = parseType();
            operand(I, ptr);
            expectP(",");
            operand(I, t);
            expectP(",");
            operand(I, t);
            I->type = tc.structTy({t, tc.i1()});
            I->ordering = parseOrdering(true);
            return;
        }
        case Opcode::Fence: I->ordering = parseOrdering(true); return;
        case Opcode::ExtractValue:
        case Opcode::InsertValue: {
            Type *aggT = parseType();
            operand(I, aggT);
            if (op == Opcode::InsertValue) { expectP(","); typedOperand(I); }
            Type *t = aggT;
            while (acceptP(",")) {
                auto it = cur();
                unsigned idx = (unsigned)expectUInt();
                if (t->isStruct() && idx < t->fields.size()) t = t->fields[idx];
                else if (t->kind == TypeKind::Array) t = t->elem;
                else fail(it, "invalid index " + std::to_string(idx) + " (" + t->str() + ")");
                I->indices.push_back(idx);
            }
            if (I->indices.empty()) fail("expected at least one index");
            I->type = op == Opcode::ExtractValue ? t : aggT;
            return;
        }
        case Opcode::InlineAsm:
            I->type = parseType();
            I->asmSideEffect = acceptId("sideeffect");
            if (!at(TK::Str)) fail("expected asm text (\"...\")");
            I->asmText = next().s;
            expectP(",");
            if (!at(TK::Str)) fail("expected an asm constraint (\"...\")");
            I->asmConstraints = next().s;
            while (acceptP(",")) typedOperand(I);
            return;
        case Opcode::Syscall:
            I->type = parseType(); // her zaman i64
            do operand(I, tc.i64()); while (acceptP(","));
            return;
        case Opcode::GcRootStore:
            I->slot = (unsigned)expectUInt();
            expectP(",");
            operand(I, ptr);
            return;
        case Opcode::GcRootLoad:
            I->slot = (unsigned)expectUInt();
            I->type = ptr;
            return;
        case Opcode::DbgDeclare:
            operand(I, ptr);
            expectP(",");
            if (!at(TK::Str)) fail("expected a variable name (\"...\")");
            I->name = next().s;
            expectP(":");
            I->auxType = parseType();
            return;
        case Opcode::Copy:
            I->type = parseType();
            operand(I, I->type);
            return;
        case Opcode::Select:
            I->type = parseType();
            operand(I, tc.i1());
            expectP(",");
            operand(I, I->type);
            expectP(",");
            operand(I, I->type);
            return;
        case Opcode::Ret: {
            Type *t = parseType();
            if (!t->isVoid()) operand(I, t);
            return;
        }
        case Opcode::Br:
            if (at(TK::Ident) && !peekP("?") && !atValue()) { I->blocks.push_back(blockRef()); return; }
            I->op = Opcode::CondBr;
            operand(I, tc.i1());
            expectP("?");
            I->blocks.push_back(blockRef());
            expectP(":");
            I->blocks.push_back(blockRef());
            return;
        case Opcode::Switch: {
            Type *t = parseType();
            operand(I, t);
            expectP(",");
            expectId("default");
            I->blocks.push_back(blockRef());
            expectP("[");
            if (!atP("]")) do {
                    operand(I, t);
                    expectP(":");
                    I->blocks.push_back(blockRef());
                } while (acceptP(","));
            expectP("]");
            return;
        }
        case Opcode::Unreachable: return;
        default: // binary arithmetic: add i64 %a, %b
            I->type = parseType();
            operand(I, I->type);
            expectP(",");
            operand(I, I->type);
            return;
        }
    }
};

} // namespace

std::unique_ptr<Module> parse(const std::string &text, const ParseOptions &opts, std::string &error) {
    auto m = std::make_unique<Module>(opts.moduleName);
    try {
        Parser p(lex(text), *m, opts);
        p.run();
    } catch (const ParseError &e) {
        error = std::to_string(e.line) + ":" + std::to_string(e.col) + ": " + e.msg;
        return nullptr;
    }
    return m;
}

} // namespace saqut::lir
