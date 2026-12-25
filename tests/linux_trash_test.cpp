// RivaDisk - GPLv3 - see LICENSE
// FreeDesktop trash integration on Linux: real .trashinfo files, directory
// moves, collision names and symlink refusal.

#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

#include "platform/unix/linux/LinuxTrashService.hpp"

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++failures;
    }
}

std::string readFile(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(stream), {});
}

}  // namespace

int main() {
    using namespace rivadisk;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto fixture = std::filesystem::temp_directory_path() /
                         ("rivadisk-m4-trash-" + std::to_string(stamp));
    const auto source = fixture / "source";
    const auto trashRoot = fixture / "Trash";
    std::filesystem::create_directories(source / "nested");
    std::ofstream(source / "a.bin", std::ios::binary) << "0123456789";
    std::ofstream(source / "nested" / "b.bin", std::ios::binary) << "abc";

    linux::LinuxTrashService trash(trashRoot);
    check(trash.isAvailable(), "trash is available");
    std::string error;
    check(trash.moveToTrash(source / "a.bin", &error), "file moves to trash");
    check(!std::filesystem::exists(source / "a.bin"), "source file gone");
    check(std::filesystem::exists(trashRoot / "files" / "a.bin"), "trash copy exists");
    const std::string info = readFile(trashRoot / "info" / "a.bin.trashinfo");
    check(info.find("[Trash Info]") != std::string::npos, "trashinfo header");
    check(info.find("DeletionDate=") != std::string::npos, "trashinfo date");
    check(info.find("Path=") != std::string::npos, "trashinfo path");

    check(trash.moveToTrash(source / "nested", &error), "directory moves to trash");
    check(!std::filesystem::exists(source / "nested"), "source directory gone");
    check(std::filesystem::exists(trashRoot / "files" / "nested" / "b.bin"),
          "directory content in trash");

    std::filesystem::create_directories(fixture / "other");
    std::ofstream(fixture / "other" / "a.bin", std::ios::binary) << "second";
    check(trash.moveToTrash(fixture / "other" / "a.bin", &error), "second move");
    check(std::filesystem::exists(trashRoot / "files" / "a.bin.1"), "collision gets suffix");

    std::error_code ec;
    std::filesystem::create_symlink(fixture / "other", fixture / "link", ec);
    if (!ec) {
        check(!trash.moveToTrash(fixture / "link", &error), "symlink refused");
        check(std::filesystem::exists(fixture / "link"), "symlink source untouched");
        check(std::filesystem::exists(fixture / "other"), "symlink target untouched");
    }
    std::filesystem::remove_all(fixture, ec);
    if (failures != 0) {
        std::cerr << failures << " check(s) failed\n";
        return 1;
    }
    std::cout << "linux_trash: all checks passed\n";
    return 0;
}
