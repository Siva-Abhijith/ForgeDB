
#pragma once
#include <bits/stdc++.h>

#include "page.h"
#include "disk_manager.h"

using namespace std;

class Table
{
private:
    DiskManager &db;
    int nextId = 1;

    // Store all pages belonging to this table.
    vector<Page> pages;

    // Store the disk page ID corresponding to each page.
    vector<uint32_t> pageIds;

    // Save the next available record ID.
    void saveNextId(int id)
    {
        ofstream file("next_id.txt", ios::trunc);

        if (!file.is_open())
        {
            throw runtime_error("Could not save next ID");
        }

        file << id << '\n';
        file.flush();

        if (!file)
        {
            throw runtime_error("Failed to write next ID");
        }
    }

    // Load the saved record ID after restarting the program.
    bool loadNextId(int &id)
    {
        ifstream file("next_id.txt");

        if (!file.is_open())
        {
            return false;
        }

        int storedId;

        if (!(file >> storedId) || storedId < 1)
        {
            throw runtime_error("Invalid next_id.txt");
        }

        id = storedId;
        return true;
    }

    // Check whether an ID exists anywhere in the table.
    bool idExists(int id)
    {
        Record record;

        for (const Page &currentPage : pages)
        {
            for (uint32_t i = 0;
                 i < currentPage.header.recordCount;
                 i++)
            {

                if (currentPage.readRecord(i, record) &&
                    record.id == id)
                {
                    return true;
                }
            }
        }

        return false;
    }

public:
    // Load all existing pages belonging to this table.
    Table(DiskManager &database, uint32_t id = 1)
        : db(database)
    {

        uint32_t diskPageCount = db.getPageCount();

        pages.clear();
        pageIds.clear();

        // Read every existing page starting at the table's first page.
        for (uint32_t currentPageId = id;
             currentPageId < diskPageCount;
             currentPageId++)
        {

            PageBuffer buffer{};

            db.readPage(currentPageId, buffer.data());

            Page loadedPage;

            if (!deserializePage(buffer, loadedPage))
            {
                throw runtime_error("Invalid page data found on disk");
            }

            pages.push_back(loadedPage);
            pageIds.push_back(currentPageId);
        }

        // Create an empty first page if the table has no stored pages.
        if (pages.empty())
        {
            pages.push_back(Page());
            pageIds.push_back(id);
        }

        // Recover the next ID by scanning every record.
        Record record;

        for (const Page &currentPage : pages)
        {
            for (uint32_t i = 0;
                 i < currentPage.header.recordCount;
                 i++)
            {

                if (currentPage.readRecord(i, record) &&
                    record.id >= nextId)
                {

                    if (record.id < INT_MAX)
                    {
                        nextId = record.id + 1;
                    }
                    else
                    {
                        nextId = INT_MAX;
                    }
                }
            }
        }

        // Restore the saved ID counter.
        int storedNextId;

        if (loadNextId(storedNextId))
        {
            if (storedNextId > nextId)
            {
                nextId = storedNextId;
            }
        }
        else
        {
            saveNextId(nextId);
        }

        // Make sure the next ID is not already in use.
        while (nextId < INT_MAX && idExists(nextId))
        {
            nextId++;
        }
    }

    // Insert a record into the first page with available space.
    bool insertRecord(const string &name, int &assignedId)
    {

        // Prevent integer overflow.
        if (nextId == INT_MAX)
        {
            return false;
        }

        // Skip IDs that already exist.
        while (idExists(nextId))
        {
            if (nextId == INT_MAX - 1)
            {
                return false;
            }

            nextId++;
        }

        // Find a page with available space.
        size_t targetIndex = pages.size();

        for (size_t i = 0; i < pages.size(); i++)
        {
            if (pages[i].header.recordCount < MAX_RECORDS)
            {
                targetIndex = i;
                break;
            }
        }

        // Create a new page if all existing pages are full.
        bool creatingNewPage = (targetIndex == pages.size());

        Page updatedPage;
        uint32_t targetPageId;

        if (creatingNewPage)
        {
            updatedPage = Page();

            // Find the next available disk page ID.
            targetPageId = db.getPageCount();

            if (!pageIds.empty() &&
                targetPageId <= pageIds.back())
            {

                targetPageId = pageIds.back() + 1;
            }
        }
        else
        {
            updatedPage = pages[targetIndex];
            targetPageId = pageIds[targetIndex];
        }

        // Insert into a copy before modifying the stored page.
        int idToInsert = nextId;

        if (!updatedPage.insertRecord(idToInsert, name.c_str()))
        {
            return false;
        }

        // Save the next ID before writing the page.
        saveNextId(idToInsert + 1);
        nextId = idToInsert + 1;

        // Write the updated page to disk.
        PageBuffer buffer = serializePage(updatedPage);
        db.writePage(targetPageId, buffer.data());

        // Update memory only after the disk write succeeds.
        if (creatingNewPage)
        {
            pages.push_back(updatedPage);
            pageIds.push_back(targetPageId);
        }
        else
        {
            pages[targetIndex] = updatedPage;
        }

        assignedId = idToInsert;
        return true;
    }

    // Print all records from every page, sorted by ID.
    void printAll()
    {
        vector<Record> sortedRecords;
        Record record;

        // Collect records from every page.
        for (const Page &currentPage : pages)
        {
            for (uint32_t i = 0;
                 i < currentPage.header.recordCount;
                 i++)
            {

                if (currentPage.readRecord(i, record))
                {
                    sortedRecords.push_back(record);
                }
            }
        }

        // Sort records by their IDs.
        sort(
            sortedRecords.begin(),
            sortedRecords.end(),
            [](const Record &a, const Record &b)
            {
                return a.id < b.id;
            });

        // Display the records.
        for (const Record &item : sortedRecords)
        {
            cout << item.id << " - " << item.name << '\n';
        }

        cout << "Total records: "
             << sortedRecords.size() << '\n';
    }

    // Remove duplicate IDs across all pages.
    void removeDuplicateIds()
    {
        vector<Page> cleanedPages;
        set<int> seenIds;
        Record record;

        // Start with one empty page.
        cleanedPages.push_back(Page());

        // Visit every record in every original page.
        for (const Page &currentPage : pages)
        {
            for (uint32_t i = 0;
                 i < currentPage.header.recordCount;
                 i++)
            {

                if (!currentPage.readRecord(i, record))
                {
                    continue;
                }

                // Skip IDs that have already been encountered.
                if (!seenIds.insert(record.id).second)
                {
                    continue;
                }

                // Allocate another page when the current one is full.
                if (cleanedPages.back().header.recordCount >= MAX_RECORDS)
                {
                    cleanedPages.push_back(Page());
                }

                cleanedPages.back().insertRecord(
                    record.id,
                    record.name);
            }
        }

        // Preserve the original number of pages and their IDs.
        while (cleanedPages.size() < pages.size())
        {
            cleanedPages.push_back(Page());
        }

        // Save every cleaned page to its original disk location.
        for (size_t i = 0; i < pages.size(); i++)
        {
            PageBuffer buffer = serializePage(cleanedPages[i]);
            db.writePage(pageIds[i], buffer.data());
        }

        // Replace the in-memory pages.
        pages = cleanedPages;

        cout << "Duplicate IDs removed.\n";
    }

    // Find a record by its ID.
    bool findRecord(int id, Record &result)
    {

        // Search every page.
        for (const Page &currentPage : pages)
        {
            for (uint32_t i = 0;
                 i < currentPage.header.recordCount;
                 i++)
            {

                if (currentPage.readRecord(i, result) &&
                    result.id == id)
                {
                    return true;
                }
            }
        }

        return false;
    }

    // Delete a record by its ID.
    bool deleteRecord(int id)
    {

        // Search each page for the requested record.
        for (size_t pageIndex = 0;
             pageIndex < pages.size();
             pageIndex++)
        {

            Page updatedPage;
            Record record;
            bool found = false;

            // Copy all records except the one being deleted.
            for (uint32_t i = 0;
                 i < pages[pageIndex].header.recordCount;
                 i++)
            {

                if (!pages[pageIndex].readRecord(i, record))
                {
                    continue;
                }

                if (record.id == id)
                {
                    found = true;
                    continue;
                }

                updatedPage.insertRecord(
                    record.id,
                    record.name);
            }

            // Continue searching if this page did not contain the ID.
            if (!found)
            {
                continue;
            }

            // Save the modified page to its original disk location.
            PageBuffer buffer = serializePage(updatedPage);

            db.writePage(pageIds[pageIndex], buffer.data());

            // Update memory after the disk write succeeds.
            pages[pageIndex] = updatedPage;

            return true;
        }

        return false;
    }
};
