#include "db/Database.h"
#include "db/Value.h"
#include "engine/QueryExecutor.h"
#include "engine/QueryPlanner.h"
#include "engine/TransactionManager.h"
#include "storage/BinaryStorage.h"
#include "storage/RecoveryManager.h"
#include "sql/Lexer.h"
#include "sql/Parser.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <iomanip>
#include <iostream>
#include <string>
#include <vector>

#include <sstream>

using namespace std;

// Render a query result as a simple table.
void printQueryResult(
    const engine::QueryResult& result
) {
    if (result.columnNames.empty()) {
        cout << result.message << '\n';
        return;
    }

    vector<size_t> widths;
    widths.reserve(result.columnNames.size());

    // Begin with column-header widths.
    for (const auto& name : result.columnNames) {
        widths.push_back(
            max<size_t>(name.size(), 4)
        );
    }

    // Expand widths to fit cell contents.
    for (const auto& row : result.rows) {
        for (size_t i = 0; i < row.size(); ++i) {
            const string text =
                db::valueToString(row[i]);

            widths[i] = max(
                widths[i],
                text.size()
            );
        }
    }

    cout << '\n';

    // Print headers.
    for (size_t i = 0;
         i < result.columnNames.size();
         ++i) {

        cout << left
             << setw(static_cast<int>(
                 widths[i] + 3
             ))
             << result.columnNames[i];
    }

    cout << '\n';

    // Print a separator.
    for (size_t width : widths) {
        cout << string(width, '-')
             << "   ";
    }

    cout << '\n';

    // Print returned rows.
    for (const auto& row : result.rows) {
        for (size_t i = 0; i < row.size(); ++i) {
            cout << left
                 << setw(static_cast<int>(
                     widths[i] + 3
                 ))
                 << db::valueToString(row[i]);
        }

        cout << '\n';
    }

    cout << '\n' << result.message << '\n';
}

// Check whether a command contains only whitespace.
bool isBlank(const string& input) {
    return all_of(
        input.begin(),
        input.end(),
        [](unsigned char c) {
            return isspace(c) != 0;
        }
    );
}

int main() {
    db::Database database;
    engine::QueryExecutor executor(database);

    engine::TransactionManager transactions(database);


    cout << "========================================\n";
    cout << "         MINI DATABASE ENGINE\n";
    cout << "               C++17\n";
    cout << "========================================\n";

    cout << "Supported: CREATE TABLE, INSERT, SELECT, "
        "UPDATE, DELETE\n";
    cout << "Type HELP for examples.\n";
    cout << "Type EXIT to quit.\n";
    cout << "Enter one SQL statement per line.\n";
    cout << "Storage: SAVE <file>, LOAD <file>\n";

    string input;

    while (true) {
        cout << "\nMiniDB> ";

        if (!getline(cin, input)) {
            break;
        }

        if (isBlank(input)) {
            continue;
        }

        // Console-specific commands.
        if (input == "EXIT" ||
            input == "exit" ||
            input == "QUIT" ||
            input == "quit") {

            cout << "Goodbye!\n";

            if (transactions.isActive()) {
                transactions.rollback();

                cout << "Uncommitted transaction "
                    << "rolled back before exit.\n";
            }

            break;
        }

        if (input == "HELP" ||
            input == "help") {

            cout << "\nExample commands:\n";
            cout << "CREATE TABLE students "
                    "(id INTEGER, name TEXT, age INTEGER);\n";
            cout << "INSERT INTO students "
                    "VALUES (1, 'Asad', 24);\n";
            cout << "SELECT * FROM students;\n";
            cout << "SELECT name FROM students "
                    "WHERE age > 22;\n";
            cout << "UPDATE students SET age = 25 "
                    "WHERE id = 1;\n";

            cout << "DELETE FROM students "
                    "WHERE id = 2;\n";

            cout << "SAVE data/company.db\n";
            cout << "LOAD data/company.db\n";   
            cout << "EXPLAIN SELECT ... FROM ... WHERE ...;\n";
            cout << "BEGIN;       Start a transaction\n";
            cout << "COMMIT;      Keep transaction changes\n";
            cout << "ROLLBACK;    Discard transaction changes\n";

            continue;
        }

        try {

            // Handle database file commands separately
            // from SQL statements.
            std::istringstream commandStream(input);

            std::string operation;
            commandStream >> operation;

            std::transform(
                operation.begin(),
                operation.end(),
                operation.begin(),
                [](unsigned char c) {
                    return static_cast<char>(
                        std::toupper(c)
                    );
                }
            );


            // Recognize optional trailing semicolons.
            std::string transactionCommand = operation;

            if (!transactionCommand.empty() &&
                transactionCommand.back() == ';') {
                transactionCommand.pop_back();
            }

            if (transactionCommand == "BEGIN" ||
                transactionCommand == "COMMIT" ||
                transactionCommand == "ROLLBACK") {

                // Accept a standalone transaction command
                // with or without a semicolon.
                std::string remaining;
                std::getline(commandStream, remaining);

                const auto first =
                    remaining.find_first_not_of(" \t\r\n");

                if (first != std::string::npos) {
                    remaining = remaining.substr(first);

                    if (remaining != ";") {
                        throw std::invalid_argument(
                            "Transaction command takes "
                            "no additional arguments."
                        );
                    }
                }

                if (transactionCommand == "BEGIN") {
                    transactions.begin();

                    cout << "Transaction started.\n";
                }
                else if (transactionCommand == "COMMIT") {
                    transactions.commit();

                    cout << "Transaction committed.\n";
                }
                else {
                    transactions.rollback();

                    cout << "Transaction rolled back.\n";
                }

                continue;
            }
            
            if (operation == "RECOVER") {
                if (transactions.isActive()) {
                    throw std::logic_error(
                        "RECOVER is not allowed during "
                        "an active transaction."
                    );
                }

                std::string filePath;
                std::getline(commandStream, filePath);

                const auto first =
                    filePath.find_first_not_of(" \t\r\n");

                if (first == std::string::npos) {
                    throw std::invalid_argument(
                        "RECOVER requires a file path."
                    );
                }

                const auto last =
                    filePath.find_last_not_of(" \t\r\n");

                filePath = filePath.substr(
                    first,
                    last - first + 1
                );

                const std::string source =
                    storage::RecoveryManager::recover(
                        database,
                        filePath
                    );

                cout << "Database recovered successfully "
                     << "from " << source << ".\n";

                continue;
            }

            if (operation == "SAVE" ||
                operation == "LOAD") {
                
                if (transactions.isActive()) {
                    throw std::logic_error(
                        "SAVE and LOAD are not allowed "
                        "during an active transaction. "
                        "Use COMMIT or ROLLBACK first."
                    );
                }


                std::string filePath;
                std::getline(commandStream, filePath);

                // Remove leading and trailing whitespace.
                const auto first =
                    filePath.find_first_not_of(" \t\r\n");

                if (first == std::string::npos) {
                    throw std::invalid_argument(
                        "Expected a database file path."
                    );
                }

                const auto last =
                    filePath.find_last_not_of(" \t\r\n");

                filePath = filePath.substr(
                    first,
                    last - first + 1
                );

                if (operation == "SAVE") {
                    storage::BinaryStorage::save(
                        database, filePath
                    );

                    cout << "Database saved successfully.\n";
                }
                else {
                    storage::BinaryStorage::load(
                        database, filePath
                    );

                    cout << "Database loaded successfully.\n";
                }

                continue;
            }


            if (operation == "EXPLAIN") {
                std::string sqlText;

                std::getline(commandStream, sqlText);

                const auto first =
                    sqlText.find_first_not_of(" \t\r\n");

                if (first == std::string::npos) {
                    throw std::invalid_argument(
                        "EXPLAIN requires a SELECT query."
                    );
                }

                sqlText = sqlText.substr(first);

                sql::Lexer explainLexer(sqlText);
                sql::Parser explainParser(
                    explainLexer.tokenize()
                );

                sql::Statement parsed =
                    explainParser.parse();

                const auto* select =
                    std::get_if<sql::SelectStatement>(
                        &parsed
                    );

                if (!select) {
                    throw std::invalid_argument(
                        "EXPLAIN supports SELECT only."
                    );
                }

                std::cout
                    << engine::QueryPlanner::explain(
                           database, *select
                       )
                    << '\n';

                continue;
            }


            // Step 1: Lexical analysis.
            sql::Lexer lexer(input);
            auto tokens = lexer.tokenize();

            // Step 2: Parse SQL into AST.
            sql::Parser parser(std::move(tokens));
            const sql::Statement statement =
                parser.parse();

            // Step 3: Execute parsed SQL.
            const auto result =
                executor.execute(statement);

            // Step 4: Display result.
            printQueryResult(result);
        }
        catch (const exception& error) {
            cout << "SQL Error: "
                 << error.what() << '\n';
        }
    }

    return 0;
}
