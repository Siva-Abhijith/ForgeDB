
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
        const int TOTAL_KEYS = 10000;

        BPlusTree<int, string, 4> tree;

        // Generate keys from 1 to 10,000.
        vector<int> keys(TOTAL_KEYS);

        iota(keys.begin(), keys.end(), 1);

        // Shuffle keys using a fixed seed for reproducible tests.
        mt19937 generator(42);
        shuffle(keys.begin(), keys.end(), generator);

        // Insert keys in random order.
        for (int key : keys) {
            check(
                tree.insert(key, "Value_" + to_string(key)),
                "Random insertion failed"
            );
        }

        cout << "[PASS] 10,000 random insertions\n";

        // Verify that every key can be found.
        for (int key = 1; key <= TOTAL_KEYS; key++) {
            string result;

            check(tree.search(key, result),
                  "Could not find inserted key");

            check(result == "Value_" + to_string(key),
                  "Incorrect value returned");
        }

        cout << "[PASS] Searching all 10,000 keys\n";

        // Verify that nonexistent keys are rejected.
        string result;

        check(!tree.search(0, result),
              "Found nonexistent key 0");

        check(!tree.search(10001, result),
              "Found nonexistent key 10001");

        cout << "[PASS] Missing-key searches\n";

        // Verify that duplicate keys are rejected.
        check(!tree.insert(5000, "Duplicate"),
              "Duplicate key was accepted");

        check(!tree.insert(1, "Duplicate"),
              "Duplicate first key was accepted");

        check(!tree.insert(10000, "Duplicate"),
              "Duplicate last key was accepted");

        cout << "[PASS] Duplicate key rejection\n";

        // Verify sorted traversal through linked leaf nodes.
        ostringstream capturedOutput;
        streambuf* originalOutput = cout.rdbuf();

        cout.rdbuf(capturedOutput.rdbuf());
        tree.printAll();
        cout.rdbuf(originalOutput);

        istringstream output(capturedOutput.str());

        int previousKey = 0;
        int currentKey;
        int printedCount = 0;

        while (output >> currentKey) {
            check(currentKey > previousKey,
                  "Leaf traversal is not sorted");

            previousKey = currentKey;
            printedCount++;
        }

        check(printedCount == TOTAL_KEYS,
              "Incorrect number of keys in leaf traversal");

        check(previousKey == TOTAL_KEYS,
              "Incorrect final key in leaf traversal");

        cout << "[PASS] Sorted linked-leaf traversal\n";

        cout << "\nAll B+ tree stress tests passed.\n";

        return 0;
    }
    catch (const exception& error) {
        cerr << "\n[FAIL] " << error.what() << '\n';
        return 1;
    }
}
