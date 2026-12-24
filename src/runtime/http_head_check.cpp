// The header rules of a request (http_head_check.h).
#include "runtime/http_head_check.h"

#include "runtime/http_target.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cctype>

namespace saqut::rt {

namespace {

// The values of one field name, in order.
std::vector<std::string_view> valuesOf(const HttpRequestData &request, std::string_view name) {
    std::vector<std::string_view> values;
    for (const auto &[field, value] : request.headers)
        if (field == name)
            values.push_back(value);
    return values;
}

void normalize(HttpRequestData &request) {
    for (auto &[name, value] : request.headers) {
        std::transform(name.begin(), name.end(), name.begin(),
                       [](unsigned char c) { return std::tolower(c); });
        size_t end = value.find_last_not_of(" \t");
        value.erase(end == std::string::npos ? 0 : end + 1);
        value.erase(0, std::min(value.find_first_not_of(" \t"), value.size()));
    }
}

HttpRefusal checkHost(const HttpRequestData &request) {
    auto hosts = valuesOf(request, "host");
    // mutation 834: two `Host` fields pass
    if (hosts.size() > 1 && compilerMutation() != 834)
        return {400, "more than one Host field"};
    // mutation 835: HTTP/1.1 needs no `Host`
    if (hosts.empty() && !request.http10 && compilerMutation() != 835)
        return {400, "no Host field"};
    // mutation 836: any text is a host
    if (!hosts.empty() && !isValidAuthority(hosts[0]) && compilerMutation() != 836)
        return {400, "bad Host field"};
    return {};
}

HttpRefusal checkLengthFields(const HttpRequestData &request, const HttpLimits &limits,
                              bool &hasBody) {
    auto codings = valuesOf(request, "transfer-encoding");
    auto lengths = valuesOf(request, "content-length");
    if (!codings.empty()) {
        if (codings.size() > 1 || !lengths.empty())
            return {400, "conflicting length fields"};
        // mutation 837: HTTP/1.0 may send `Transfer-Encoding`
        if (request.http10 && compilerMutation() != 837)
            return {400, "Transfer-Encoding in HTTP/1.0"};
        // mutation 838: a coding before `chunked` is left to llhttp, which takes it
        if (!equalsIgnoringCase(codings[0], "chunked") && compilerMutation() != 838)
            return {501, "only the chunked transfer coding is served"};
        hasBody = true;
        return {};
    }
    if (lengths.empty())
        return {};
    if (lengths.size() > 1 || lengths[0].empty() ||
        lengths[0].find_first_not_of("0123456789") != std::string_view::npos)
        return {400, "bad Content-Length"};
    size_t length = 0;
    for (char digit : lengths[0]) {
        length = length * 10 + static_cast<size_t>(digit - '0');
        // mutation 839: a length above the limit is read
        if (length > limits.bodyBytes && compilerMutation() != 839)
            return {413, "the body is too large"};
    }
    hasBody = length > 0;
    return {};
}

HttpRefusal checkExpect(const HttpRequestData &request, bool hasBody, HttpHeadFacts &facts) {
    if (request.http10)
        return {};
    for (std::string_view value : valuesOf(request, "expect")) {
        // mutation 840: every expectation is taken for `100-continue`
        if (!equalsIgnoringCase(value, "100-continue") && compilerMutation() != 840)
            return {417, "unknown expectation"};
        facts.expectsContinue = hasBody;
    }
    return {};
}

} // namespace

HttpRefusal checkRequestHead(HttpRequestData &request, std::string_view target,
                             const HttpLimits &limits, HttpHeadFacts &facts) {
    normalize(request);
    if (request.method == "CONNECT")
        return {501, "CONNECT is not served"};
    std::string authority;
    if (auto refusal = splitTarget(target, request.path, request.query, authority); refusal.status)
        return refusal;
    if (auto refusal = checkHost(request); refusal.status)
        return refusal;
    bool hasBody = false;
    if (auto refusal = checkLengthFields(request, limits, hasBody); refusal.status)
        return refusal;
    if (auto refusal = checkExpect(request, hasBody, facts); refusal.status)
        return refusal;
    if (!authority.empty()) { // RFC 9112 §3.2.2: it replaces `Host`
        auto &headers = request.headers;
        headers.erase(std::remove_if(headers.begin(), headers.end(),
                                     [](const auto &field) { return field.first == "host"; }),
                      headers.end());
        headers.emplace_back("host", authority);
    }
    return {};
}

} // namespace saqut::rt
