#include "storage/BinaryStorage.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>
#include <algorithm>

namespace storage {

namespace {

namespace fs = std::filesystem;

constexpr std::array<char, 8> Magic = {
    'M', 'I', 'N', 'I', 'D', 'B', '0', '1'
};

constexpr std::uint32_t FormatVersion = 2;
constexpr std::uint32_t LegacyVersion = 1;

constexpr std::uint32_t MaxTables = 10000;
constexpr std::uint32_t MaxColumns = 1024;
constexpr std::uint64_t MaxRowsPerTable = 1000000;
constexpr std::uint32_t MaxStringBytes = 1024 * 1024;

// A conservative maximum for this in-memory loader.
constexpr std::uintmax_t MaxFileBytes =
    256ULL * 1024ULL * 1024ULL;

constexpr std::uint8_t NullTag = 0;
constexpr std::uint8_t IntegerTag = 1;
constexpr std::uint8_t TextTag = 2;

constexpr std::uint8_t PrimaryKeyFlag = 1;
constexpr std::uint8_t UniqueFlag = 2;
constexpr std::uint8_t NotNullFlag = 4;

constexpr std::uint64_t HashOffset =
    14695981039346656037ULL;

constexpr std::uint64_t HashPrime =
    1099511628211ULL;

[[noreturn]] void invalidFile(
    const std::string& reason
) {
    throw std::runtime_error(
        "Invalid database file: " + reason
    );
}

std::uint64_t calculateChecksum(
    const std::string& bytes
) {
    std::uint64_t hash = HashOffset;

    for (unsigned char byte : bytes) {
        hash ^= static_cast<std::uint64_t>(byte);
        hash *= HashPrime;
    }

    return hash;
}

void writeUnsigned(
    std::ostream& output,
    std::uint64_t value,
    unsigned byteCount
) {
    for (unsigned i = 0; i < byteCount; ++i) {
        output.put(static_cast<char>(
            (value >> (i * 8)) & 0xFFu
        ));
    }

    if (!output) {
        throw std::runtime_error(
            "Failed to write database bytes."
        );
    }
}

std::uint64_t readUnsigned(
    std::istream& input,
    unsigned byteCount
) {
    std::uint64_t value = 0;

    for (unsigned i = 0; i < byteCount; ++i) {
        const int byte = input.get();

        if (byte == std::char_traits<char>::eof()) {
            invalidFile("Unexpected end of file.");
        }

        value |=
            static_cast<std::uint64_t>(
                static_cast<unsigned char>(byte)
            ) << (i * 8);
    }

    return value;
}

void writeString(
    std::ostream& output,
    const std::string& value
) {
    if (value.size() > MaxStringBytes) {
        throw std::runtime_error(
            "String exceeds storage size limit."
        );
    }

    writeUnsigned(output, value.size(), 4);

    output.write(
        value.data(),
        static_cast<std::streamsize>(value.size())
    );

    if (!output) {
        throw std::runtime_error(
            "Failed to write database string."
        );
    }
}

std::string readString(std::istream& input) {
    const auto length = static_cast<std::uint32_t>(
        readUnsigned(input, 4)
    );

    if (length > MaxStringBytes) {
        invalidFile("String exceeds size limit.");
    }

    std::string value(length, '\0');

    if (length != 0) {
        input.read(
            value.data(),
            static_cast<std::streamsize>(length)
        );

        if (!input) {
            invalidFile("Truncated string.");
        }
    }

    return value;
}

void writeValue(
    std::ostream& output,
    const db::Value& value
) {
    if (std::holds_alternative<std::monostate>(
            value)) {
        writeUnsigned(output, NullTag, 1);
        return;
    }

    if (const auto* number =
            std::get_if<std::int64_t>(&value)) {
        writeUnsigned(output, IntegerTag, 1);
        writeUnsigned(
            output,
            static_cast<std::uint64_t>(*number),
            8
        );
        return;
    }

    if (const auto* text =
            std::get_if<std::string>(&value)) {
        writeUnsigned(output, TextTag, 1);
        writeString(output, *text);
        return;
    }

    throw std::runtime_error(
        "Unsupported stored value type."
    );
}

db::Value readValue(std::istream& input) {
    const auto tag = readUnsigned(input, 1);

    if (tag == NullTag) {
        return std::monostate{};
    }

    if (tag == IntegerTag) {
        const std::uint64_t bits =
            readUnsigned(input, 8);

        std::int64_t number = 0;

        static_assert(
            sizeof(number) == sizeof(bits),
            "Expected 64-bit integers."
        );

        std::memcpy(&number, &bits, sizeof(number));

        return number;
    }

    if (tag == TextTag) {
        return readString(input);
    }

    invalidFile("Unknown value tag.");
}

void writeDatabase(
    const db::Database& database,
    std::ostream& output
) {
    output.write(
        Magic.data(),
        static_cast<std::streamsize>(Magic.size())
    );

    writeUnsigned(output, FormatVersion, 4);

    const auto names = database.listTables();

    if (names.size() > MaxTables) {
        throw std::runtime_error(
            "Too many tables."
        );
    }

    writeUnsigned(output, names.size(), 4);

    for (const auto& name : names) {
        const auto& table = database.getTable(name);

        if (table.columns().size() > MaxColumns ||
            table.rowCount() > MaxRowsPerTable) {
            throw std::runtime_error(
                "Table exceeds storage limits."
            );
        }

        writeString(output, table.name());

        writeUnsigned(
            output,
            table.columns().size(),
            4
        );

        for (const auto& column : table.columns()) {
            writeString(output, column.name);

            std::uint8_t type = 0;

            if (column.type ==
                db::ColumnType::Integer) {
                type = 1;
            }
            else if (column.type ==
                     db::ColumnType::Text) {
                type = 2;
            }
            else {
                throw std::runtime_error(
                    "Unsupported column type."
                );
            }

            writeUnsigned(output, type, 1);

            std::uint8_t flags = 0;

            if (column.primaryKey) {
                flags |= PrimaryKeyFlag;
            }

            if (column.unique) {
                flags |= UniqueFlag;
            }

            if (column.notNull) {
                flags |= NotNullFlag;
            }

            writeUnsigned(output, flags, 1);
        }

        writeUnsigned(output, table.rowCount(), 8);

        for (const auto& row : table.rows()) {
            for (const auto& value : row) {
                writeValue(output, value);
            }
        }
    }
}

db::Database readDatabase(std::istream& input) {
    std::array<char, 8> header{};

    input.read(
        header.data(),
        static_cast<std::streamsize>(header.size())
    );

    if (!input || header != Magic) {
        invalidFile("Invalid header.");
    }

    const auto version = readUnsigned(input, 4);

    if (version != LegacyVersion &&
        version != FormatVersion) {
        invalidFile("Unsupported format version.");
    }

    const auto tableCount = readUnsigned(input, 4);

    if (tableCount > MaxTables) {
        invalidFile("Too many tables.");
    }

    db::Database database;

    for (std::uint64_t t = 0; t < tableCount; ++t) {
        const std::string name = readString(input);

        const auto columnCount = readUnsigned(input, 4);

        if (columnCount == 0 ||
            columnCount > MaxColumns) {
            invalidFile("Invalid column count.");
        }

        std::vector<db::Column> columns;
        columns.reserve(
            static_cast<std::size_t>(columnCount)
        );

        for (std::uint64_t c = 0;
             c < columnCount;
             ++c) {
            db::Column column;
            column.name = readString(input);

            const auto type = readUnsigned(input, 1);

            if (type == 1) {
                column.type = db::ColumnType::Integer;
            }
            else if (type == 2) {
                column.type = db::ColumnType::Text;
            }
            else {
                invalidFile("Unknown column type.");
            }

            const auto flags = readUnsigned(input, 1);

            if ((flags & ~std::uint64_t{7}) != 0) {
                invalidFile("Invalid constraint flags.");
            }

            column.primaryKey =
                (flags & PrimaryKeyFlag) != 0;

            column.unique =
                (flags & UniqueFlag) != 0;

            column.notNull =
                (flags & NotNullFlag) != 0;

            columns.push_back(std::move(column));
        }

        database.createTable(
            name, std::move(columns)
        );

        const auto rowCount = readUnsigned(input, 8);

        if (rowCount > MaxRowsPerTable) {
            invalidFile("Too many rows.");
        }

        auto& table = database.getTable(name);

        std::vector<db::Row> rows;
        rows.reserve(
            static_cast<std::size_t>(rowCount)
        );

        for (std::uint64_t r = 0;
             r < rowCount;
             ++r) {
            db::Row row;
            row.reserve(
                static_cast<std::size_t>(columnCount)
            );

            for (std::uint64_t c = 0;
                 c < columnCount;
                 ++c) {
                row.push_back(readValue(input));
            }

            rows.push_back(std::move(row));
        }

        // Reuse constraint validation.
        table.replaceRows(std::move(rows));
    }

    if (input.peek() !=
        std::char_traits<char>::eof()) {
        invalidFile("Unexpected trailing bytes.");
    }

    if (input.bad()) {
        invalidFile("Read failure.");
    }

    return database;
}

std::string readFile(const fs::path& path) {
    std::ifstream input(
        path,
        std::ios::binary | std::ios::ate
    );

    if (!input) {
        throw std::runtime_error(
            "Cannot open database file: " +
            path.string()
        );
    }

    const auto length = input.tellg();

    if (length < 0 ||
        static_cast<std::uintmax_t>(length) >
            MaxFileBytes) {
        invalidFile("Invalid file size.");
    }

    std::string bytes(
        static_cast<std::size_t>(length),
        '\0'
    );

    input.seekg(0, std::ios::beg);

    if (!bytes.empty()) {
        input.read(
            bytes.data(),
            static_cast<std::streamsize>(bytes.size())
        );

        if (!input) {
            invalidFile("Incomplete file read.");
        }
    }

    return bytes;
}

std::uint64_t checksumFromTrailer(
    const std::string& bytes
) {
    if (bytes.size() < 8) {
        invalidFile("Missing checksum.");
    }

    std::uint64_t checksum = 0;

    for (std::size_t i = 0; i < 8; ++i) {
        const auto byte =
            static_cast<unsigned char>(
                bytes[bytes.size() - 8 + i]
            );

        checksum |=
            static_cast<std::uint64_t>(byte)
            << (i * 8);
    }

    return checksum;
}

db::Database decodeFile(
    const std::string& completeBytes
) {
    if (completeBytes.size() < 16) {
        invalidFile("File too short.");
    }

    const std::string header(
        completeBytes.data(), 8
    );

    if (!std::equal(
            Magic.begin(),
            Magic.end(),
            header.begin())) {
        invalidFile("Invalid header.");
    }

    const auto* raw = reinterpret_cast<
        const unsigned char*
    >(completeBytes.data());

    std::uint32_t version = 0;

    for (unsigned i = 0; i < 4; ++i) {
        version |=
            static_cast<std::uint32_t>(raw[8 + i])
            << (i * 8);
    }

    std::string payload = completeBytes;

    if (version == FormatVersion) {
        if (payload.size() < 24) {
            invalidFile("Missing checksum.");
        }

        const std::uint64_t stored =
            checksumFromTrailer(payload);

        payload.resize(payload.size() - 8);

        const std::uint64_t calculated =
            calculateChecksum(payload);

        if (stored != calculated) {
            invalidFile("Checksum mismatch.");
        }
    }
    else if (version != LegacyVersion) {
        invalidFile("Unsupported format version.");
    }

    std::istringstream input(
        payload,
        std::ios::in | std::ios::binary
    );

    return readDatabase(input);
}

} // namespace

void BinaryStorage::save(
    const db::Database& database,
    const fs::path& path
) {
    if (path.empty()) {
        throw std::invalid_argument(
            "Database file path cannot be empty."
        );
    }

    const fs::path temporary =
        fs::path(path.string() + ".tmp");

    const fs::path backup =
        fs::path(path.string() + ".bak");

    if (fs::exists(temporary) || fs::exists(backup)) {
        throw std::runtime_error(
            "Recovery artifacts already exist. "
            "Run RECOVER before saving."
        );
    }

    // Serialize fully before touching the old file.
    std::ostringstream output(
        std::ios::out | std::ios::binary
    );

    writeDatabase(database, output);

    std::string bytes = output.str();

    const auto checksum = calculateChecksum(bytes);

    for (unsigned i = 0; i < 8; ++i) {
        bytes.push_back(static_cast<char>(
            (checksum >> (i * 8)) & 0xFFu
        ));
    }

    if (bytes.size() > MaxFileBytes) {
        throw std::runtime_error(
            "Database exceeds file size limit."
        );
    }

    try {
        {
            std::ofstream file(
                temporary,
                std::ios::binary | std::ios::trunc
            );

            if (!file) {
                throw std::runtime_error(
                    "Cannot create temporary file."
                );
            }

            file.write(
                bytes.data(),
                static_cast<std::streamsize>(bytes.size())
            );

            file.flush();

            if (!file) {
                throw std::runtime_error(
                    "Failed to write database."
                );
            }

            file.close();

            if (!file) {
                throw std::runtime_error(
                    "Failed to close database file."
                );
            }
        }

        // Validate the completed temporary file
        // before replacing any existing database.
        (void)decodeFile(readFile(temporary));

        const bool hadOriginal = fs::exists(path);

        if (hadOriginal) {
            fs::rename(path, backup);
        }

        try {
            fs::rename(temporary, path);
        }
        catch (...) {
            if (hadOriginal) {
                std::error_code error;

                if (!fs::exists(path, error)) {
                    fs::rename(backup, path, error);
                }
            }

            throw;
        }

        if (hadOriginal) {
            std::error_code error;
            fs::remove(backup, error);
        }
    }
    catch (...) {
        std::error_code error;
        fs::remove(temporary, error);
        throw;
    }
}

void BinaryStorage::load(
    db::Database& database,
    const fs::path& path
) {
    const std::string bytes = readFile(path);

    // The current database remains unchanged
    // unless all verification succeeds.
    db::Database loaded = decodeFile(bytes);

    database = std::move(loaded);
}

} // namespace storage
