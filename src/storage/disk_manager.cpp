
#include <bits/stdc++.h>  // Provides file streams, exceptions, and standard utilities
#include "disk_manager.h"  // Provides the DiskManager class declaration

using namespace std;  // Lets us use standard library names directly

// Initializes the DiskManager with the database filename
DiskManager::DiskManager(const string& filename)
    : filename(filename) {  // Copies the supplied filename into the member variable
}

// Writes one complete page to the database file
void DiskManager::writePage(uint32_t pageId, const char* data) {
    // ios::in -> read mode
    // ios::out -> write mode
    // ios::binary -> binary mode  
    // Open the existing database file for reading and writing in binary mode
    fstream file(filename, ios::in | ios::out | ios::binary);

    // If the file does not exist or could not be opened, try creating it
    if (!file.is_open()) {
        file.open(filename, ios::out | ios::binary);  // Create the file

        file.close();  // Close it before reopening with read and write access

        file.open(filename, ios::in | ios::out | ios::binary);
    }

    // Stop if the database file still cannot be opened
    if (!file.is_open()) {
        throw runtime_error("Could not open database file");
    }

    // Calculate the byte position where this page begins
    streamoff offset = static_cast<streamoff>(pageId) * PAGE_SIZE;

    // Move the write position to the beginning of the requested page
    file.seekp(offset);

    // Stop if the file position could not be changed
    if (!file) {
        throw runtime_error("Could not seek to database page");
    }

    // Write exactly PAGE_SIZE bytes from the supplied memory buffer
    file.write(data, PAGE_SIZE);

    // Ask the stream to send buffered data to the operating system
    file.flush();

    // Detect write or flush failures
    if (!file) {
        throw runtime_error("Failed to write database page");
    }
}

// Reads one complete page from the database file
void DiskManager::readPage(uint32_t pageId, char* data) {

    // Open the database file for binary reading only
    ifstream file(filename, ios::in | ios::binary);

    // Stop if the database file cannot be opened
    if (!file.is_open()) {
        throw runtime_error("Could not open database file");
    }

    // Calculate the byte position where this page begins
    streamoff offset = static_cast<streamoff>(pageId) * PAGE_SIZE;

    // Move the read position to the beginning of the requested page
    file.seekg(offset);

    // Stop if the file position could not be changed
    if (!file) {
        throw runtime_error("Could not seek to database page");
    }

    // Read exactly PAGE_SIZE bytes into the supplied memory buffer
    file.read(data, PAGE_SIZE);

    // Check how many bytes were actually read
    if (file.gcount() != PAGE_SIZE) {
        throw runtime_error("Could not read complete database page");
    }
}

uint32_t DiskManager::getPageCount() const {
    // Open the database file in binary mode.
    ifstream file(filename, ios::binary | ios::ate);

    if (!file.is_open()) {
        return 0;
    }

    // Get the total database file size.
    streampos fileSize = file.tellg();

    if (fileSize < 0) {
        throw runtime_error("Could not determine database file size");
    }

    // Every complete page occupies exactly PAGE_SIZE bytes.
    uint64_t size = static_cast<uint64_t>(fileSize);

    if (size % PAGE_SIZE != 0) {
        throw runtime_error("Database file contains an incomplete page");
    }

    return static_cast<uint32_t>(size / PAGE_SIZE);
}