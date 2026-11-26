#include "sql/Lexer.h"

#include <cctype>
#include <stdexcept>
#include <utility>

namespace sql {

namespace {

bool isIdentifierStart(char c) {
    const auto ch = static_cast<unsigned char>(c);

    return std::isalpha(ch) || c == '_';
}

bool isIdentifierPart(char c) {
    const auto ch = static_cast<unsigned char>(c);

    return std::isalnum(ch) || c == '_';
}

bool isDigit(char c) {
    return std::isdigit(
        static_cast<unsigned char>(c)
    ) != 0;
}

} // namespace

Lexer::Lexer(std::string input)
    : input_(std::move(input)) {}

std::vector<Token> Lexer::tokenize() const {
    std::vector<Token> tokens;
    std::size_t i = 0;

    while (i < input_.size()) {
        const char c = input_[i];

        // Skip whitespace.
        if (std::isspace(
                static_cast<unsigned char>(c))) {
            ++i;
            continue;
        }

        // SQL single-line comments: -- comment
        if (c == '-' &&
            i + 1 < input_.size() &&
            input_[i + 1] == '-') {

            i += 2;

            while (i < input_.size() &&
                   input_[i] != '\n') {
                ++i;
            }

            continue;
        }

        const std::size_t start = i;

        // Identifiers and SQL keywords.
        if (isIdentifierStart(c)) {
            ++i;

            while (i < input_.size() &&
                   isIdentifierPart(input_[i])) {
                ++i;
            }

            tokens.push_back({
                TokenType::Identifier,
                input_.substr(start, i - start),
                start
            });

            continue;
        }

        // Integer literals, including negatives.
        if (isDigit(c) ||
            (c == '-' &&
             i + 1 < input_.size() &&
             isDigit(input_[i + 1]))) {

            if (input_[i] == '-') {
                ++i;
            }

            while (i < input_.size() &&
                   isDigit(input_[i])) {
                ++i;
            }

            tokens.push_back({
                TokenType::Number,
                input_.substr(start, i - start),
                start
            });

            continue;
        }

        // SQL string literal using single quotes.
        // An embedded quote is written as ''.
        if (c == '\'') {
            ++i;

            std::string value;
            bool closed = false;

            while (i < input_.size()) {
                if (input_[i] == '\'') {
                    if (i + 1 < input_.size() &&
                        input_[i + 1] == '\'') {

                        value += '\'';
                        i += 2;
                        continue;
                    }

                    ++i;
                    closed = true;
                    break;
                }

                value += input_[i++];
            }

            if (!closed) {
                throw std::runtime_error(
                    "Unterminated SQL string at position " +
                    std::to_string(start)
                );
            }

            tokens.push_back({
                TokenType::String,
                value,
                start
            });

            continue;
        }

        // Two-character comparison operators.
        if (i + 1 < input_.size()) {
            const std::string pair =
                input_.substr(i, 2);

            if (pair == "<=" ||
                pair == ">=" ||
                pair == "!=" ||
                pair == "<>") {

                tokens.push_back({
                    TokenType::Symbol,
                    pair,
                    start
                });

                i += 2;
                continue;
            }
        }

        // Single-character SQL symbols.
                
        if (c == '(' || c == ')' ||
            c == ',' || c == ';' ||
            c == '*' || c == '=' ||
            c == '<' || c == '>' ||
            c == '.') {

            tokens.push_back({
                TokenType::Symbol,
                std::string(1, c),
                start
            });

            ++i;
            continue;
        }

        throw std::runtime_error(
            "Unexpected character at position " +
            std::to_string(i) +
            ": " + std::string(1, c)
        );
    }

    tokens.push_back({
        TokenType::End,
        "",
        input_.size()
    });

    return tokens;
}

} // namespace sql
