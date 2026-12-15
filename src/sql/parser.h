
#pragma once

#include <bits/stdc++.h>
#include "lexer.h"

using namespace std;

// Defines the SQL commands supported by ForgeDB.
enum class StatementType {
    CREATE_TABLE,
    INSERT,
    SELECT,
    DELETE
};

// Stores the information extracted from a SQL statement.
struct Statement {
    StatementType type;

    string tableName;
    string columnName;
    string stringValue;

    int numberValue = 0;
    bool hasWhere = false;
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

    // Reads a table name.
    string parseTableName() {
        return consume(
            TokenType::IDENTIFIER,
            "Expected table name"
        ).value;
    }

    // Parses CREATE TABLE.
    Statement parseCreate() {
        consume(TokenType::CREATE, "Expected CREATE");
        consume(TokenType::TABLE, "Expected TABLE");

        Statement statement;
        statement.type = StatementType::CREATE_TABLE;
        statement.tableName = parseTableName();

        return statement;
    }

    // Parses INSERT INTO.
    Statement parseInsert() {
        consume(TokenType::INSERT, "Expected INSERT");
        consume(TokenType::INTO, "Expected INTO");

        Statement statement;
        statement.type = StatementType::INSERT;
        statement.tableName = parseTableName();

        consume(TokenType::VALUES, "Expected VALUES");
        consume(TokenType::LEFT_PAREN, "Expected '('");

        // Accept a string or integer value.
        if (match(TokenType::STRING_LITERAL)) {
            statement.stringValue = consume(
                TokenType::STRING_LITERAL,
                "Expected string value"
            ).value;
        }
        else if (match(TokenType::NUMBER)) {
            string number = consume(
                TokenType::NUMBER,
                "Expected number"
            ).value;

            try {
                size_t parsedLength = 0;
                long long parsedNumber = stoll(number, &parsedLength);

                if (parsedLength != number.size() ||
                    parsedNumber > INT_MAX) {
                    throw runtime_error("Number is out of range");
                }

                statement.numberValue = static_cast<int>(parsedNumber);
            }
            catch (const exception&) {
                throw runtime_error("Invalid integer value");
            }
        }
        else {
            throw runtime_error("Expected a string or integer value");
        }

        consume(TokenType::RIGHT_PAREN, "Expected ')'");
        return statement;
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

    // Parses a simple WHERE condition such as WHERE id = 5.
    void parseWhere(Statement& statement) {
        if (!match(TokenType::WHERE)) {
            return;
        }

        consume(TokenType::WHERE, "Expected WHERE");

        statement.columnName = consume(
            TokenType::IDENTIFIER,
            "Expected column name after WHERE"
        ).value;

        consume(TokenType::EQUAL, "Expected '=' after column name");

        string number = consume(
            TokenType::NUMBER,
            "Expected integer after '='"
        ).value;

        try {
            size_t parsedLength = 0;
            long long parsedNumber = stoll(number, &parsedLength);

            if (parsedLength != number.size() ||
                parsedNumber > INT_MAX) {
                throw runtime_error("Number is out of range");
            }

            statement.numberValue = static_cast<int>(parsedNumber);
        }
        catch (const exception&) {
            throw runtime_error("Invalid integer in WHERE condition");
        }

        statement.hasWhere = true;
    }

public:
    // Receives tokens generated by the lexer.
    explicit Parser(const vector<Token>& inputTokens)
        : tokens(inputTokens) {}

    // Parses one SQL statement.
    Statement parse() {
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
