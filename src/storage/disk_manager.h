
#pragma once  // Prevents this header from being included multiple times

#include <bits/stdc++.h>  // Provides standard C++ library features
#include "page.h"  // Provides PAGE_SIZE and page-related definitions

using namespace std;  // Lets us use string instead of std::string

class DiskManager {
public:
    // Stores the database filename when creating a DiskManager object
    explicit DiskManager(const string& filename);

    // Writes exactly one page of PAGE_SIZE bytes to disk
    void writePage(uint32_t pageId, const char* data);

    // Reads exactly one page of PAGE_SIZE bytes from disk
    void readPage(uint32_t pageId, char* data);

private:
    string filename;  // Stores the path of the database file
};
