// frontendtest için küçük test çerçevesi: TEST(ad) kaydı, CHECK makroları. Bir test içinde
// başarısız CHECK testi başarısız sayar ama devam eder (tüm hatalar görünsün). Issue #311.
#pragma once

#include <functional>
#include <sstream>
#include <string>
#include <type_traits>
#include <vector>

namespace saqut::frontend::testing {

struct TestCase {
    std::string name;
    std::function<void()> body;
};

std::vector<TestCase> &registry();
void recordFailure(const std::string &message);

struct Registrar {
    Registrar(std::string name, std::function<void()> body) {
        registry().push_back({std::move(name), std::move(body)});
    }
};

template <typename T> std::string show(const T &value) {
    std::ostringstream stream;
    if constexpr (std::is_enum_v<T>)
        stream << static_cast<long long>(value); // enum sınıfları sayı olarak yazılır
    else
        stream << value;
    return stream.str();
}

} // namespace saqut::frontend::testing

#define TEST(name)                                                                                 \
    static void test_##name();                                                                     \
    static ::saqut::frontend::testing::Registrar registrar_##name(#name, test_##name);             \
    static void test_##name()

#define CHECK(condition)                                                                           \
    do {                                                                                           \
        if (!(condition))                                                                          \
            ::saqut::frontend::testing::recordFailure(std::string(__FILE__) + ":" +                \
                                                      std::to_string(__LINE__) +                   \
                                                      ": CHECK(" #condition ")");                  \
    } while (0)

#define CHECK_EQ(actual, expected)                                                                 \
    do {                                                                                           \
        auto actualValue = (actual);                                                               \
        auto expectedValue = (expected);                                                           \
        if (!(actualValue == expectedValue))                                                       \
            ::saqut::frontend::testing::recordFailure(                                             \
                std::string(__FILE__) + ":" + std::to_string(__LINE__) + ": " #actual " = " +      \
                ::saqut::frontend::testing::show(actualValue) + ", beklenen " +                    \
                ::saqut::frontend::testing::show(expectedValue));                                  \
    } while (0)

// Önkoşul: sağlanmazsa testi başarısız sayar ve testten çıkar (sonraki indekslemeler güvenli
// kalsın).
#define REQUIRE(condition)                                                                         \
    do {                                                                                           \
        if (!(condition)) {                                                                        \
            ::saqut::frontend::testing::recordFailure(std::string(__FILE__) + ":" +                \
                                                      std::to_string(__LINE__) +                   \
                                                      ": REQUIRE(" #condition ")");                \
            return;                                                                                \
        }                                                                                          \
    } while (0)
