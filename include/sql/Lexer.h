#ifndef SQL_LEXER_H
#define SQL_LEXER_H

#include "sql/Token.h"

#include <string>
#include <vector>

namespace sql {

class Lexer {
public:
    explicit Lexer(std::string input);

    std::vector<Token> tokenize() const;

private:
    std::string input_;
};

} // namespace sql

#endif
