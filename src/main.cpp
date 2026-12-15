
#include <bits/stdc++.h>
#include "execution/executor.h"

using namespace std;

int main() {
    try {
        // Open the database and create its SQL executor.
        Database database("database_test.db", "catalog_test.fdb");
        Executor executor(database);

        cout << "================================\n";
        cout << "          ForgeDB SQL\n";
        cout << "================================\n";
        cout << "Enter SQL commands or type EXIT;\n";
        cout << "================================\n\n";

        string sql;

        while (true) {
            cout << "forgedb> ";

            // Read one SQL command from the terminal.
            if (!getline(cin, sql)) {
                break;
            }

            // Ignore empty input.
            if (sql.empty()) {
                continue;
            }

            // Exit the application.
            string command = sql;

            transform(
                command.begin(),
                command.end(),
                command.begin(),
                [](unsigned char c) {
                    return static_cast<char>(toupper(c));
                }
            );

            if (command == "EXIT" || command == "EXIT;") {
                cout << "Closing ForgeDB.\n";
                break;
            }

            try {
                // Convert SQL text into tokens.
                Lexer lexer(sql);
                vector<Token> tokens = lexer.tokenize();

                // Parse tokens into a Statement.
                Parser parser(tokens);
                Statement statement = parser.parse();

                // Execute the parsed statement.
                executor.execute(statement);
            }
            catch (const exception& error) {
                cout << "SQL Error: " << error.what() << '\n';
            }

            cout << '\n';
        }
    }
    catch (const exception& error) {
        cerr << "Database Error: " << error.what() << '\n';
        return 1;
    }

    return 0;
}
