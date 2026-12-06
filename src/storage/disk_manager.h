
#pragma once  // Prevents this header from being included multiple times

#include <bits/stdc++.h>  // Provides standard C++ library features
#include "page.h"  // Provides PAGE_SIZE and page-related definitions

using namespace std;  // Lets us use string instead of std::string

class DiskManager {
public:
    // Return the number of complete pages currently stored on disk.
    uint32_t getPageCount() const;
    
    // Stores the database filename
    explicit DiskManager(const string& filename);

    // Allows safe use of DiskManager subclasses
    virtual ~DiskManager() = default;

    // Writes one page to disk
    virtual void writePage(uint32_t pageId, const char* data);

    // Reads one page from disk
    virtual void readPage(uint32_t pageId, char* data);

private:
    string filename;
};
