// The request line and the target of a request (http_target.h).
#include "runtime/http_target.h"

#include "support/CompilerMutation.h"

#include <cctype>

namespace saqut::rt {

namespace {

constexpr HttpRefusal kBadRequestLine{400, "bad request line"};

bool isDigit(char c) { return c >= '0' && c <= '9'; }

bool isUpperCaseName(std::string_view name) {
    if (name.empty())
        return false;
    for (char c : name)
        if (c < 'A' || c > 'Z')
            return false;
    return true;
}

// `HTTP/1.0` and `HTTP/1.1` pass; another version or protocol is 505, anything else 400.
HttpRefusal checkVersion(std::string_view version) {
    size_t slash = version.find('/');
    if (slash == std::string_view::npos || version.size() != slash + 4 ||
        !isUpperCaseName(version.substr(0, slash)) || !isDigit(version[slash + 1]) ||
        version[slash + 2] != '.' || !isDigit(version[slash + 3]))
        return kBadRequestLine;
    // mutation 831: any protocol and any version pass on to llhttp
    if (version != "HTTP/1.1" && version != "HTTP/1.0" && compilerMutation() != 831)
        return {505, "only HTTP/1.1 and HTTP/1.0 are served"};
    return {};
}

int hexadecimal(char c) {
    if (isDigit(c))
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

HttpRefusal decodeOnce(std::string_view raw, std::string &path) {
    for (size_t i = 0; i < raw.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(raw[i]);
        if (c == '%') {
            int high = i + 2 < raw.size() ? hexadecimal(raw[i + 1]) : -1;
            int low = i + 2 < raw.size() ? hexadecimal(raw[i + 2]) : -1;
            if (high < 0 || low < 0)
                return {400, "bad percent encoding in the path"};
            c = static_cast<unsigned char>(high * 16 + low);
            i += 2;
            // mutation 832: `%00` and other control bytes reach the path
            if ((c < 0x20 || c == 0x7f) && compilerMutation() != 832)
                return {400, "control byte in the path"};
        }
        path.push_back(static_cast<char>(c));
    }
    return {};
}

bool hasParentName(std::string_view path) {
    size_t start = 0;
    while (start <= path.size()) {
        size_t stop = path.find('/', start);
        if (stop == std::string_view::npos)
            stop = path.size();
        if (path.substr(start, stop - start) == "..")
            return true;
        start = stop + 1;
    }
    return false;
}

// The visible ASCII characters but `#`: a target has no fragment.
bool isTargetText(std::string_view target) {
    for (char c : target)
        if (c < 0x21 || c > 0x7e || c == '#')
            return false;
    return true;
}

} // namespace

bool isToken(std::string_view text) {
    constexpr std::string_view marks = "!#$%&'*+-.^_`|~";
    if (text.empty())
        return false;
    for (char c : text)
        if (!std::isalnum(static_cast<unsigned char>(c)) && marks.find(c) == std::string_view::npos)
            return false;
    return true;
}

bool equalsIgnoringCase(std::string_view text, std::string_view lowerCase) {
    if (text.size() != lowerCase.size())
        return false;
    for (size_t i = 0; i < text.size(); ++i)
        if (std::tolower(static_cast<unsigned char>(text[i])) != lowerCase[i])
            return false;
    return true;
}

HttpRefusal checkRequestLine(std::string_view line) {
    size_t first = line.find(' ');
    size_t second = first == std::string_view::npos ? first : line.find(' ', first + 1);
    if (second == std::string_view::npos)
        return kBadRequestLine;
    std::string_view method = line.substr(0, first);
    std::string_view target = line.substr(first + 1, second - first - 1);
    std::string_view version = line.substr(second + 1);
    // mutation 830: a second space is left to llhttp, which skips it
    bool spaced = version.find(' ') != std::string_view::npos;
    if (compilerMutation() == 830) {
        while (!target.empty() && target.front() == ' ')
            target.remove_prefix(1);
        version = version.substr(version.rfind(' ') + 1);
        spaced = false;
    }
    if (!isToken(method) || target.empty() || spaced)
        return kBadRequestLine;
    return checkVersion(version);
}

bool isValidAuthority(std::string_view authority) {
    std::string_view host = authority, port;
    if (!authority.empty() && authority.front() == '[') {
        size_t end = authority.find(']');
        if (end == std::string_view::npos || end == 1)
            return false;
        host = authority.substr(1, end - 1);
        std::string_view rest = authority.substr(end + 1);
        if (!rest.empty() && rest.front() != ':')
            return false;
        port = rest.empty() ? rest : rest.substr(1);
        for (char c : host)
            if (hexadecimal(c) < 0 && c != ':' && c != '.')
                return false;
    } else {
        size_t colon = authority.find(':');
        if (colon != std::string_view::npos) {
            host = authority.substr(0, colon);
            port = authority.substr(colon + 1);
        }
        for (char c : host)
            if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '.' && c != '_' &&
                c != '~' && c != '%')
                return false;
    }
    for (char c : port)
        if (!isDigit(c))
            return false;
    return !host.empty() && port.size() <= 5;
}

HttpRefusal splitTarget(std::string_view target, std::string &path, std::string &query,
                        std::string &authority) {
    if (!isTargetText(target))
        return {400, "bad character in the target"};
    if (target.size() > 7 && equalsIgnoringCase(target.substr(0, 7), "http://")) {
        std::string_view rest = target.substr(7);
        size_t end = rest.find_first_of("/?");
        authority = std::string(rest.substr(0, end));
        if (!isValidAuthority(authority))
            return {400, "bad authority in the target"};
        target = end == std::string_view::npos ? std::string_view() : rest.substr(end);
    } else if (target.front() != '/') {
        return {400, "the target must be a path or an http:// address"};
    }
    size_t mark = target.find('?');
    if (mark != std::string_view::npos) {
        query = std::string(target.substr(mark + 1));
        target = target.substr(0, mark);
    }
    if (target.empty())
        target = "/";
    if (HttpRefusal refusal = decodeOnce(target, path); refusal.status)
        return refusal;
    // mutation 833: a `..` that was percent encoded reaches the path
    if (hasParentName(path) && compilerMutation() != 833)
        return {400, "`..` in the path"};
    return {};
}

} // namespace saqut::rt
