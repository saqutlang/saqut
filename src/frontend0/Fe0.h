// frontend0: ATILACAK mini frontend (.sqt -> HeavyIR). Kalıcı değil; amacı backend eksiklerini ve
// RC yerleştirme maliyetini ölçmek. Tek dosya, modül yok, ilk hatada durur.
#pragma once

#include "heavyir/HIR.h"

#include <deque>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace saqut::fe0 {

struct Pos {
    int line = 0, col = 0;
};
struct CompileError {
    Pos pos;
    std::string msg;
};
[[noreturn]] inline void fail(Pos p, const std::string &msg) { throw CompileError{p, msg}; }

// ------------------------------------------------------------------ lexer
enum class T {
    Eof, Ident, Int, Float, Str,
    LParen, RParen, LBrace, RBrace, LBrack, RBrack, Comma, Semi, Dot, Colon, Question,
    Plus, Minus, Star, Slash, Percent, Assign, Eq, Ne, Lt, Le, Gt, Ge, AndAnd, OrOr, Bang,
    KwIf, KwElse, KwWhile, KwFor, KwBreak, KwContinue, KwReturn, KwStruct, KwClass, KwNew, KwNull, KwTrue, KwFalse,
};
struct Token {
    T k = T::Eof;
    Pos pos;
    std::string s;               // Ident adı / string içeriği (ham bayt)
    unsigned __int128 iv = 0;    // Int
    double fv = 0;               // Float
};
std::vector<Token> lex(const std::string &src);
const char *tokName(T k);

// ------------------------------------------------------------------ tipler
enum class K { Void, Int, Float, Bool, Byte, String, Null, Struct, Class, Array, Opt };
struct TypeInfo;
struct Ty {
    K k;
    Ty *elem = nullptr;       // Array / Opt
    TypeInfo *ti = nullptr;   // Struct / Class
    std::string name;
    hir::Type *h = nullptr;   // HeavyIR karşılığı (Gen doldurur)
};
struct FieldInfo {
    std::string name;
    Ty *ty;
    Pos pos;
};
struct TypeExpr {
    Pos pos;
    std::string base;
    std::string suffix; // '[' = [], '?' = ?
};
struct FieldDecl {
    TypeExpr te;
    std::string name;
    Pos pos;
};
struct TypeInfo {
    std::vector<FieldDecl> decls; // parser'ın okuduğu bildirimler; sema fields'i doldurur
    std::string name;
    bool isClass;
    Pos pos;
    std::vector<FieldInfo> fields;
    Ty *ty = nullptr;
    hir::TypeDef *def = nullptr;
    int fieldIndex(const std::string &n) const {
        for (size_t i = 0; i < fields.size(); ++i)
            if (fields[i].name == n) return (int)i;
        return -1;
    }
};

class TypeTable {
public:
    TypeTable();
    Ty *void_, *int_, *float_, *bool_, *byte_, *string_, *null_;
    Ty *array(Ty *e);
    Ty *opt(Ty *e);
    Ty *named(TypeInfo *ti);
    Ty *builtinByName(const std::string &n) const; // int, float, bool, byte, string, void
private:
    std::deque<Ty> pool_;
    std::map<Ty *, Ty *> arrays_, opts_;
    Ty *mk(K k, std::string n);
};

inline bool isRef(const Ty *t) { return t->k == K::String || t->k == K::Class || t->k == K::Array || t->k == K::Opt; }
inline bool isNum(const Ty *t) { return t->k == K::Int || t->k == K::Float || t->k == K::Byte; }

// ------------------------------------------------------------------ AST
struct Sym {
    std::string name;
    Ty *ty = nullptr;
    bool isParam = false;
    unsigned paramIdx = 0;
    Pos pos;
    // Gen
    hir::Var *var = nullptr;
    hir::Param *param = nullptr;
    bool lateInit = false; // null olamayan referans yerel: `uninit` + `init` ($var tipi T, opt<T> değil)
};

enum class EK { IntLit, FloatLit, BoolLit, StrLit, NullLit, Name, Unary, Binary, Call, Cast, Field, Index, New, NewArray };
struct FuncInfo;
struct Expr {
    EK k;
    Pos pos;
    unsigned __int128 iv = 0;
    double fv = 0;
    bool bv = false;
    std::string sv;                 // string içeriği / Name / Call adı / Field adı / Cast hedefi / New tip adı
    T op = T::Eof;                  // Unary / Binary
    std::vector<Expr *> args;       // Binary(l,r), Unary(x), Call args, Field(base), Index(base,idx), New değerleri, NewArray(size)
    std::vector<std::string> fnames;// New alan adları
    std::vector<Pos> fpos;
    TypeExpr texpr;                 // NewArray eleman tipi
    // sema sonuçları
    Ty *ty = nullptr;
    Sym *sym = nullptr;
    bool unwrap = false;            // Name: T? değişken daraltılmış kullanılıyor
    FuncInfo *fn = nullptr;         // Call: kullanıcı fonksiyonu
    int builtin = 0;                // Call: yerleşik kimliği (Builtin)
    int fieldIdx = -1;              // Field
    bool isLen = false;             // Field: s.len / a.len
    TypeInfo *ti = nullptr;         // New
    bool hasCall = false, hasBranch = false;
};
enum Builtin { B_NONE = 0, B_PRINT, B_PRINTLN, B_TOSTRING, B_PUSH, B_CAST_INT, B_CAST_FLOAT, B_CAST_BYTE };

enum class SK { VarDecl, Assign, ExprStmt, If, While, For, Break, Continue, Return, Block };
struct Stmt {
    SK k;
    Pos pos;
    TypeExpr texpr;        // VarDecl
    std::string name;      // VarDecl
    Expr *e = nullptr;     // VarDecl init / Assign rhs / ExprStmt / cond / Return değeri
    Expr *lhs = nullptr;   // Assign
    std::vector<Stmt *> body, elseBody; // Block, If, While, For
    bool hasElse = false;
    Stmt *init = nullptr, *step = nullptr; // For
    Pos endPos;            // Block kapanış '}' konumu
    Sym *sym = nullptr;    // VarDecl
    bool loopTerminates = false;
};

struct FuncInfo {
    std::string name;
    Pos pos;
    TypeExpr retTexpr;
    std::vector<std::pair<TypeExpr, std::string>> paramDecls;
    std::vector<Pos> paramPos;
    Stmt *body = nullptr;
    // sema
    Ty *ret = nullptr;
    std::vector<Sym *> params;
    hir::Function *hf = nullptr;
    bool isMain = false;
};

struct Program {
    std::deque<Expr> exprs;
    std::deque<Stmt> stmts;
    std::deque<Sym> syms;
    std::deque<TypeInfo> types;
    std::deque<FuncInfo> funcs;
    TypeTable tt;
    Expr *newExpr(EK k, Pos p) { exprs.emplace_back(); exprs.back().k = k; exprs.back().pos = p; return &exprs.back(); }
    Stmt *newStmt(SK k, Pos p) { stmts.emplace_back(); stmts.back().k = k; stmts.back().pos = p; return &stmts.back(); }
    TypeInfo *findType(const std::string &n) { for (auto &t : types) if (t.name == n) return &t; return nullptr; }
    FuncInfo *findFunc(const std::string &n) { for (auto &f : funcs) if (f.name == n) return &f; return nullptr; }
};

void parseProgram(const std::vector<Token> &toks, Program &P);
void checkProgram(Program &P);
std::unique_ptr<hir::Module> generate(Program &P, const std::string &path);

// Yerleşik adlar: kullanıcı bunları ad olarak kullanamaz
bool isReservedName(const std::string &n);

struct CompileResult {
    std::unique_ptr<hir::Module> mod;
    std::string error; // "dosya:satır:sütun: mesaj"
};
CompileResult compile(const std::string &path, const std::string &source);

} // namespace saqut::fe0
