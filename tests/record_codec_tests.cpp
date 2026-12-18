
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

#include "storage/record_codec.h"

using namespace std;

// Stops the test when a condition fails.
void check(bool condition, const string& message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

int main() {
    try {
        // Define a schema similar to the future Sentinel cache table.
        TableSchema schema;

        schema.columns = {
            {"k", ColumnType::INT64, true},
            {"query", ColumnType::TEXT, false},
            {"answer", ColumnType::TEXT, false},
            {"expires_at", ColumnType::INT64, false}
        };

        // Include large integers and variable-length text.
        Row original = {
            int64_t(8123456789LL),
            string("what is x"),
            string("x is a variable"),
            int64_t(1765900000LL)
        };

        vector<uint8_t> bytes;
        string error;

        check(
            encodeRecord(schema, original, bytes, error),
            "Record encoding failed: " + error
        );

        Row decoded;

        check(
            decodeRecord(schema, bytes, decoded, error),
            "Record decoding failed: " + error
        );

        check(decoded == original, "Decoded row differs from original");

        cout << "[PASS] Typed record round trip\n";

        // Test the full INT64 range.
        Row extremeValues = {
            numeric_limits<int64_t>::min(),
            string("minimum"),
            string("maximum"),
            numeric_limits<int64_t>::max()
        };

        check(
            encodeRecord(schema, extremeValues, bytes, error),
            "Extreme integer encoding failed: " + error
        );

        check(
            decodeRecord(schema, bytes, decoded, error),
            "Extreme integer decoding failed: " + error
        );

        check(decoded == extremeValues, "INT64 boundary values changed");

        cout << "[PASS] INT64 minimum and maximum\n";

        // Empty TEXT values must be valid.
        Row emptyText = {
            int64_t(1),
            string(""),
            string(""),
            int64_t(0)
        };

        check(
            encodeRecord(schema, emptyText, bytes, error),
            "Empty TEXT encoding failed: " + error
        );

        check(
            decodeRecord(schema, bytes, decoded, error),
            "Empty TEXT decoding failed: " + error
        );

        check(decoded == emptyText, "Empty TEXT values changed");

        cout << "[PASS] Empty TEXT values\n";

        // Reject a TEXT value where the schema requires INT64.
        Row wrongType = {
            string("not a number"),
            string("query"),
            string("answer"),
            int64_t(0)
        };

        check(
            !encodeRecord(schema, wrongType, bytes, error),
            "Incorrect value type was accepted"
        );

        cout << "[PASS] Incorrect value type rejected\n";

        // Reject truncated record data.
        check(
            encodeRecord(schema, original, bytes, error),
            "Encoding failed before truncation test"
        );

        bytes.pop_back();

        check(
            !decodeRecord(schema, bytes, decoded, error),
            "Truncated record was accepted"
        );

        cout << "[PASS] Truncated record rejected\n";

        cout << "\nAll record codec tests passed.\n";
        return 0;
    }
    catch (const exception& error) {
        cerr << "\n[FAIL] " << error.what() << '\n';
        return 1;
    }
}
