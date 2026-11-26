#ifndef DB_VALUE_H
#define DB_VALUE_H

#include <cstdint>
#include <string>
#include <variant>
#include <vector>

namespace db {

enum class ColumnType {
    Integer,
    Text
};

using Value = std::variant<
    std::int64_t,
    std::string,
    std::monostate,
    double
>;

struct Column {
    std::string name;
    ColumnType type;

    bool primaryKey = false;
    bool unique = false;
    bool notNull = false;
};


using Row = std::vector<Value>;

std::string valueToString(const Value& value);

} // namespace db

#endif
