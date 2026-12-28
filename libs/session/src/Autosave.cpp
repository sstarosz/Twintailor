#include "twintailor/session/Autosave.h"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <exception>
#include <filesystem>
#include <format>
#include <fstream>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#include "RecoveryFiles.h"
#include "twintailor/session/Session.h"

namespace twintailor::session {

namespace {

// The files of a copy: the pattern with its scene and the avatar, numbered, and
// whose they are.
constexpr std::string_view patternKind = "pattern-", avatarKind = "avatar-", ending = ".twintail";
std::string numbered(const std::string& folder,
                     std::string_view kind,
                     std::uint64_t number) {
    return std::format("{}/{}{}{}", folder, kind, number, ending);
}
constexpr std::string aboutIn(const std::string& folder) { return folder + "/belongs-to.txt"; }

// A file of a numbered copy, by its name: "avatar-3.twintail", or one being
// saved, "avatar-3.twintail.saving".
struct CopyFile {
    std::filesystem::path path;
    std::uint64_t number;
    bool pattern;
    bool whole;  // not one being saved
};

std::vector<CopyFile> copyFilesIn(const std::string& folder) {
    std::vector<CopyFile> found;
    std::error_code problem;
    for (std::filesystem::directory_iterator at(filePath(folder), problem), end; !problem && at != end; at.increment(problem)) {
        const std::u8string utf8 = at->path().filename().u8string();
        std::string_view name(reinterpret_cast<const char*>(utf8.data()), utf8.size());
        const bool pattern = name.starts_with(patternKind);
        if (!pattern && !name.starts_with(avatarKind)) {
            continue;
        }
        name.remove_prefix(pattern ? patternKind.size() : avatarKind.size());
        std::uint64_t number = 0;
        const auto [rest, wrong] = std::from_chars(name.data(), name.data() + name.size(), number);
        if (wrong != std::errc{}) {
            continue;
        }
        const std::string_view after(rest, static_cast<std::size_t>(name.data() + name.size() - rest));
        if (!after.starts_with(ending)) {
            continue;
        }
        found.push_back({at->path(), number, pattern, after == ending});
    }
    return found;
}

// The number of the newest copy that is whole: its pattern is written last.
std::optional<std::uint64_t> newestIn(const std::string& folder) {
    std::optional<std::uint64_t> newest;
    for (const CopyFile& file : copyFilesIn(folder)) {
        if (file.pattern && file.whole && (!newest || file.number > *newest)) {
            newest = file.number;
        }
    }
    return newest;
}

// Removes every file of every copy, but those of the copy `kept`.
void removeCopies(const std::string& folder,
                  std::optional<std::uint64_t> kept) {
    std::error_code ignored;
    for (const CopyFile& file : copyFilesIn(folder)) {
        if (!kept || file.number != *kept) {
            std::filesystem::remove(file.path, ignored);
        }
    }
}

std::expected<SavedScene, std::string> read(const std::string& file) {
    std::variant<SavedScene, FileError> opened = twintailor::open(file);
    if (const FileError* problem = std::get_if<FileError>(&opened)) {
        return std::unexpected(problem->line ? std::format("line {}: {}", problem->line, problem->message) : problem->message);
    }
    return std::move(std::get<SavedScene>(opened));
}

}  // namespace

std::optional<std::filesystem::path> newestPatternIn(const std::string& folder) {
    if (const std::optional<std::uint64_t> number = newestIn(folder)) {
        return filePath(numbered(folder, patternKind, *number));
    }
    return std::nullopt;
}

bool hasRecovery(const std::string& folder) { return newestPatternIn(folder).has_value(); }

std::expected<Recovery, std::string> readRecovery(const std::string& folder) {
    const std::optional<std::uint64_t> number = newestIn(folder);
    if (!number) {
        return std::unexpected("there is none");
    }
    std::expected<SavedScene, std::string> pattern = read(numbered(folder, patternKind, *number));
    if (!pattern) {
        return std::unexpected(pattern.error());
    }
    const std::expected<SavedScene, std::string> avatar = read(numbered(folder, avatarKind, *number));
    if (!avatar) {
        return std::unexpected("its avatar: " + avatar.error());
    }
    pattern->document.setAvatar(avatar->document.avatar());
    Recovery found{.title = {}, .path = {}, .scene = std::move(*pattern)};
    std::ifstream about(filePath(aboutIn(folder)));
    std::getline(about, found.title);
    std::getline(about, found.path);
    if (found.title.empty()) {
        found.title = "untitled";
    }
    return found;
}

Autosave::Autosave(std::string folder,
                   double waitSeconds)
    : m_folder(std::move(folder)), m_wait(waitSeconds) {
    for (const CopyFile& file : copyFilesIn(m_folder)) {
        m_numbers = std::max(m_numbers, file.number);
    }
}

std::optional<std::string> Autosave::update(const Session& session,
                                            double now,
                                            const std::string& title,
                                            const std::string& path) {
    std::optional<std::string> problem = std::exchange(m_toTell, std::nullopt);
    if (m_writing.valid() && m_writing.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        if (std::optional<std::string> failed = finished()) {
            problem = std::move(failed);
        }
    }
    if (std::exchange(m_failed, false)) {
        m_retryAt = now + m_wait;
    }
    if (!session.unsaved()) {
        // A copy that is being written goes once it is: no frame waits for it.
        if (m_kept && !m_writing.valid()) {
            forget();
        }
        m_changedAt.reset();
        return problem;
    }
    // The cloth in motion is no change by itself: what it was at rest, before, is worth more than one step on. Nor
    // is the undo step that Play or a pull makes as it starts to move; it is copied when the cloth rests.
    const bool resting = session.status() && session.status()->activity == Activity::Resting;
    const bool moving = (session.simulating() && !resting) || session.grabbing();
    if (!moving) {
        m_atRest = session.sceneVersion();
    }
    if (!moving || !session.clothDraped()) {
        m_documentAtRest = session.editor().version();
    }
    if (m_copied && m_copied->document == m_documentAtRest && m_copied->scene >= m_atRest) {
        m_changedAt.reset();
        return problem;
    }
    if (!m_changedAt) {
        m_changedAt = now;
    }
    if (m_writing.valid() || (m_retryAt && now < *m_retryAt)) {
        return problem;
    }
    if (session.editor().unfinished() && now - *m_changedAt < m_wait) {
        return problem;
    }
    write(session, title, path);
    return problem;
}

void Autosave::write(const Session& session,
                     const std::string& title,
                     const std::string& path) {
    if (m_writing.valid()) {
        if (std::optional<std::string> failed = finished()) {
            m_toTell = std::move(failed);
        }
    }
    m_copied = Versions{session.editor().version(), session.sceneVersion()};
    m_changedAt.reset();
    m_retryAt.reset();
    m_failed = false;
    m_kept = true;
    const std::shared_ptr<const Avatar> avatar = session.document().avatar();
    std::error_code ignored;
    // Also when the file has gone: a pattern without its avatar cannot be read.
    m_writingAvatar = !m_avatar || m_avatar->avatar != avatar ||
                      !std::filesystem::exists(filePath(numbered(m_folder, avatarKind, m_avatar->number)), ignored);
    if (m_writingAvatar) {
        m_avatar = AvatarFile{++m_numbers, avatar};
    }
    Document pattern = session.document();
    pattern.setAvatar(nullptr);  // it has a file of its own
    // The work has its own copies; the avatar it shares with them is never changed.
    m_writing = std::async(std::launch::async,
                           [folder = m_folder, pattern = std::move(pattern), state = session.state(), avatar, another = m_writingAvatar,
                            number = m_avatar->number, title = title, path = path]() -> std::string {
                               // Whatever goes wrong is the answer: an error left in the future would come out wherever that is asked.
                               try {
                                   // Whose it is first: a pattern with nothing beside it would come back without its name.
                                   std::ofstream about(filePath(aboutIn(folder)), std::ios::trunc);
                                   about << title << '\n' << path << '\n';
                                   about.close();
                                   if (!about) {
                                       return "could not write into \"" + folder + "\"";
                                   }
                                   // Then the avatar, so that a pattern is never there without the one it belongs to.
                                   if (another) {
                                       Document alone;
                                       alone.setAvatar(avatar);
                                       if (std::string failed = save(alone, numbered(folder, avatarKind, number)); !failed.empty()) {
                                           return failed;
                                       }
                                   }
                                   std::string failed = save(pattern, numbered(folder, patternKind, number), state);
                                   if (another) {
                                       std::error_code unheeded;
                                       // A new avatar file with no pattern is of no use, and may be large.
                                       if (!failed.empty()) {
                                           std::filesystem::remove(filePath(numbered(folder, avatarKind, number)), unheeded);
                                       } else {
                                           removeCopies(folder, number);
                                       }
                                   }
                                   return failed;
                               } catch (const std::exception& problem) {
                                   return problem.what();
                               }
                           });
}

std::expected<void, std::string> Autosave::writeNow(const Session& session,
                                                    const std::string& title,
                                                    const std::string& path) {
    write(session, title, path);
    const std::string failed = result();
    if (failed.empty()) {
        return {};
    }
    return std::unexpected(failed);
}

void Autosave::forget() {
    if (m_writing.valid()) {
        m_writing.get();
    }
    removeCopies(m_folder, std::nullopt);
    std::error_code ignored;
    std::filesystem::remove(filePath(aboutIn(m_folder)), ignored);
    m_copied.reset();
    m_avatar.reset();
    m_changedAt.reset();
    m_retryAt.reset();
    m_toTell.reset();
    m_failed = false;
    m_kept = false;
    m_told = false;
}

std::optional<std::string> Autosave::wait() {
    if (!m_writing.valid()) {
        return std::exchange(m_toTell, std::nullopt);
    }
    return finished();
}

// What became of the copy that was being written, empty if it is written. One
// that failed is as if it had never been begun.
std::string Autosave::result() {
    std::string failed = m_writing.get();
    if (!failed.empty()) {
        m_copied.reset();
        if (m_writingAvatar) {
            m_avatar.reset();
        }
        m_failed = true;
    }
    return failed;
}

// The same, in words for the first failure.
std::optional<std::string> Autosave::finished() {
    const std::string failed = result();
    if (failed.empty()) {
        m_told = false;
        return std::nullopt;
    }
    if (std::exchange(m_told, true)) {
        return std::nullopt;
    }
    return "The recovery copy could not be written (" + failed + "). Save your work.";
}

}  // namespace twintailor::session
