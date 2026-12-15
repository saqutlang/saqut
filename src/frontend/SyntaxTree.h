// Sözdizimi ağacı: arena'da tutulan, tek tip (SyntaxNode) düğümler; semantik bilgi yok, her düğüm
// SourceSpan taşır. Hatalı yerde ErrorExpression/ErrorStatement düğümü kalır, ayrıştırma sürer.
// Issue #311 adım 3. Tek tip düğüm seçildi: LSP/dökümleme/gezinme tek yerde, tür başına sınıf yok.
//
// Çocuk düzeni (text = düğümün adı/işleci/yazımı):
//   Integer/Double/String/Bool/Null/This/Name   text = kaynak yazımı; çocuk yok
//   Paren [ifade]        Unary text=op [işlenen]      Binary text=op [sol, sağ]
//   Cast text=kip("" ya da wrap clamp truncate round floor ceil) [ifade, hedef tip]
//   Call [çağrılan, bağımsız değişkenler...]  MoveArgument/CopyArgument [ifade]
//   Member text=alan [nesne]   Index [nesne, indeks]   Propagate [ifade]
//   Catch text=bağlanan ad [ifade, blok]   Else [ifade, blok]
//   Lambda [dönüş tipi, ParameterList, blok]   New [tip, bağımsız değişkenler...]
//   StructLiteral [FieldInitializer...]   FieldInitializer text=alan [ifade]
//   IfStatement/IfExpression [koşul, blok, (blok | If)?]   While* [koşul, blok]
//   For* [başlatıcı|Missing, koşul|Missing, adım|Missing, blok]
//   NamedType text=ad [tip bağımsız değişkenleri...]   ArrayType [eleman tipi]
//   FunctionType [dönüş tipi, parametre tipleri...]
//   Block [komutlar...]   Let/Const [Declarator...]   Declarator text=ad [tip|Missing, başlatıcı?]
//   Assignment text=op [hedef, değer]   ExpressionStatement [ifade]   Return [ifade?]   Yield
//   [ifade] Parameter text=ad [tip|Missing]   ParameterList [Parameter...] Function(exported)
//   text=ad [dönüş tipi, ParameterList, blok]   Struct(exported) text=ad [Field...] Field text=ad
//   [tip, başlatıcı?] (access alanı: text yerine `access`)   Class(exported) text=ad [üyeler...]
//   MemberGroup access [üyeler...]   Method [dönüş tipi, ParameterList, blok] text=ad
//   Enum(exported) text=ad [EnumMember...]   EnumMember text=ad (integerValue/hasValue)
//   Import [ImportSpecifier..., String(yol)]   ImportSpecifier text=ad (as: ikinci çocuk Name)
//   SourceUnit [üst seviye öğeler...]
#pragma once

#include "frontend/SourceFile.h"
#include "frontend/SourceSpan.h"

#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace saqut::frontend {

enum class NodeKind {
#define NODE(name) name,
#include "frontend/SyntaxNodeKinds.def"
#undef NODE
};

std::string_view nodeKindName(NodeKind kind);

struct SyntaxNode {
    NodeKind kind = NodeKind::Missing;
    SourceSpan span;
    std::string_view text;
    std::string_view
        access; // Field/Method/MemberGroup: "public" | "private" | "" (varsayılan private)
    uint64_t integerValue = 0; // Integer, EnumMember değeri
    double doubleValue = 0;    // Double
    bool exported = false;     // `export` öneki
    bool hasValue = false;     // EnumMember: `= değer` yazılmış
    std::vector<const SyntaxNode *> children;
};

// Düğümleri sahiplenir; adresler sabittir (deque). Ayrıştırıcıdan sonra değişmez kabul edilir.
class SyntaxArena {
  public:
    SyntaxNode *create(NodeKind kind, SourceSpan span, std::string_view text = {});
    size_t size() const { return nodes_.size(); }

  private:
    std::deque<SyntaxNode> nodes_;
};

struct SyntaxTree {
    SyntaxArena arena;
    const SyntaxNode *root = nullptr;
    size_t progressGuardTrips = 0; // parser loop made no progress (must stay 0; tests assert)
    size_t maxDepth = 0;           // deepest recursion level reached while parsing
};

// Tüm düğümler (kök dahil), ön sıra; özyinelemesiz (çok derin ağaçlarda yığın taşmaz).
std::vector<const SyntaxNode *> collectNodes(const SyntaxNode &root);

// Deterministik S-ifadesi: `(Tür "metin" çocuk...)`; konumlu biçimde `(Tür satır:sütun "metin"
// ...)`. Çok satırlı çıktıda her düğüm kendi satırında, 2 boşluk girintili (golden dosyalar için).
std::string dumpSyntaxTree(const SyntaxNode &root, const SourceFile *positions = nullptr);
// Tek satırlık kısa biçim (testlerde ağaç şekli karşılaştırması).
std::string dumpSyntaxTreeCompact(const SyntaxNode &root);

} // namespace saqut::frontend
