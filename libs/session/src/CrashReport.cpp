#include "twintailor/session/CrashReport.h"

#include <algorithm>
#include <array>
#include <exception>
#include <filesystem>
#include <format>
#include <functional>
#include <ranges>
#include <system_error>
#include <utility>
#include <vector>

#include "RecoveryFiles.h"
#include "twintailor/core/File.h"
#include "twintailor/session/CrashDump.h"

namespace twintailor::session {

ActionLog::ActionLog(std::string file,
                     std::string heading,
                     std::size_t kept)
    : m_file(std::move(file)), m_heading(std::move(heading)), m_kept(kept) {
    startAgain();
}

void ActionLog::startAgain() {
    // Written beside the log and put in its place, so that a stop in between leaves the one before.
    const std::filesystem::path file = filePath(m_file);
    const std::filesystem::path beside = filePath(m_file + ".new");
    m_out.close();
    {
        std::ofstream fresh(beside, std::ios::trunc);
        fresh << m_heading << '\n';
        for (const std::string& line : m_lines) {
            fresh << line << '\n';
        }
    }
    std::error_code ignored;
    std::filesystem::rename(beside, file, ignored);
    m_out.clear();
    m_out.open(file, std::ios::app);
    m_written = m_lines.size();
}

void ActionLog::note(std::string_view what) {
    try {
        const std::chrono::duration<double> after = std::chrono::steady_clock::now() - m_began;
        std::string line = std::format("{:9.2f} s  {}", after.count(), what);
        std::ranges::replace(line, '\n', ' ');
        std::ranges::replace(line, '\r', ' ');
        m_lines.push_back(std::move(line));
        if (m_lines.size() > m_kept) {
            m_lines.pop_front();
        }
        if (m_written >= 2 * m_kept) {
            startAgain();
            return;
        }
        // Handed to the system at once: it is there though the program stops right after.
        m_out << m_lines.back() << '\n' << std::flush;
        ++m_written;
    } catch (const std::exception&) {  // NOLINT(bugprone-empty-catch): out of memory, most likely: the program goes on without the line
    }
}

std::string actionLogIn(const std::string& run) { return run + "/actions.log"; }

std::optional<std::string> keepCrashReport(const std::string& run,
                                           const std::string& reports,
                                           const std::string& name,
                                           std::size_t kept) {
    std::error_code problem;
    // What a run leaves that did not end as it should, in whichever folder it is.
    const auto leftIn = [](const std::string& folder) { return std::array{filePath(actionLogIn(folder)), filePath(crashDumpIn(folder))}; };
    const std::array left = leftIn(run);
    const auto any = [&](const std::array<std::filesystem::path, 2>& files) {
        return std::ranges::any_of(files, [&](const std::filesystem::path& file) { return std::filesystem::exists(file, problem); });
    };
    if (!any(left)) {
        return std::nullopt;
    }

    std::string folder = reports + "/" + name;
    for (int again = 2; std::filesystem::exists(filePath(folder), problem); ++again) {
        folder = std::format("{}/{} ({})", reports, name, again);
    }
    std::filesystem::create_directories(filePath(folder), problem);
    if (problem) {
        return std::nullopt;
    }
    std::error_code ignored;
    const std::array moved = leftIn(folder);
    for (std::size_t i = 0; i < left.size(); ++i) {
        if (std::filesystem::exists(left[i], ignored)) {
            std::filesystem::rename(left[i], moved[i], ignored);
        }
    }
    if (!any(moved)) {
        return std::nullopt;  // both stay where they are
    }
    if (const std::optional<std::filesystem::path> pattern = newestPatternIn(run)) {
        std::filesystem::copy_file(*pattern, filePath(folder + "/pattern.twintail"), ignored);
    }

    // Only folders that hold a log or a dump are reports; anything else there is left alone.
    std::vector<std::filesystem::path> made;
    for (std::filesystem::directory_iterator at(filePath(reports), problem), end; !problem && at != end; at.increment(problem)) {
        const std::u8string utf8 = at->path().u8string();
        if (any(leftIn({utf8.begin(), utf8.end()}))) {
            made.push_back(at->path());
        }
    }
    std::ranges::sort(made, std::greater<>());
    for (const std::filesystem::path& old : made | std::views::drop(kept)) {
        std::filesystem::remove_all(old, ignored);
    }
    return folder;
}

}  // namespace twintailor::session
