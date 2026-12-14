#include "frontend0/Fe0.h"

namespace saqut::fe0 {

namespace {

const char *kBuiltinTypes[] = {"int", "float", "bool", "byte", "string", "void"};

struct Parser {
    const std::vector<Token> &t;
    Program &P;
    size_t p = 0;
    Parser(const std::vector<Token> &toks, Program &prog) : t(toks), P(prog) {}

    const Token &cur() const { return t[p]; }
    const Token &peek(size_t k = 1) const { return t[std::min(p + k, t.size() - 1)]; }
    bool at(T k) const { return cur().k == k; }
    bool atId(const char *s) const { return cur().k == T::Ident && cur().s == s; }
    const Token &next() { return t[p < t.size() - 1 ? p++ : p]; }
    bool accept(T k) { if (at(k)) { ++p; return true; } return false; }
    const Token &expect(T k, const char *ctx = nullptr) {
        if (!at(k)) {
            std::string m = std::string(tokName(k)) + " bekleniyor, ";
            m += at(T::Eof) ? "dosya bitti" : "'" + (cur().k == T::Ident || cur().k == T::Str ? cur().s : std::string(tokName(cur().k))) + "' bulundu";
            if (cur().k != T::Ident && cur().k != T::Str) m = std::string(tokName(k)) + " bekleniyor, " + tokName(cur().k) + " bulundu";
            if (ctx) m += std::string(" (") + ctx + ")";
            fail(cur().pos, m);
        }
        return next();
    }
    std::string expectIdent(const char *what) {
        if (!at(T::Ident)) fail(cur().pos, std::string(what) + " bekleniyor, " + tokName(cur().k) + " bulundu");
        return next().s;
    }

    // ---- tip ifadesi: ad ('[' ']' | '?')*
    bool isTypeWord(const std::string &s) const {
        for (auto *b : kBuiltinTypes) if (s == b) return true;
        return true; // kullanıcı tipi adayı; çözümleme sema'da
    }
    // Spekülatif: konumdan itibaren bir tip ifadesi var mı? varsa uzunluğu (token) döner, yoksa 0.
    size_t typeLen(size_t at0) const {
        if (t[at0].k != T::Ident) return 0;
        size_t q = at0 + 1;
        while (true) {
            if (t[q].k == T::LBrack && t[q + 1].k == T::RBrack) q += 2;
            else if (t[q].k == T::Question) q += 1;
            else break;
        }
        return q - at0;
    }
    TypeExpr parseType() {
        TypeExpr te;
        te.pos = cur().pos;
        te.base = expectIdent("tip adı");
        while (true) {
            if (at(T::LBrack) && peek().k == T::RBrack) { p += 2; te.suffix += '['; }
            else if (at(T::Question)) { ++p; te.suffix += '?'; }
            else break;
        }
        return te;
    }

    // ---- ifadeler
    Expr *primary() {
        const Token &tk = cur();
        Pos pos = tk.pos;
        switch (tk.k) {
        case T::Int: { auto *e = P.newExpr(EK::IntLit, pos); e->iv = tk.iv; ++p; return e; }
        case T::Float: { auto *e = P.newExpr(EK::FloatLit, pos); e->fv = tk.fv; ++p; return e; }
        case T::Str: { auto *e = P.newExpr(EK::StrLit, pos); e->sv = tk.s; ++p; return e; }
        case T::KwTrue: case T::KwFalse: { auto *e = P.newExpr(EK::BoolLit, pos); e->bv = tk.k == T::KwTrue; ++p; return e; }
        case T::KwNull: { ++p; return P.newExpr(EK::NullLit, pos); }
        case T::LParen: {
            ++p;
            auto *e = expr();
            expect(T::RParen);
            return e;
        }
        case T::KwNew: return parseNew();
        case T::Ident: {
            std::string name = tk.s;
            ++p;
            if (at(T::LParen)) {
                ++p;
                bool cast = name == "int" || name == "float" || name == "byte";
                auto *e = P.newExpr(cast ? EK::Cast : EK::Call, pos);
                e->sv = name;
                if (!at(T::RParen)) do e->args.push_back(expr()); while (accept(T::Comma));
                expect(T::RParen);
                return e;
            }
            auto *e = P.newExpr(EK::Name, pos);
            e->sv = name;
            return e;
        }
        default: fail(pos, std::string("ifade bekleniyor, ") + tokName(tk.k) + " bulundu");
        }
    }

    Expr *parseNew() {
        Pos pos = cur().pos;
        ++p; // new
        TypeExpr te;
        te.pos = cur().pos;
        te.base = expectIdent("tip adı");
        if (at(T::LBrace)) { // new Tip{ alan: değer, ... }
            auto *e = P.newExpr(EK::New, pos);
            e->sv = te.base;
            ++p;
            if (!at(T::RBrace)) do {
                    if (at(T::RBrace)) break;
                    fail_if_not_ident();
                    e->fpos.push_back(cur().pos);
                    e->fnames.push_back(next().s);
                    expect(T::Colon);
                    e->args.push_back(expr());
                } while (accept(T::Comma));
            expect(T::RBrace);
            return e;
        }
        auto *e = P.newExpr(EK::NewArray, pos);
        while (true) {
            if (at(T::LBrack) && peek().k == T::RBrack) { p += 2; te.suffix += '['; }
            else if (at(T::Question)) { ++p; te.suffix += '?'; }
            else break;
        }
        if (!at(T::LBrack)) fail(cur().pos, "new Tip{...} veya new Tip[boyut] bekleniyor");
        ++p;
        e->args.push_back(expr());
        expect(T::RBrack);
        e->texpr = te;
        return e;
    }
    void fail_if_not_ident() { if (!at(T::Ident)) fail(cur().pos, std::string("alan adı bekleniyor, ") + tokName(cur().k) + " bulundu"); }

    Expr *postfix() {
        Expr *e = primary();
        while (true) {
            if (at(T::Dot)) {
                ++p;
                auto *f = P.newExpr(EK::Field, cur().pos);
                f->sv = expectIdent("alan adı");
                f->args.push_back(e);
                e = f;
            } else if (at(T::LBrack)) {
                Pos pos = cur().pos;
                ++p;
                auto *x = P.newExpr(EK::Index, pos);
                x->args.push_back(e);
                x->args.push_back(expr());
                expect(T::RBrack);
                e = x;
            } else break;
        }
        return e;
    }
    Expr *unary() {
        if (at(T::Minus) || at(T::Bang)) {
            Pos pos = cur().pos;
            T op = next().k;
            auto *e = P.newExpr(EK::Unary, pos);
            e->op = op;
            e->args.push_back(unary());
            return e;
        }
        return postfix();
    }
    Expr *bin(Expr *l, T op, Pos pos, Expr *r) {
        auto *e = P.newExpr(EK::Binary, pos);
        e->op = op;
        e->args = {l, r};
        return e;
    }
    Expr *mul() { auto *l = unary(); while (at(T::Star) || at(T::Slash) || at(T::Percent)) { Pos ps = cur().pos; T o = next().k; l = bin(l, o, ps, unary()); } return l; }
    Expr *add() { auto *l = mul(); while (at(T::Plus) || at(T::Minus)) { Pos ps = cur().pos; T o = next().k; l = bin(l, o, ps, mul()); } return l; }
    Expr *rel() { auto *l = add(); while (at(T::Lt) || at(T::Le) || at(T::Gt) || at(T::Ge)) { Pos ps = cur().pos; T o = next().k; l = bin(l, o, ps, add()); } return l; }
    Expr *eq() { auto *l = rel(); while (at(T::Eq) || at(T::Ne)) { Pos ps = cur().pos; T o = next().k; l = bin(l, o, ps, rel()); } return l; }
    Expr *land() { auto *l = eq(); while (at(T::AndAnd)) { Pos ps = cur().pos; ++p; l = bin(l, T::AndAnd, ps, eq()); } return l; }
    Expr *lor() { auto *l = land(); while (at(T::OrOr)) { Pos ps = cur().pos; ++p; l = bin(l, T::OrOr, ps, land()); } return l; }
    Expr *expr() { return lor(); }

    // ---- deyimler
    bool looksLikeDecl() const {
        size_t n = typeLen(p);
        return n && t[p + n].k == T::Ident;
    }
    Stmt *varDecl() {
        auto *s = P.newStmt(SK::VarDecl, cur().pos);
        s->texpr = parseType();
        s->pos = cur().pos; // değişken adının konumu
        s->name = expectIdent("değişken adı");
        if (!at(T::Assign)) fail(cur().pos, "değişkene başlangıç değeri zorunlu ('" + s->name + "' için '= değer' ekleyin)");
        ++p;
        s->e = expr();
        return s;
    }
    // atama veya çağrı deyimi (';' tüketmez)
    Stmt *simple() {
        Pos pos = cur().pos;
        Expr *e = expr();
        if (at(T::Assign)) {
            Pos ap = cur().pos;
            ++p;
            auto *s = P.newStmt(SK::Assign, ap);
            s->lhs = e;
            s->e = expr();
            (void)pos;
            return s;
        }
        auto *s = P.newStmt(SK::ExprStmt, pos);
        s->e = e;
        return s;
    }
    std::vector<Stmt *> blockBody(Pos &endPos) {
        expect(T::LBrace);
        std::vector<Stmt *> v;
        while (!at(T::RBrace)) {
            if (at(T::Eof)) fail(cur().pos, "'}' bekleniyor, dosya bitti");
            v.push_back(stmt());
        }
        endPos = cur().pos;
        ++p;
        return v;
    }
    Stmt *block() {
        auto *s = P.newStmt(SK::Block, cur().pos);
        s->body = blockBody(s->endPos);
        return s;
    }
    // if/while/for gövdesi: her zaman blok (süslüsüz tek deyim de blok sayılır)
    std::vector<Stmt *> bodyOf(Pos &endPos) {
        if (at(T::LBrace)) return blockBody(endPos);
        std::vector<Stmt *> v;
        v.push_back(stmt());
        endPos = cur().pos;
        return v;
    }
    Stmt *stmt() {
        Pos pos = cur().pos;
        switch (cur().k) {
        case T::LBrace: return block();
        case T::KwIf: {
            ++p;
            auto *s = P.newStmt(SK::If, pos);
            expect(T::LParen);
            s->e = expr();
            expect(T::RParen);
            s->body = bodyOf(s->endPos);
            if (accept(T::KwElse)) {
                s->hasElse = true;
                Pos ep;
                s->elseBody = bodyOf(ep);
            }
            return s;
        }
        case T::KwWhile: {
            ++p;
            auto *s = P.newStmt(SK::While, pos);
            expect(T::LParen);
            s->e = expr();
            expect(T::RParen);
            s->body = bodyOf(s->endPos);
            return s;
        }
        case T::KwFor: {
            ++p;
            auto *s = P.newStmt(SK::For, pos);
            expect(T::LParen);
            if (!at(T::Semi)) s->init = looksLikeDecl() ? varDecl() : simple();
            expect(T::Semi, "for başlığı");
            if (!at(T::Semi)) s->e = expr();
            expect(T::Semi, "for başlığı");
            if (!at(T::RParen)) s->step = simple();
            expect(T::RParen);
            s->body = bodyOf(s->endPos);
            return s;
        }
        case T::KwBreak: { ++p; expect(T::Semi); return P.newStmt(SK::Break, pos); }
        case T::KwContinue: { ++p; expect(T::Semi); return P.newStmt(SK::Continue, pos); }
        case T::KwReturn: {
            ++p;
            auto *s = P.newStmt(SK::Return, pos);
            if (!at(T::Semi)) s->e = expr();
            expect(T::Semi);
            return s;
        }
        default: break;
        }
        Stmt *s = looksLikeDecl() ? varDecl() : simple();
        expect(T::Semi);
        return s;
    }

    // ---- üst düzey
    void typeDecl() {
        bool isClass = at(T::KwClass);
        ++p;
        P.types.emplace_back();
        TypeInfo &ti = P.types.back();
        ti.isClass = isClass;
        ti.pos = cur().pos;
        ti.name = expectIdent("tip adı");
        expect(T::LBrace);
        while (!at(T::RBrace)) {
            if (at(T::Eof)) fail(cur().pos, "'}' bekleniyor, dosya bitti");
            if (typeLen(p) == 0 || t[p + typeLen(p)].k != T::Ident) {
                if (at(T::Ident) && peek().k == T::LParen) fail(cur().pos, "metot yok: class/struct yalnızca alan içerir");
                fail(cur().pos, "alan bildirimi bekleniyor (Tip ad;)");
            }
            FieldDecl fd;
            fd.te = parseType();
            fd.pos = cur().pos;
            fd.name = expectIdent("alan adı");
            if (at(T::LParen)) fail(cur().pos, "metot yok: class/struct yalnızca alan içerir");
            ti.decls.push_back(fd);
            expect(T::Semi);
        }
        ++p;
    }
public:
    void run() {
        while (!at(T::Eof)) {
            if (at(T::KwStruct) || at(T::KwClass)) { typeDecl(); continue; }
            if (typeLen(p) == 0) fail(cur().pos, std::string("bildirim bekleniyor (struct, class veya fonksiyon), ") + tokName(cur().k) + " bulundu");
            P.funcs.emplace_back();
            FuncInfo &f = P.funcs.back();
            f.retTexpr = parseType();
            f.pos = cur().pos;
            f.name = expectIdent("fonksiyon adı");
            expect(T::LParen);
            if (!at(T::RParen)) do {
                    TypeExpr te = parseType();
                    Pos pp = cur().pos;
                    std::string n = expectIdent("parametre adı");
                    f.paramDecls.push_back({te, n});
                    f.paramPos.push_back(pp);
                } while (accept(T::Comma));
            expect(T::RParen);
            if (!at(T::LBrace)) fail(cur().pos, "fonksiyon gövdesi '{' ile başlamalı");
            f.body = block();
        }
    }
};

} // namespace

void parseProgram(const std::vector<Token> &toks, Program &P) {
    Parser ps(toks, P);
    ps.run();
}

} // namespace saqut::fe0
