
#pragma once

#include <bits/stdc++.h>
#include "lexer.h"

using namespace std;

// Defines the SQL commands supported by ForgeDB.
enum class StatementType {
    CREATE_TABLE,
    INSERT,
    SELECT,
    DELETE,
    UPDATE
};

// Data type declared in a CREATE TABLE statement.
enum class ParsedColumnType {
    INT64,
    TEXT
};

// One column from a CREATE TABLE statement.
struct ParsedColumn {
    string name;
    ParsedColumnType type;
    bool isPrimaryKey = false;
};

// A value supplied in an INSERT statement.
using SqlLiteral = variant<int64_t, string>;

// Stores the information extracted from a SQL statement.
struct Statement {
    StatementType type;

    string tableName;
    string columnName;
    string stringValue;

    // Legacy field retained for compatibility with the old executor.
    int numberValue = 0;

    // New 64-bit value used by indexed SQL operations.
    int64_t int64Value = 0;

    bool hasWhere = false;

    // Typed schema and row values.
    vector<ParsedColumn> columns;
    vector<SqlLiteral> values;

    bool hasTypedSchema = false;

    // Single-column UPDATE assignment.
    string assignmentColumnName;
    SqlLiteral assignmentValue = int64_t{0};
};

// Converts tokens into structured SQL statements.
class Parser {
private:
    vector<Token> tokens;
    size_t position = 0;

    // Returns the current token.
    const Token& current() const {
        return tokens[position];
    }

    // Checks whether the current token matches a type.
    bool match(TokenType type) const {
        return current().type == type;
    }

    // Consumes a token or reports a syntax error.
    Token consume(TokenType type, const string& errorMessage) {
        if (!match(type)) {
            throw runtime_error(errorMessage);
        }

        return tokens[position++];
    }

    // Reads a table or column name.
    string parseIdentifier(const string& errorMessage) {
        return consume(TokenType::IDENTIFIER, errorMessage).value;
    }

    // Reads a table name.
    string parseTableName() {
        return parseIdentifier("Expected table name");
    }

    // Converts a NUMBER token into a signed 64-bit integer.
    int64_t parseInt64() {
        string number = consume(
            TokenType::NUMBER,
            "Expected integer value"
        ).value;

        try {
            size_t parsedLength = 0;
            long long parsedNumber = stoll(number, &parsedLength);

            if (parsedLength != number.size()) {
                throw runtime_error("Invalid integer");
            }

            return static_cast<int64_t>(parsedNumber);
        }
        catch (const exception&) {
            throw runtime_error("Integer is outside the INT64 range");
        }
    }

    // Parses a column definition such as id INT64 PRIMARY KEY.
    ParsedColumn parseColumnDefinition() {
        ParsedColumn column;

        column.name = parseIdentifier("Expected column name");

        if (match(TokenType::INT64)) {
            consume(TokenType::INT64, "Expected INT64");
            column.type = ParsedColumnType::INT64;
        }
        else if (match(TokenType::TEXT)) {
            consume(TokenType::TEXT, "Expected TEXT");
            column.type = ParsedColumnType::TEXT;
        }
        else {
            throw runtime_error("Expected INT64 or TEXT column type");
        }

        // PRIMARY KEY is optional for ordinary columns.
        if (match(TokenType::PRIMARY)) {
            consume(TokenType::PRIMARY, "Expected PRIMARY");
            consume(TokenType::KEY, "Expected KEY after PRIMARY");
            column.isPrimaryKey = true;

            if (column.type != ParsedColumnType::INT64) {
                throw runtime_error("PRIMARY KEY must use INT64");
            }
        }

        return column;
    }

    // Parses CREATE TABLE.
    Statement parseCreate() {
        consume(TokenType::CREATE, "Expected CREATE");
        consume(TokenType::TABLE, "Expected TABLE");

        Statement statement;
        statement.type = StatementType::CREATE_TABLE;
        statement.tableName = parseTableName();

        // Preserve support for the original CREATE TABLE name syntax.
        if (!match(TokenType::LEFT_PAREN)) {
            return statement;
        }

        statement.hasTypedSchema = true;

        consume(TokenType::LEFT_PAREN, "Expected '(' after table name");

        // Read one or more column definitions.
        while (true) {
            statement.columns.push_back(parseColumnDefinition());

            if (!match(TokenType::COMMA)) {
                break;
            }

            consume(TokenType::COMMA, "Expected ','");
        }

        consume(TokenType::RIGHT_PAREN, "Expected ')' after columns");

        if (statement.columns.empty()) {
            throw runtime_error("A table must contain at least one column");
        }

        // Require exactly one primary key for this database version.
        size_t primaryKeyCount = 0;

        for (const auto& column : statement.columns) {
            if (column.isPrimaryKey) {
                primaryKeyCount++;
            }
        }

        if (primaryKeyCount != 1) {
            throw runtime_error(
                "A typed table must have exactly one PRIMARY KEY"
            );
        }

        return statement;
    }

    // Parses one INSERT value.
    SqlLiteral parseLiteral() {
        if (match(TokenType::STRING_LITERAL)) {
            return consume(
                TokenType::STRING_LITERAL,
                "Expected string value"
            ).value;
        }

        if (match(TokenType::NUMBER)) {
            return parseInt64();
        }

        throw runtime_error("Expected a string or integer value");
    }

    // Parses INSERT INTO.
    Statement parseInsert() {
        consume(TokenType::INSERT, "Expected INSERT");
        consume(TokenType::INTO, "Expected INTO");

        Statement statement;
        statement.type = StatementType::INSERT;
        statement.tableName = parseTableName();

        consume(TokenType::VALUES, "Expected VALUES");
        consume(TokenType::LEFT_PAREN, "Expected '(' after VALUES");

        // Parse a comma-separated list of values.
        while (true) {
            statement.values.push_back(parseLiteral());

            if (!match(TokenType::COMMA)) {
                break;
            }

            consume(TokenType::COMMA, "Expected ',' between values");
        }

        consume(TokenType::RIGHT_PAREN, "Expected ')' after values");

        // Populate legacy fields when the statement contains one value.
        if (statement.values.size() == 1) {
            if (holds_alternative<string>(statement.values[0])) {
                statement.stringValue =
                    get<string>(statement.values[0]);
            }
            else {
                statement.int64Value =
                    get<int64_t>(statement.values[0]);

                if (statement.int64Value >= INT_MIN &&
                    statement.int64Value <= INT_MAX) {
                    statement.numberValue =
                        static_cast<int>(statement.int64Value);
                }
            }
        }

        return statement;
    }

    // Parses a WHERE condition such as WHERE id = 8123456789.
    void parseWhere(Statement& statement) {
        if (!match(TokenType::WHERE)) {
            return;
        }

        consume(TokenType::WHERE, "Expected WHERE");

        statement.columnName = parseIdentifier(
            "Expected column name after WHERE"
        );

        consume(TokenType::EQUAL, "Expected '=' after column name");

        statement.int64Value = parseInt64();

        // Keep the old field populated when the value fits.
        if (statement.int64Value >= INT_MIN &&
            statement.int64Value <= INT_MAX) {
            statement.numberValue =
                static_cast<int>(statement.int64Value);
        }

        statement.hasWhere = true;
    }

    // Parses SELECT * FROM.
    Statement parseSelect() {
        consume(TokenType::SELECT, "Expected SELECT");
        consume(TokenType::STAR, "Expected '*'");

        consume(TokenType::FROM, "Expected FROM");

        Statement statement;
        statement.type = StatementType::SELECT;
        statement.tableName = parseTableName();

        parseWhere(statement);

        return statement;
    }

    // Parses UPDATE table SET column = value WHERE primary_key = value.
    Statement parseUpdate() {
        consume(TokenType::UPDATE, "Expected UPDATE");

        Statement statement;
        statement.type = StatementType::UPDATE;
        statement.tableName = parseTableName();

        consume(TokenType::SET, "Expected SET after table name");
        statement.assignmentColumnName = parseIdentifier(
            "Expected column name after SET"
        );
        consume(TokenType::EQUAL, "Expected '=' after assignment column");
        statement.assignmentValue = parseLiteral();

        parseWhere(statement);

        if (!statement.hasWhere) {
            throw runtime_error("UPDATE requires a WHERE primary-key condition");
        }

        return statement;
    }

    // Parses DELETE FROM.
    Statement parseDelete() {
        consume(TokenType::DELETE, "Expected DELETE");
        consume(TokenType::FROM, "Expected FROM");

        Statement statement;
        statement.type = StatementType::DELETE;
        statement.tableName = parseTableName();

        parseWhere(statement);

        return statement;
    }

public:
    // Receives tokens generated by the lexer.
    explicit Parser(const vector<Token>& inputTokens)
        : tokens(inputTokens) {}

    // Parses one SQL statement.
    Statement parse() {
        if (tokens.empty()) {
            throw runtime_error("No SQL tokens supplied");
        }

        Statement statement;

        if (match(TokenType::CREATE)) {
            statement = parseCreate();
        }
        else if (match(TokenType::INSERT)) {
            statement = parseInsert();
        }
        else if (match(TokenType::SELECT)) {
            statement = parseSelect();
        }
        else if (match(TokenType::DELETE)) {
            statement = parseDelete();
        }
        else if (match(TokenType::UPDATE)) {
            statement = parseUpdate();
        }
        else {
            throw runtime_error("Unsupported SQL statement");
        }

        // A semicolon is optional, but extra tokens are not allowed.
        if (match(TokenType::SEMICOLON)) {
            position++;
        }

        consume(
            TokenType::END_OF_INPUT,
            "Unexpected tokens after SQL statement"
        );

        return statement;
    }
};
