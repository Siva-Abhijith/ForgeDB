
#pragma once

#include <bits/stdc++.h>
#include "token.h"

using namespace std;

class Lexer {
private:
    string input;
    size_t position = 0;

    // Checks whether a character is valid inside an identifier.
    bool isIdentifierChar(char ch) const {
        return isalnum(static_cast<unsigned char>(ch)) || ch == '_';
    }

    // Skips spaces, tabs and newline characters.
    void skipWhitespace() {
        while (position < input.size() &&
               isspace(static_cast<unsigned char>(input[position]))) {
            position++;
        }
    }

    // Reads a word or SQL keyword.
    Token readWord() {
        size_t start = position;

        while (position < input.size() &&
               isIdentifierChar(input[position])) {
            position++;
        }

        string word = input.substr(start, position - start);
        string upperWord = word;

        // SQL keywords are case-insensitive.
        transform(
            upperWord.begin(),
            upperWord.end(),
            upperWord.begin(),
            [](unsigned char ch) {
                return static_cast<char>(toupper(ch));
            }
        );

        static const unordered_map<string, TokenType> keywords = {
            {"CREATE", TokenType::CREATE},
            {"TABLE", TokenType::TABLE},
            {"INSERT", TokenType::INSERT},
            {"INTO", TokenType::INTO},
            {"VALUES", TokenType::VALUES},
            {"SELECT", TokenType::SELECT},
            {"FROM", TokenType::FROM},
            {"WHERE", TokenType::WHERE},
            {"DELETE", TokenType::DELETE},
            {"UPDATE", TokenType::UPDATE},
            {"SET", TokenType::SET},
            {"INT64", TokenType::INT64},
            {"TEXT", TokenType::TEXT},
            {"PRIMARY", TokenType::PRIMARY},
            {"KEY", TokenType::KEY}
        };

        auto it = keywords.find(upperWord);

        if (it != keywords.end()) {
            return Token(it->second, word);
        }

        return Token(TokenType::IDENTIFIER, word);
    }

    // Reads a positive integer. The parser checks its 64-bit range.
    Token readNumber() {
        size_t start = position;

        while (position < input.size() &&
               isdigit(static_cast<unsigned char>(input[position]))) {
            position++;
        }

        return Token(
            TokenType::NUMBER,
            input.substr(start, position - start)
        );
    }

    // Reads a string enclosed in single quotes.
    Token readString() {
        position++;

        string value;

        while (position < input.size()) {
            char ch = input[position++];

            // Two consecutive quotes represent one quote inside a string.
            if (ch == '\'') {
                if (position < input.size() &&
                    input[position] == '\'') {
                    value += '\'';
                    position++;
                    continue;
                }

                return Token(TokenType::STRING_LITERAL, value);
            }

            value += ch;
        }

        throw runtime_error("Unterminated string literal");
    }

public:
    // Receives the SQL statement to tokenize.
    explicit Lexer(const string& sql)
        : input(sql) {}

    // Converts SQL input into a sequence of tokens.
    vector<Token> tokenize() {
        vector<Token> tokens;

        while (position < input.size()) {
            skipWhitespace();

            if (position >= input.size()) {
                break;
            }

            char ch = input[position];

            if (isalpha(static_cast<unsigned char>(ch)) || ch == '_') {
                tokens.push_back(readWord());
            }
            else if (isdigit(static_cast<unsigned char>(ch))) {
                tokens.push_back(readNumber());
            }
            else if (ch == '\'') {
                tokens.push_back(readString());
            }
            else {
                switch (ch) {
                case '*':
                    tokens.emplace_back(TokenType::STAR, "*");
                    break;

                case ',':
                    tokens.emplace_back(TokenType::COMMA, ",");
                    break;

                case '(':
                    tokens.emplace_back(TokenType::LEFT_PAREN, "(");
                    break;

                case ')':
                    tokens.emplace_back(TokenType::RIGHT_PAREN, ")");
                    break;

                case ';':
                    tokens.emplace_back(TokenType::SEMICOLON, ";");
                    break;

                case '=':
                    tokens.emplace_back(TokenType::EQUAL, "=");
                    break;

                default:
                    throw runtime_error(
                        string("Unexpected character: ") + ch
                    );
                }

                position++;
            }
        }

        // Marks the end of the SQL statement.
        tokens.emplace_back(TokenType::END_OF_INPUT, "");

        return tokens;
    }
};
