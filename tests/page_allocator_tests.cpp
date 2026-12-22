#include <cstdio>
#include <iostream>
#include <stdexcept>
#include <string>

#include "storage/disk_manager.h"
#include "storage/page_allocator.h"

namespace {
void check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}
}

int main() {
    const std::string path = "page_allocator_test.db";
    std::remove(path.c_str());

    try {
        uint32_t first = 0;
        uint32_t second = 0;
        uint32_t abandoned = 0;
        {
            DiskManager disk(path);
            PageAllocator allocator(disk);
            first = allocator.allocatePage();
            second = allocator.allocatePage();
            abandoned = allocator.allocatePage();
            check(second == first + 1, "Consecutive allocations reused a page ID");
            check(abandoned == second + 1, "Abandoned reservation was not append-only");
            check(disk.getPageCount() == 3, "Page reservations did not extend the database");

            PageBuffer page{};
            disk.readPage(abandoned, page.data());
            check(
                std::all_of(page.begin(), page.end(), [](char byte) { return byte == 0; }),
                "Newly reserved page was not zero-initialized");
        }

        {
            DiskManager disk(path);
            PageAllocator allocator(disk);
            const uint32_t afterRestart = allocator.allocatePage();
            check(afterRestart == abandoned + 1, "Page ID was reused after reopening the database");
            check(disk.getPageCount() == 4, "Restarted allocation did not extend the database");
        }

        std::remove(path.c_str());
        std::cout << "All page allocator tests passed.\n";
        return 0;
    }
    catch (const std::exception& error) {
        std::remove(path.c_str());
        std::cerr << "[FAIL] " << error.what() << '\n';
        return 1;
    }
}
