// Saving a file to disk and opening one. Writing asks the system, and not the
// standard library, which cannot wait for the disk (decision 0046).
#include "twintailor/core/File.h"

#ifdef _WIN32
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <format>
#include <fstream>
#include <system_error>
#include <thread>

namespace twintailor {

namespace {

enum class Written : uint8_t { All, NotOpened, NotAll };

// Writes `text` as the whole of `file` and returns once the disk has it. Without
// that wait a power cut, after the file has taken another's place, may leave it
// empty or half.
#ifdef _WIN32

Written writeToDisk(const std::filesystem::path& file, std::string_view text) {
    void* const opened = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (opened == INVALID_HANDLE_VALUE) return Written::NotOpened;
    bool all = true;
    while (all && !text.empty()) {
        const auto piece = static_cast<DWORD>(std::min<std::size_t>(text.size(), 1U << 30U));  // what one call can take
        DWORD taken = 0;
        all = WriteFile(opened, text.data(), piece, &taken, nullptr) != 0 && taken > 0;
        text.remove_prefix(taken);
    }
    all = all && FlushFileBuffers(opened) != 0;
    all = CloseHandle(opened) != 0 && all;
    return all ? Written::All : Written::NotAll;
}

// Puts the file `from` in the place of `to` in one step, which the disk has when it returns.
bool moveOver(const std::filesystem::path& from, const std::filesystem::path& to) {
    return MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

#else

Written writeToDisk(const std::filesystem::path& file, std::string_view text) {
    const int opened = ::open(file.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (opened < 0) return Written::NotOpened;
    bool all = true;
    while (all && !text.empty()) {
        const ssize_t taken = ::write(opened, text.data(), text.size());
        all = taken > 0;
        if (all) text.remove_prefix(static_cast<std::size_t>(taken));
    }
    all = all && ::fsync(opened) == 0;
    all = ::close(opened) == 0 && all;
    return all ? Written::All : Written::NotAll;
}

// Puts the file `from` in the place of `to` in one step, which the disk has when it returns.
bool moveOver(const std::filesystem::path& from, const std::filesystem::path& to) {
    std::error_code failed;
    std::filesystem::rename(from, to, failed);
    if (failed) return false;
    const std::filesystem::path folder = to.has_parent_path() ? to.parent_path() : std::filesystem::path(".");
    if (const int opened = ::open(folder.c_str(), O_RDONLY); opened >= 0) {
        ::fsync(opened);  // the folder holds the new name
        ::close(opened);
    }
    return true;
}

#endif

// As moveOver. On Windows that fails while another program holds `to`, which may
// be only for a moment, so it is tried again after growing waits, about half a
// second in all.
bool replaceFile(const std::filesystem::path& from, const std::filesystem::path& to) {
    using std::chrono::milliseconds;
    bool moved = moveOver(from, to);
    for (milliseconds wait{1}; !moved && wait <= milliseconds{256}; wait *= 2) {
        std::this_thread::sleep_for(wait);
        moved = moveOver(from, to);
    }
    return moved;
}

} // namespace

std::filesystem::path filePath(std::string_view utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }

std::string writeFile(const std::string& path, std::string_view text) {
    const std::filesystem::path target = filePath(path);
    std::filesystem::path beside = target;
    beside += ".saving";
    std::error_code ignored;
    const Written written = writeToDisk(beside, text);
    if (written == Written::NotOpened) return std::format("could not open \"{}\" for writing", path);
    if (written == Written::NotAll) {
        std::filesystem::remove(beside, ignored);
        return std::format("could not write \"{}\"", path);
    }
    if (!replaceFile(beside, target)) {
        std::filesystem::remove(beside, ignored);
        return std::format("could not replace \"{}\": it may be read-only or open in another program", path);
    }
    return {};
}

std::string save(const Document& doc, const std::string& path, const SceneState& state) { return writeFile(path, toText(doc, state)); }

std::variant<SavedScene, FileError> open(const std::string& path) {
    // All of it at once, into a string of its size: running out of memory is then
    // thrown, where a stream that grows would stop short without a word.
    std::ifstream file(filePath(path), std::ios::binary | std::ios::ate);
    const std::streamoff size = file ? static_cast<std::streamoff>(file.tellg()) : -1;
    if (size < 0) return FileError{0, std::format("could not open \"{}\"", path)};
    std::string text(static_cast<std::size_t>(size), '\0');
    file.seekg(0);
    if (!file.read(text.data(), size)) return FileError{0, std::format("could not read \"{}\"", path)};
    return fromText(text);
}

} // namespace twintailor
