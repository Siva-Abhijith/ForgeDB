
#include <bits/stdc++.h>
#include "index/b_plus_tree.h"

using namespace std;

// Checks whether a test condition succeeds.
void check(bool condition, const string& message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

int main() {
    try {
        BPlusTree<int, string, 4> tree;

        // Insert enough keys to force leaf and internal node splits.
        for (int i = 1; i <= 100; i++) {
            check(
                tree.insert(i, "Value_" + to_string(i)),
                "Insertion failed"
            );
        }

        // Search for every inserted key.
        for (int i = 1; i <= 100; i++) {
            string result;

            check(tree.search(i, result),
                  "Could not find inserted key");

            check(result == "Value_" + to_string(i),
                  "Incorrect value returned");
        }

        // Search for a key that does not exist.
        string result;

        check(!tree.search(500, result),
              "Nonexistent key was found");

        // Duplicate keys must be rejected.
        check(!tree.insert(50, "Duplicate"),
              "Duplicate key was accepted");

        cout << "[PASS] B+ tree insertion and splitting\n";
        cout << "[PASS] B+ tree search\n";
        cout << "[PASS] Duplicate key rejection\n";

        cout << "\nSorted keys:\n";
        tree.printAll();

        cout << "\nAll B+ tree tests passed.\n";

        return 0;
    }
    catch (const exception& error) {
        cerr << "[FAIL] " << error.what() << '\n';
        return 1;
    }
}
