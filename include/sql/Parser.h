#ifndef SQL_PARSER_H
#define SQL_PARSER_H

#include "sql/AST.h"
#include "sql/Token.h"

#include <cstddef>
#include <string>
#include <vector>

namespace sql {

class Parser {
public:
    explicit Parser(std::vector<Token> tokens);

    Statement parse();

private:
    std::vector<Token> tokens_;
    std::size_t position_ = 0;

    const Token& current() const;

    bool matchKeyword(const std::string& keyword);
    bool matchSymbol(const std::string& symbol);

    void expectKeyword(const std::string& keyword);
    void expectSymbol(const std::string& symbol);

    std::string expectIdentifier();
    db::Value parseValue();

    ComparisonOperator parseComparisonOperator();

    CreateTableStatement parseCreateTable();
    InsertStatement parseInsert();
    SelectStatement parseSelect();

    UpdateStatement parseUpdate();
    DeleteStatement parseDelete();

    std::string parseColumnReference();

    JoinClause parseJoinClause();

    // Parses WHERE column operator literal.
    Condition parseCondition();

    [[noreturn]] void error(
        const std::string& message
    ) const;

     std::vector<FilterTerm> parseBooleanPrimary();

    std::vector<FilterTerm> parseBooleanAnd();

    std::vector<FilterTerm> parseBooleanOr();


    bool isAggregateFunction() const;

    AggregateExpression parseAggregateExpression();

    SelectItem parseSelectItem();

};

} // namespace sql

#endif
