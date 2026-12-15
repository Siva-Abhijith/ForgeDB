
#include <bits/stdc++.h>
#include "index/index_page.h"

using namespace std;

// Checks whether a test condition succeeds.
void check(bool condition, const string& message) {
    if (!condition) {
        throw runtime_error(message);
    }
}

int main() {
    try {
        // Confirm that the index page fits inside one disk page.
        check(sizeof(IndexPage) <= PAGE_SIZE,
              "IndexPage exceeds PAGE_SIZE");

        // Test leaf page serialization.
        IndexPage leaf;

        leaf.header.pageId = 10;
        leaf.header.parentPageId = 20;
        leaf.header.keyCount = 3;
        leaf.header.nextLeafPageId = 11;
        leaf.header.type = IndexPageType::LEAF;

        leaf.leafEntries[0] = {10, 100};
        leaf.leafEntries[1] = {20, 200};
        leaf.leafEntries[2] = {30, 300};

        PageBuffer leafBuffer = serializeIndexPage(leaf);

        IndexPage loadedLeaf;

        check(deserializeIndexPage(leafBuffer, loadedLeaf),
              "Could not deserialize leaf page");

        check(loadedLeaf.header.pageId == 10,
              "Incorrect leaf page ID");

        check(loadedLeaf.header.keyCount == 3,
              "Incorrect leaf key count");

        check(loadedLeaf.header.nextLeafPageId == 11,
              "Incorrect next leaf page ID");

        check(loadedLeaf.leafEntries[1].key == 20,
              "Incorrect leaf key");

        check(loadedLeaf.leafEntries[1].recordId == 200,
              "Incorrect leaf record ID");

        cout << "[PASS] Leaf page serialization\n";

        // Test internal page serialization.
        IndexPage internal;

        internal.header.pageId = 20;
        internal.header.parentPageId = INVALID_PAGE_ID;
        internal.header.keyCount = 2;
        internal.header.type = IndexPageType::INTERNAL;

        internal.internalEntries[0] = {20, 0};
        internal.internalEntries[1] = {40, 0};

        internal.childPageIds[0] = 21;
        internal.childPageIds[1] = 22;
        internal.childPageIds[2] = 23;

        PageBuffer internalBuffer = serializeIndexPage(internal);

        IndexPage loadedInternal;

        check(deserializeIndexPage(internalBuffer, loadedInternal),
              "Could not deserialize internal page");

        check(loadedInternal.header.pageId == 20,
              "Incorrect internal page ID");

        check(loadedInternal.header.keyCount == 2,
              "Incorrect internal key count");

        check(loadedInternal.internalEntries[1].key == 40,
              "Incorrect internal separator");

        check(loadedInternal.childPageIds[2] == 23,
              "Incorrect internal child page ID");

        cout << "[PASS] Internal page serialization\n";

        // Test rejection of invalid page metadata.
        PageBuffer invalidBuffer{};

        IndexPageHeader invalidHeader;
        invalidHeader.keyCount = 101;
        invalidHeader.type = IndexPageType::LEAF;

        memcpy(
            invalidBuffer.data(),
            &invalidHeader,
            sizeof(IndexPageHeader)
        );

        IndexPage invalidPage;

        check(!deserializeIndexPage(invalidBuffer, invalidPage),
              "Invalid key count was accepted");

        cout << "[PASS] Invalid page rejection\n";

        cout << "\nAll index page tests passed.\n";

        return 0;
    }
    catch (const exception& error) {
        cerr << "\n[FAIL] " << error.what() << '\n';
        return 1;
    }
}
