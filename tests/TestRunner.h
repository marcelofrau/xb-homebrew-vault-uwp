// Minimal zero-dependency C++20 unit test harness for XBVaultTests.
#pragma once

#include <cmath>
#include <cstdio>
#include <functional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace xbv::test {

struct TestFailure : std::runtime_error {
    using std::runtime_error::runtime_error;
};

struct TestCase {
    std::string suite;
    std::string name;
    std::function<void()> fn;
};

inline std::vector<TestCase>& Registry() {
    static std::vector<TestCase> tests;
    return tests;
}

struct Registrar {
    Registrar(const char* suite, const char* name, std::function<void()> fn) {
        Registry().push_back({suite, name, std::move(fn)});
    }
};

inline void Fail(const char* file, int line, const std::string& msg) {
    std::ostringstream oss;
    oss << file << ":" << line << ": " << msg;
    throw TestFailure(oss.str());
}

template <typename A, typename B>
inline void CheckEq(const A& a, const B& b, const char* exprA, const char* exprB, const char* file, int line) {
    if (!(a == b)) {
        std::ostringstream oss;
        oss << "CHECK_EQ(" << exprA << ", " << exprB << ") failed";
        Fail(file, line, oss.str());
    }
}

template <typename A, typename B>
inline void CheckNe(const A& a, const B& b, const char* exprA, const char* exprB, const char* file, int line) {
    if (a == b) {
        std::ostringstream oss;
        oss << "CHECK_NE(" << exprA << ", " << exprB << ") failed";
        Fail(file, line, oss.str());
    }
}

inline void CheckNear(double a, double b, double eps, const char* exprA, const char* exprB, const char* file, int line) {
    if (std::fabs(a - b) > eps) {
        std::ostringstream oss;
        oss << "CHECK_NEAR(" << exprA << "=" << a << ", " << exprB << "=" << b << ", eps=" << eps << ") failed";
        Fail(file, line, oss.str());
    }
}

}  // namespace xbv::test

#define XBV_CAT_INNER(a, b) a##b
#define XBV_CAT(a, b) XBV_CAT_INNER(a, b)

#define TEST_CASE(suite, name)                                                                               \
    static void XBV_CAT(xbv_test_fn_, __LINE__)();                                                           \
    static ::xbv::test::Registrar XBV_CAT(xbv_test_reg_, __LINE__)(suite, name,                              \
                                                                   XBV_CAT(xbv_test_fn_, __LINE__));         \
    static void XBV_CAT(xbv_test_fn_, __LINE__)()

#define CHECK(expr)                                                                                          \
    do {                                                                                                     \
        if (!(expr)) ::xbv::test::Fail(__FILE__, __LINE__, "CHECK(" #expr ") failed");                       \
    } while (0)

#define CHECK_TRUE(expr) CHECK(expr)
#define CHECK_FALSE(expr) CHECK(!(expr))
#define CHECK_EQ(a, b) ::xbv::test::CheckEq((a), (b), #a, #b, __FILE__, __LINE__)
#define CHECK_NE(a, b) ::xbv::test::CheckNe((a), (b), #a, #b, __FILE__, __LINE__)
#define CHECK_NEAR(a, b, eps) ::xbv::test::CheckNear((a), (b), (eps), #a, #b, __FILE__, __LINE__)
#define CHECK_STR_CONTAINS(hay, needle)                                                                      \
    do {                                                                                                     \
        const std::string _h(hay);                                                                           \
        const std::string _n(needle);                                                                        \
        if (_h.find(_n) == std::string::npos)                                                                \
            ::xbv::test::Fail(__FILE__, __LINE__, "Expected \"" + _h + "\" to contain \"" + _n + "\"");      \
    } while (0)
