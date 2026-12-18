
#pragma once

#include <string>

using namespace std;

// Defines every token category understood by ForgeDB.
enum class TokenType {
    CREATE,
    TABLE,
    INSERT,
    INTO,
    VALUES,
    SELECT,
    FROM,
    WHERE,
    DELETE,
    UPDATE,
    SET,

    // Data types and constraints.
    INT64,
    TEXT,
    PRIMARY,
    KEY,

    IDENTIFIER,
    STRING_LITERAL,
    NUMBER,

    STAR,
    COMMA,
    LEFT_PAREN,
    RIGHT_PAREN,
    SEMICOLON,
    EQUAL,

    END_OF_INPUT
};

// Stores one token produced by the lexer.
struct Token {
    TokenType type;
    string value;

    Token(TokenType tokenType, const string& tokenValue)
        : type(tokenType), value(tokenValue) {}
};

// Converts token types into readable names.
inline string tokenTypeToString(TokenType type) {
    switch (type) {
        case TokenType::CREATE: return "CREATE";
        case TokenType::TABLE: return "TABLE";
        case TokenType::INSERT: return "INSERT";
        case TokenType::INTO: return "INTO";
        case TokenType::VALUES: return "VALUES";
        case TokenType::SELECT: return "SELECT";
        case TokenType::FROM: return "FROM";
        case TokenType::WHERE: return "WHERE";
        case TokenType::DELETE: return "DELETE";
        case TokenType::UPDATE: return "UPDATE";
        case TokenType::SET: return "SET";
        case TokenType::INT64: return "INT64";
        case TokenType::TEXT: return "TEXT";
        case TokenType::PRIMARY: return "PRIMARY";
        case TokenType::KEY: return "KEY";
        case TokenType::IDENTIFIER: return "IDENTIFIER";
        case TokenType::STRING_LITERAL: return "STRING_LITERAL";
        case TokenType::NUMBER: return "NUMBER";
        case TokenType::STAR: return "STAR";
        case TokenType::COMMA: return "COMMA";
        case TokenType::LEFT_PAREN: return "LEFT_PAREN";
        case TokenType::RIGHT_PAREN: return "RIGHT_PAREN";
        case TokenType::SEMICOLON: return "SEMICOLON";
        case TokenType::EQUAL: return "EQUAL";
        case TokenType::END_OF_INPUT: return "END_OF_INPUT";
    }

    return "UNKNOWN";
}
