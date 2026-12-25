// The bytes of a response (http_response.h).
#include "runtime/http_response.h"
#include "runtime/ffi.h"

#include "runtime/http_target.h"
#include "support/CompilerMutation.h"

#include <algorithm>
#include <cstdio>
#include <ctime>

namespace saqut::rt {

namespace {

const char *reasonOf(int status) {
    switch (status) {
    case 101:
        return "Switching Protocols";
    case 200:
        return "OK";
    case 201:
        return "Created";
    case 202:
        return "Accepted";
    case 204:
        return "No Content";
    case 206:
        return "Partial Content";
    case 301:
        return "Moved Permanently";
    case 302:
        return "Found";
    case 303:
        return "See Other";
    case 304:
        return "Not Modified";
    case 307:
        return "Temporary Redirect";
    case 308:
        return "Permanent Redirect";
    case 400:
        return "Bad Request";
    case 401:
        return "Unauthorized";
    case 403:
        return "Forbidden";
    case 404:
        return "Not Found";
    case 405:
        return "Method Not Allowed";
    case 408:
        return "Request Timeout";
    case 409:
        return "Conflict";
    case 413:
        return "Content Too Large";
    case 414:
        return "URI Too Long";
    case 415:
        return "Unsupported Media Type";
    case 416:
        return "Range Not Satisfiable";
    case 417:
        return "Expectation Failed";
    case 429:
        return "Too Many Requests";
    case 431:
        return "Request Header Fields Too Large";
    case 500:
        return "Internal Server Error";
    case 501:
        return "Not Implemented";
    case 502:
        return "Bad Gateway";
    case 503:
        return "Service Unavailable";
    case 505:
        return "HTTP Version Not Supported";
    default:
        return ""; // the text of the status line may be empty
    }
}

// A value may hold tabs and bytes above ASCII, no other control byte: CR or LF would let data
// add fields of its own.
bool isFieldValue(const std::string &value) {
    for (unsigned char c : value)
        if ((c < 0x20 && c != '\t') || c == 0x7f)
            return false;
    return true;
}

// The time now in the form of RFC 9110 §5.6.7, whatever the locale is.
std::string dateNow() {
    static const char *const days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
    static const char *const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                         "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    time_t now = time(nullptr);
    tm parts{};
    gmtime_r(&now, &parts);
    char text[64];
    std::snprintf(text, sizeof text, "%s, %02d %s %d %02d:%02d:%02d GMT", days[parts.tm_wday],
                  parts.tm_mday, months[parts.tm_mon], parts.tm_year + 1900, parts.tm_hour,
                  parts.tm_min, parts.tm_sec);
    return text;
}

bool hasField(const HttpFields &fields, std::string_view lowerCaseName) {
    return std::any_of(fields.begin(), fields.end(), [&](const auto &field) {
        return equalsIgnoringCase(field.first, lowerCaseName);
    });
}

} // namespace

bool checkResponse(int status, const HttpFields &fields, std::string &why, int64_t *length) {
    if (length)
        *length = -1;
    // mutation 859: any number is a status
    if ((status < 200 || status > 599) && compilerMutation() != 859) {
        why = failedBecause(kErrorArgument, "the status must be between 200 and 599");
        return false;
    }
    for (const auto &[name, value] : fields) {
        if (!isToken(name)) {
            why = failedBecause(kErrorArgument, "bad header name");
            return false;
        }
        // mutation 860: CR and LF pass into the response
        if (!isFieldValue(value) && compilerMutation() != 860) {
            why = failedBecause(kErrorArgument,
                                "control character in the value of header `" + name + "`");
            return false;
        }
        if (length && equalsIgnoringCase(name, "content-length")) {
            if (*length >= 0 || value.empty() || value.size() > 18 ||
                value.find_first_not_of("0123456789") != std::string::npos) {
                why = failedBecause(kErrorArgument, "bad Content-Length");
                return false;
            }
            *length = std::stoll(value);
            continue;
        }
        for (const char *reserved : {"content-length", "connection", "transfer-encoding"})
            // mutation 861: a handler may write the fields that frame the response
            if (equalsIgnoringCase(name, reserved) && compilerMutation() != 861) {
                why = failedBecause(kErrorArgument,
                                    "header `" + name + "` is written by the library");
                return false;
            }
    }
    return true;
}

std::string serializeResponseHead(int status, const HttpFields &fields, int64_t framing,
                                  bool close) {
    std::string out = "HTTP/1.1 " + std::to_string(status) + " " + reasonOf(status) + "\r\n";
    for (const auto &[name, value] : fields)
        if (!equalsIgnoringCase(name, "content-length") || compilerMutation() == 861)
            out += name + ": " + value + "\r\n";
    // mutation 867: the library adds a second `Date` to the handler's own
    if (!hasField(fields, "date") || compilerMutation() == 867)
        out += "Date: " + dateNow() + "\r\n";
    // mutation 862: 204 and 304 carry a body and its length
    bool bodiless = (status == 204 || status == 304) && compilerMutation() != 862;
    if (!bodiless && framing >= 0)
        out += "Content-Length: " + std::to_string(framing) + "\r\n";
    if (!bodiless && framing == kHttpChunked)
        out += "Transfer-Encoding: chunked\r\n";
    if (close)
        out += "Connection: close\r\n";
    out += "\r\n";
    return out;
}

std::string serializeResponse(int status, const HttpFields &fields, const std::string &body,
                              bool head, bool close) {
    std::string out =
        serializeResponseHead(status, fields, static_cast<int64_t>(body.size()), close);
    bool bodiless = (status == 204 || status == 304) && compilerMutation() != 862;
    // mutation 863: the answer to HEAD carries the body
    if (!bodiless && (!head || compilerMutation() == 863))
        out += body;
    return out;
}

std::string serializeRefusal(const HttpRefusal &refusal) {
    return serializeResponse(refusal.status, {{"Content-Type", "text/plain; charset=utf-8"}},
                             std::string(refusal.reason) + "\n", false, true);
}

} // namespace saqut::rt
