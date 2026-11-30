// Saving a file to disk and opening one.
#include "twintailor/core/File.h"

#include <chrono>
#include <format>
#include <fstream>
#include <system_error>
#include <thread>

namespace twintailor {

namespace {

// Puts the file `from` in the place of `to` in one step. On Windows that fails
// while another program holds `to`, which may be only for a moment, so it is
// tried again after growing waits, about half a second in all.
std::error_code replaceFile(const std::filesystem::path& from, const std::filesystem::path& to) {
    using std::chrono::milliseconds;
    std::error_code failed;
    std::filesystem::rename(from, to, failed);
    for (milliseconds wait{1}; failed && wait <= milliseconds{256}; wait *= 2) {
        std::this_thread::sleep_for(wait);
        std::filesystem::rename(from, to, failed);
    }
    return failed;
}

} // namespace

std::filesystem::path filePath(std::string_view utf8) { return std::filesystem::path(std::u8string(utf8.begin(), utf8.end())); }

std::string writeFile(const std::string& path, std::string_view text) {
    const std::filesystem::path target = filePath(path);
    std::filesystem::path beside = target;
    beside += ".saving";
    std::error_code ignored;
    {
        std::ofstream file(beside, std::ios::binary | std::ios::trunc);
        if (!file) return std::format("could not open \"{}\" for writing", path);
        file << text;
        file.close();
        if (!file) {
            std::filesystem::remove(beside, ignored);
            return std::format("could not write \"{}\"", path);
        }
    }
    if (replaceFile(beside, target)) {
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
