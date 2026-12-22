#include "heavyir/PrinterText.h"

#include <cstdio>

namespace saqut::hir::printing {

std::string escape(const std::string &s) {
    std::string o = "\"";
    for (unsigned char c : s) {
        if (c >= 32 && c < 127 && c != '"' && c != '\\')
            o += (char)c;
        else {
            char b[5];
            std::snprintf(b, sizeof b, "\\%02X", c);
            o += b;
        }
    }
    return o + "\"";
}

std::string fmtInt(const ConstInt *c) {
    u128 v = c->value;
    bool neg = false;
    if (c->type->isSigned && (v >> (c->type->bits - 1)) & 1) {
        neg = true;
        v = ((((u128)1) << c->type->bits) - v) & ((((u128)1) << c->type->bits) - 1);
        if (v == 0)
            v = (u128)1 << (c->type->bits - 1);
    }
    std::string s;
    do {
        s.insert(s.begin(), char('0' + (int)(v % 10)));
        v /= 10;
    } while (v);
    return (neg ? "-" : "") + s;
}

std::string fmtFloat(double d) {
    char b[40];
    std::snprintf(b, sizeof b, "%.17g", d);
    std::string s = b;
    if (s.find_first_of(".eEni") == std::string::npos)
        s += ".0";
    return s;
}

bool nameOk(const std::string &s) {
    if (s.empty())
        return false;
    for (char c : s)
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '_' || c == '.'))
            return false;
    return true;
}

std::string locStr(const SrcLoc &l) {
    if (!l.valid())
        return "";
    return "  @" + std::to_string(l.file) + ":" + std::to_string(l.line) + ":" +
           std::to_string(l.col);
}

} // namespace saqut::hir::printing
