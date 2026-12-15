
#include <bits/stdc++.h>
#include "sql/lexer.h"

using namespace std;

int main() {
    try {
        string sql = "SELECT * FROM users;";

        Lexer lexer(sql);
        vector<Token> tokens = lexer.tokenize();

        // Display the number of tokens generated.
        cout << "Tokens generated: " << tokens.size() << "\n\n";

        // Display readable token names instead of enum numbers.
        for (const Token& token : tokens) {
            cout << tokenTypeToString(token.type)
                 << " : " << token.value << '\n';
        }

        // Six tokens are expected, including END_OF_INPUT.
        if (tokens.size() != 6) {
            throw runtime_error("Incorrect token count");
        }

        cout << "\nLexer test passed.\n";
    }
    catch (const exception& error) {
        cerr << "Lexer test failed: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
