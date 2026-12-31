#include "calculator.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <string>

namespace {

class Parser {
public:
    explicit Parser(const std::wstring& text) : text_(text) {}

    bool parse(double& result, std::wstring& error) {
        if (trim().empty()) {
            error = L"Expresión vacía.";
            return false;
        }

        const double value = parseExpression();
        if (!ok_) {
            error = error_;
            return false;
        }

        skipWhitespace();
        if (position_ != text_.size()) {
            error = L"Token inesperado.";
            return false;
        }

        result = value;
        return true;
    }

private:
    std::wstring trim() const {
        const std::wstring ws = L" \t\r\n";
        const auto first = text_.find_first_not_of(ws);
        if (first == std::wstring::npos) return L"";
        const auto last = text_.find_last_not_of(ws);
        return text_.substr(first, last - first + 1);
    }

    void skipWhitespace() {
        while (position_ < text_.size() && std::iswspace(text_[position_])) ++position_;
    }

    bool fail(const std::wstring& message) {
        if (!ok_) return false;
        ok_ = false;
        error_ = message;
        return false;
    }

    double parseExpression() {
        double value = parseTerm();
        if (!ok_) return 0.0;

        while (true) {
            skipWhitespace();
            if (position_ >= text_.size()) break;
            if (text_[position_] != L'+' && text_[position_] != L'-') break;

            const wchar_t operation = text_[position_++];
            const double right = parseTerm();
            if (!ok_) return 0.0;
            value = (operation == L'+') ? value + right : value - right;
        }
        return value;
    }

    double parseTerm() {
        double value = parseFactor();
        if (!ok_) return 0.0;

        while (true) {
            skipWhitespace();
            if (position_ >= text_.size()) break;
            if (text_[position_] != L'*' && text_[position_] != L'/') break;

            const wchar_t operation = text_[position_++];
            const double right = parseFactor();
            if (!ok_) return 0.0;
            if (operation == L'*') {
                value *= right;
            } else {
                if (right == 0.0) {
                    fail(L"División por cero.");
                    return 0.0;
                }
                value /= right;
            }
        }
        return value;
    }

    double parseFactor() {
        skipWhitespace();
        if (position_ >= text_.size()) {
            fail(L"Número inesperado.");
            return 0.0;
        }

        if (text_[position_] == L'+' || text_[position_] == L'-') {
            const bool negative = text_[position_] == L'-';
            ++position_;
            const double value = parseFactor();
            if (!ok_) return 0.0;
            return negative ? -value : value;
        }

        if (text_[position_] == L'(') {
            ++position_;
            const double value = parseExpression();
            if (!ok_) return 0.0;
            skipWhitespace();
            if (position_ >= text_.size() || text_[position_] != L')') {
                fail(L"Falta cerrar el paréntesis.");
                return 0.0;
            }
            ++position_;
            return value;
        }

        return parseNumber();
    }

    double parseNumber() {
        skipWhitespace();
        const size_t start = position_;
        bool hasDigit = false;

        while (position_ < text_.size() && std::iswdigit(text_[position_])) {
            ++position_;
            hasDigit = true;
        }

        if (position_ < text_.size() && text_[position_] == L'.') {
            ++position_;
            while (position_ < text_.size() && std::iswdigit(text_[position_])) {
                ++position_;
                hasDigit = true;
            }
        }

        if (!hasDigit) {
            fail(L"Número inválido.");
            return 0.0;
        }

        const std::wstring number = text_.substr(start, position_ - start);
        char buffer[128];
        for (size_t index = 0; index < number.size() && index < sizeof(buffer) - 1; ++index) {
            buffer[index] = static_cast<char>(number[index]);
        }
        buffer[std::min(number.size(), sizeof(buffer) - 1)] = L'\0';

        errno = 0;
        char* end = nullptr;
        const double value = std::strtod(buffer, &end);
        if (end == buffer || (end && *end != L'\0') || errno == ERANGE) {
            fail(L"Número inválido.");
            return 0.0;
        }
        return value;
    }

    const std::wstring& text_;
    size_t position_ = 0;
    bool ok_ = true;
    std::wstring error_;
};

} // namespace

bool evaluateExpression(const std::wstring& expression, double& result, std::wstring& error) {
    Parser parser(expression);
    return parser.parse(result, error);
}

std::wstring formatCalculatorResult(double value) {
    if (!std::isfinite(value)) return L"—";

    wchar_t buffer[128];
    std::swprintf(buffer, _countof(buffer), L"%.12g", value);
    return buffer;
}
