#ifndef SQL_TOKEN_H
#define SQL_TOKEN_H

#include <cstddef>
#include <string>

namespace sql {

enum class TokenType {
    Identifier,
    Number,
    String,
    Symbol,
    End
};

struct Token {
    TokenType type;
    std::string text;
    std::size_t position;
};

} // namespace sql

#endif
