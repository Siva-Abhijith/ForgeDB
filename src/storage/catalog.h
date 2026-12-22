
#pragma once

#include <bits/stdc++.h>
#include <cerrno>
#include <fcntl.h>
#include <system_error>
#include <functional>
#include <sys/stat.h>
#include <unistd.h>
#include "schema.h"

using namespace std;

// Marks an index metadata page that has not been assigned yet.
static constexpr uint32_t NO_INDEX_METADATA_PAGE = UINT32_MAX;

// Indicates that the catalog replacement is visible, but its directory
// entry could not be confirmed durable with fsync().
class CatalogDurabilityUncertain : public runtime_error {
public:
    explicit CatalogDurabilityUncertain(const string& message)
        : runtime_error(message) {}
};

// Stores the persistent information owned by one table.
struct TableInfo {
    string name;
    vector<uint32_t> pageIds;

    // Schema describing the table's columns.
    TableSchema schema;

    // Page containing persistent B+ tree metadata.
    uint32_t indexMetadataPageId = NO_INDEX_METADATA_PAGE;
};

class Catalog {
private:
    string filename;

    // All registered tables, indexed by table name.
    unordered_map<string, TableInfo> tables;
    function<int(int)> syncDirectory;

    static constexpr const char* CATALOG_MAGIC = "FORGEDB_CATALOG";
    static constexpr uint32_t CATALOG_VERSION = 2;

    // Validates table and column-style identifiers.
    bool isValidIdentifier(const string& name) const {
        if (name.empty()) {
            return false;
        }

        if (!isalpha(static_cast<unsigned char>(name[0])) &&
            name[0] != '_') {
            return false;
        }

        for (char ch : name) {
            if (!isalnum(static_cast<unsigned char>(ch)) &&
                ch != '_') {
                return false;
            }
        }

        return true;
    }

    // Converts a column type into its persistent numeric value.
    uint32_t columnTypeToNumber(ColumnType type) const {
        return static_cast<uint32_t>(type);
    }

    // Converts a persistent numeric value into a column type.
    ColumnType numberToColumnType(uint32_t value) const {
        if (value == static_cast<uint32_t>(ColumnType::INT64)) {
            return ColumnType::INT64;
        }

        if (value == static_cast<uint32_t>(ColumnType::TEXT)) {
            return ColumnType::TEXT;
        }

        throw runtime_error("Unknown column type in catalog");
    }

    // Checks that a page is not already owned by another table.
    bool pageIsOwned(uint32_t pageId) const {
        for (const auto& entry : tables) {
            const TableInfo& info = entry.second;

            for (uint32_t existingId : info.pageIds) {
                if (existingId == pageId) {
                    return true;
                }
            }

            if (info.indexMetadataPageId == pageId) {
                return true;
            }
        }

        return false;
    }

    // Validates a complete table definition.
    bool validateTableInfo(
        const TableInfo& info,
        string& error
    ) const {
        if (!isValidIdentifier(info.name)) {
            error = "Invalid table name: " + info.name;
            return false;
        }

        if (info.pageIds.empty()) {
            error = "A table must own at least one data page";
            return false;
        }

        set<uint32_t> localPageIds;

        for (uint32_t pageId : info.pageIds) {
            if (pageId == NO_INDEX_METADATA_PAGE) {
                error = "Invalid data page ID";
                return false;
            }

            if (!localPageIds.insert(pageId).second) {
                error = "Duplicate data page ID";
                return false;
            }
        }

        if (info.indexMetadataPageId != NO_INDEX_METADATA_PAGE) {
            if (!localPageIds.insert(info.indexMetadataPageId).second) {
                error = "Index metadata page conflicts with a data page";
                return false;
            }
        }

        // Empty schemas are allowed for legacy tables.
        if (!info.schema.columns.empty()) {
            if (!info.schema.isValid(error)) {
                return false;
            }
        }

        error.clear();
        return true;
    }

    // Writes all bytes, handling interruptions and partial POSIX writes.
    static void writeFully(int descriptor, const string& contents) {
        size_t written = 0;

        while (written < contents.size()) {
            ssize_t result = write(
                descriptor,
                contents.data() + written,
                contents.size() - written
            );

            if (result < 0) {
                if (errno == EINTR) {
                    continue;
                }

                throw system_error(
                    errno,
                    generic_category(),
                    "Could not write catalog temporary file"
                );
            }

            if (result == 0) {
                throw runtime_error("Catalog write made no progress");
            }

            written += static_cast<size_t>(result);
        }
    }

    // Saves the catalog using a durable atomic replacement.
    // Page WAL commits must be durable before callers publish page IDs here.
    void save() const {
        ostringstream output;
        output << CATALOG_MAGIC << ' ' << CATALOG_VERSION << '\n';
        output << tables.size() << '\n';

        for (const auto& entry : tables) {
            const TableInfo& info = entry.second;

            output << quoted(info.name) << ' '
                   << info.pageIds.size() << ' '
                   << info.schema.columns.size() << ' '
                   << info.indexMetadataPageId << '\n';

            for (uint32_t pageId : info.pageIds) {
                output << pageId << ' ';
            }
            output << '\n';

            for (const ColumnDefinition& column : info.schema.columns) {
                output << quoted(column.name) << ' '
                       << columnTypeToNumber(column.type) << ' '
                       << (column.isPrimaryKey ? 1 : 0) << '\n';
            }
        }

        if (!output) {
            throw runtime_error("Could not serialize catalog");
        }

        const string temporaryFile = filename + ".tmp";
        int descriptor = open(
            temporaryFile.c_str(),
            O_WRONLY | O_CREAT | O_TRUNC,
            0644
        );

        if (descriptor < 0) {
            throw system_error(
                errno,
                generic_category(),
                "Could not open catalog temporary file"
            );
        }

        bool closed = false;
        try {
            const string contents = output.str();
            writeFully(descriptor, contents);

            if (fsync(descriptor) < 0) {
                throw system_error(
                    errno,
                    generic_category(),
                    "Could not sync catalog temporary file"
                );
            }

            if (close(descriptor) < 0) {
                descriptor = -1;
                throw system_error(
                    errno,
                    generic_category(),
                    "Could not close catalog temporary file"
                );
            }
            closed = true;
            descriptor = -1;

            // Open the directory before rename so failures to open it cannot
            // happen after the new catalog has become visible.
            const size_t separator = filename.find_last_of('/');
            const string directory =
                separator == string::npos ? "." :
                (separator == 0 ? "/" : filename.substr(0, separator));
            int directoryDescriptor = open(
                directory.c_str(),
                O_RDONLY | O_DIRECTORY
            );

            if (directoryDescriptor < 0) {
                throw system_error(
                    errno,
                    generic_category(),
                    "Could not open catalog directory for syncing"
                );
            }

            if (rename(temporaryFile.c_str(), filename.c_str()) < 0) {
                int renameError = errno;
                close(directoryDescriptor);
                throw system_error(
                    renameError,
                    generic_category(),
                    "Could not atomically replace catalog file"
                );
            }

            // From this point onward, the new catalog is visible. If syncing
            // the directory fails, callers must keep the matching in-memory
            // state rather than rolling it back to the previous catalog.
            int syncResult = syncDirectory(directoryDescriptor);
            int syncError = errno;
            int closeResult = close(directoryDescriptor);
            int closeError = errno;

            if (syncResult < 0) {
                throw CatalogDurabilityUncertain(
                    system_error(
                        syncError,
                        generic_category(),
                        "Catalog was replaced, but its directory could not be synced"
                    ).what()
                );
            }

            if (closeResult < 0) {
                throw CatalogDurabilityUncertain(
                    system_error(
                        closeError,
                        generic_category(),
                        "Catalog was replaced, but its directory descriptor could not be closed cleanly"
                    ).what()
                );
            }
        }
        catch (...) {
            if (descriptor >= 0 && !closed) {
                close(descriptor);
            }
            unlink(temporaryFile.c_str());
            throw;
        }
    }

    // Loads the original catalog format.
    void loadLegacy(size_t tableCount, ifstream& file) {
        for (size_t i = 0; i < tableCount; i++) {
            TableInfo info;
            size_t pageCount = 0;

            if (!(file >> info.name >> pageCount)) {
                throw runtime_error("Corrupted legacy catalog entry");
            }

            if (!isValidIdentifier(info.name) || pageCount == 0) {
                throw runtime_error("Invalid legacy table metadata");
            }

            set<uint32_t> localPageIds;

            for (size_t j = 0; j < pageCount; j++) {
                uint32_t pageId;

                if (!(file >> pageId)) {
                    throw runtime_error("Invalid legacy page ID");
                }

                if (!localPageIds.insert(pageId).second) {
                    throw runtime_error("Duplicate legacy page ID");
                }

                info.pageIds.push_back(pageId);
            }

            if (tables.count(info.name)) {
                throw runtime_error("Duplicate table name");
            }

            tables.emplace(info.name, move(info));
        }
    }

    // Loads the version 2 catalog format.
    void loadVersion2(ifstream& file) {
        size_t tableCount = 0;

        if (!(file >> tableCount)) {
            throw runtime_error("Invalid catalog table count");
        }

        for (size_t i = 0; i < tableCount; i++) {
            TableInfo info;
            size_t pageCount = 0;
            size_t columnCount = 0;

            if (!(file >> quoted(info.name)
                      >> pageCount
                      >> columnCount
                      >> info.indexMetadataPageId)) {
                throw runtime_error("Corrupted catalog table entry");
            }

            if (pageCount == 0) {
                throw runtime_error("Table has no data pages");
            }

            for (size_t j = 0; j < pageCount; j++) {
                uint32_t pageId;

                if (!(file >> pageId)) {
                    throw runtime_error("Invalid catalog data page ID");
                }

                info.pageIds.push_back(pageId);
            }

            for (size_t j = 0; j < columnCount; j++) {
                ColumnDefinition column;
                uint32_t typeNumber = 0;
                uint32_t primaryKeyFlag = 0;

                if (!(file >> quoted(column.name)
                          >> typeNumber
                          >> primaryKeyFlag)) {
                    throw runtime_error("Corrupted column definition");
                }

                if (primaryKeyFlag > 1) {
                    throw runtime_error("Invalid primary-key flag");
                }

                column.type = numberToColumnType(typeNumber);
                column.isPrimaryKey = (primaryKeyFlag == 1);

                info.schema.columns.push_back(move(column));
            }

            string error;

            if (!validateTableInfo(info, error)) {
                throw runtime_error("Invalid table schema: " + error);
            }

            if (tables.count(info.name)) {
                throw runtime_error("Duplicate table name");
            }

            tables.emplace(info.name, move(info));
        }
    }

    // Ensures that no data or metadata page is shared by tables.
    void validateGlobalPageOwnership() const {
        set<uint32_t> allPageIds;

        for (const auto& entry : tables) {
            const TableInfo& info = entry.second;

            for (uint32_t pageId : info.pageIds) {
                if (!allPageIds.insert(pageId).second) {
                    throw runtime_error("Page shared by multiple tables");
                }
            }

            if (info.indexMetadataPageId != NO_INDEX_METADATA_PAGE) {
                if (!allPageIds.insert(info.indexMetadataPageId).second) {
                    throw runtime_error("Index metadata page is already owned");
                }
            }
        }
    }

public:
    explicit Catalog(const string& catalogFile = "catalog.fdb")
        : Catalog(catalogFile, [](int descriptor) {
              return fsync(descriptor);
          }) {}

    // The injectable directory sync operation makes post-rename durability
    // failures testable without relying on a particular filesystem failure.
    Catalog(
        const string& catalogFile,
        function<int(int)> directorySyncOperation
    )
        : filename(catalogFile),
          syncDirectory(move(directorySyncOperation)) {

        if (!syncDirectory) {
            throw invalid_argument("Catalog directory sync operation is empty");
        }

        ifstream file(filename);

        if (!file.is_open()) {
            return;
        }

        string firstToken;

        if (!(file >> firstToken)) {
            throw runtime_error("Invalid catalog header");
        }

        if (firstToken == CATALOG_MAGIC) {
            uint32_t version = 0;

            if (!(file >> version) || version != CATALOG_VERSION) {
                throw runtime_error("Unsupported catalog version");
            }

            loadVersion2(file);
        }
        else {
            // The old format started with a numeric table count.
            size_t tableCount = 0;

            try {
                size_t parsedLength = 0;
                unsigned long long parsedCount =
                    stoull(firstToken, &parsedLength);

                if (parsedLength != firstToken.size() ||
                    parsedCount > numeric_limits<size_t>::max()) {
                    throw runtime_error("Invalid legacy catalog header");
                }

                tableCount = static_cast<size_t>(parsedCount);
            }
            catch (const exception&) {
                throw runtime_error("Invalid catalog header");
            }

            loadLegacy(tableCount, file);
        }

        validateGlobalPageOwnership();

        string extraData;

        if (file >> extraData) {
            throw runtime_error("Unexpected data in catalog");
        }
    }

    // Creates a table using the legacy empty-schema interface.
    bool createTable(const string& name, uint32_t firstPageId) {
        TableInfo info;
        info.name = name;
        info.pageIds.push_back(firstPageId);

        return createTable(info);
    }

    // Creates a table with a complete schema.
    bool createTable(const TableInfo& info) {
        if (tables.count(info.name)) {
            return false;
        }

        string error;

        if (!validateTableInfo(info, error)) {
            throw runtime_error("Invalid table definition: " + error);
        }

        // Reject any page already owned by another table.
        for (uint32_t pageId : info.pageIds) {
            if (pageIsOwned(pageId)) {
                throw runtime_error("Disk page is already allocated");
            }
        }

        if (info.indexMetadataPageId != NO_INDEX_METADATA_PAGE &&
            pageIsOwned(info.indexMetadataPageId)) {
            throw runtime_error("Index metadata page is already allocated");
        }

        tables.emplace(info.name, info);

        try {
            save();
        }
        catch (const CatalogDurabilityUncertain&) {
            throw;
        }
        catch (...) {
            tables.erase(info.name);
            throw;
        }

        return true;
    }

    // Adds a data page to an existing table.
    bool addPage(const string& name, uint32_t pageId) {
        auto it = tables.find(name);

        if (it == tables.end()) {
            return false;
        }

        if (pageId == NO_INDEX_METADATA_PAGE) {
            throw runtime_error("Invalid data page ID");
        }

        if (pageIsOwned(pageId)) {
            throw runtime_error("Disk page is already allocated");
        }

        it->second.pageIds.push_back(pageId);

        try {
            save();
        }
        catch (const CatalogDurabilityUncertain&) {
            throw;
        }
        catch (...) {
            it->second.pageIds.pop_back();
            throw;
        }

        return true;
    }

    // Updates a table's schema.
    bool updateSchema(
        const string& name,
        const TableSchema& schema
    ) {
        auto it = tables.find(name);

        if (it == tables.end()) {
            return false;
        }

        string error;

        if (!schema.isValid(error)) {
            throw runtime_error("Invalid table schema: " + error);
        }

        TableSchema previousSchema = it->second.schema;
        it->second.schema = schema;

        try {
            save();
        }
        catch (const CatalogDurabilityUncertain&) {
            throw;
        }
        catch (...) {
            it->second.schema = move(previousSchema);
            throw;
        }

        return true;
    }

    // Stores the metadata page ID for a table's primary-key index.
    bool setIndexMetadataPage(
        const string& name,
        uint32_t metadataPageId
    ) {
        auto it = tables.find(name);

        if (it == tables.end()) {
            return false;
        }

        if (metadataPageId == NO_INDEX_METADATA_PAGE ||
            pageIsOwned(metadataPageId)) {
            throw runtime_error("Invalid or already-owned index metadata page");
        }

        uint32_t previousPageId = it->second.indexMetadataPageId;
        it->second.indexMetadataPageId = metadataPageId;

        try {
            save();
        }
        catch (const CatalogDurabilityUncertain&) {
            throw;
        }
        catch (...) {
            it->second.indexMetadataPageId = previousPageId;
            throw;
        }

        return true;
    }

    // Retrieves the metadata of a table.
    bool getTable(const string& name, TableInfo& result) const {
        auto it = tables.find(name);

        if (it == tables.end()) {
            return false;
        }

        result = it->second;
        return true;
    }

    // Checks whether a table exists.
    bool tableExists(const string& name) const {
        return tables.count(name) != 0;
    }

    // Returns the number of registered tables.
    size_t getTableCount() const {
        return tables.size();
    }

    // Displays all registered tables and their page IDs.
    void listTables() const {
        for (const auto& entry : tables) {
            const TableInfo& info = entry.second;

            cout << entry.first << " | Pages: ";

            for (uint32_t pageId : info.pageIds) {
                cout << pageId << ' ';
            }

            cout << '\n';
        }

        cout << "Total tables: " << tables.size() << '\n';
    }
};
