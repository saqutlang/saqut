#include "language/Uri.h"

#include <filesystem>

namespace saqut::language {

namespace {

constexpr std::string_view kFileScheme = "file://";
constexpr std::string_view kStandardScheme = "saqut-std:";

int hexValue(char c) {
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

std::string percentDecode(std::string_view text) {
    std::string out;
    for (size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size() && hexValue(text[i + 1]) >= 0 &&
            hexValue(text[i + 2]) >= 0) {
            out += static_cast<char>(hexValue(text[i + 1]) * 16 + hexValue(text[i + 2]));
            i += 2;
        } else {
            out += text[i];
        }
    }
    return out;
}

} // namespace

std::optional<std::string> pathFromUri(std::string_view uri) {
    if (!uri.starts_with(kFileScheme))
        return std::nullopt;
    uri.remove_prefix(kFileScheme.size());
    size_t slash = uri.find('/');
    if (slash == std::string_view::npos)
        return std::nullopt;
    std::string_view host = uri.substr(0, slash);
    if (!host.empty() && host != "localhost")
        return std::nullopt;
    std::string path = percentDecode(uri.substr(slash));
    if (path.find('\0') != std::string::npos)
        return std::nullopt;
    return path;
}

std::string uriFromPath(std::string_view path) {
    constexpr char kHex[] = "0123456789ABCDEF";
    std::string uri(kFileScheme);
    for (char c : path) {
        bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                     c == '/' || c == '-' || c == '_' || c == '.' || c == '~';
        if (plain) {
            uri += c;
            continue;
        }
        auto byte = static_cast<unsigned char>(c);
        uri += '%';
        uri += kHex[byte >> 4];
        uri += kHex[byte & 15];
    }
    return uri;
}

std::string standardUri(std::string_view fileName) {
    if (fileName.starts_with("std/"))
        fileName.remove_prefix(4);
    return std::string(kStandardScheme) + "/" + std::string(fileName);
}

std::optional<std::string> standardFileFromUri(std::string_view uri) {
    if (!uri.starts_with(kStandardScheme))
        return std::nullopt;
    uri.remove_prefix(kStandardScheme.size());
    while (uri.starts_with("/"))
        uri.remove_prefix(1);
    return "std/" + percentDecode(uri);
}

std::string canonicalPath(const std::string &path) {
    std::error_code error;
    std::filesystem::path canonical = std::filesystem::weakly_canonical(path, error);
    if (error)
        return std::filesystem::path(path).lexically_normal().string();
    return canonical.string();
}

} // namespace saqut::language
