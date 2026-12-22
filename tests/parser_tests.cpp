
#include <bits/stdc++.h>
#include "sql/parser.h"

using namespace std;

// Checks a test condition.
void check(bool condition, const string& message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

// Converts SQL text into a parsed statement.
Statement parseSQL(const string& sql) {
    Lexer lexer(sql);
    vector<Token> tokens = lexer.tokenize();

    Parser parser(tokens);
    return parser.parse();
}

int main() {
    try {
        // Test CREATE TABLE.
        {
            Statement result = parseSQL("CREATE TABLE users;");

            check(
                result.type == StatementType::CREATE_TABLE,
                "CREATE TABLE parsing failed"
            );

            check(
                result.tableName == "users",
                "Incorrect CREATE TABLE name"
            );
        }

        // Test INSERT.
        {
            Statement result = parseSQL(
                "INSERT INTO users VALUES ('Siva');"
            );

            check(
                result.type == StatementType::INSERT,
                "INSERT parsing failed"
            );

            check(
                result.tableName == "users" &&
                result.stringValue == "Siva",
                "Incorrect INSERT values"
            );
        }

        // Test SELECT.
        {
            Statement result = parseSQL(
                "SELECT * FROM users WHERE id = 10;"
            );

            check(
                result.type == StatementType::SELECT &&
                result.tableName == "users" &&
                result.hasWhere &&
                result.numberValue == 10,
                "SELECT parsing failed"
            );
        }

        // Test DELETE.
        {
            Statement result = parseSQL(
                "DELETE FROM users WHERE id = 5;"
            );

            check(
                result.type == StatementType::DELETE &&
                result.tableName == "users" &&
                result.hasWhere &&
                result.numberValue == 5,
                "DELETE parsing failed"
            );
        }

        // Test UPDATE assignment and primary-key condition.
        {
            Statement result = parseSQL(
                "UPDATE students SET age = 22 WHERE id = 2;"
            );
            check(
                result.type == StatementType::UPDATE &&
                result.tableName == "students" &&
                result.assignmentColumnName == "age" &&
                holds_alternative<int64_t>(result.assignmentValue) &&
                get<int64_t>(result.assignmentValue) == 22 &&
                result.hasWhere && result.columnName == "id" &&
                result.int64Value == 2,
                "UPDATE parsing failed"
            );
        }

        cout << "All parser tests passed.\n";
    }
    catch (const exception& error) {
        cerr << "Parser test failed: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
