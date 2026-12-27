#pragma once
// What is kept to find out why a run of the program did not end as it should: a
// log of what it did, a dump if it crashed (CrashDump.h), and the report made of
// them at the next start. All of it stays on this computer.
//
// A line is written before the thing is done, so after a crash the last one says
// what was being done. A line holds what was done, or an error's words: no name
// of a panel or of a file, but for what an error itself says.

#include <chrono>
#include <cstddef>
#include <deque>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>

namespace twintailor::session {

class ActionLog {
public:
    // Begins a log in `file` (UTF-8): `heading` is its first line and stays;
    // after it come the latest lines, at least `kept` of them.
    ActionLog(std::string file,
              std::string heading,
              std::size_t kept = 500);

    // Adds a line, with the seconds since the log began; line breaks become
    // spaces. What cannot be written is dropped: a log never stops the program.
    void note(std::string_view what);
    const std::string& file() const { return m_file; }

private:
    void startAgain();  // the file with the heading and the lines that are kept

    std::string m_file, m_heading;
    std::size_t m_kept;
    std::deque<std::string> m_lines;  // the latest `m_kept`
    std::size_t m_written = 0;        // lines in the file after the heading
    std::ofstream m_out;
    std::chrono::steady_clock::time_point m_began = std::chrono::steady_clock::now();
};

// The log's file in the folder of a run.
std::string actionLogIn(const std::string& run);

// For the folder of a run that has stopped. If it left a log or a crash dump, it
// did not end as it should: they are moved into a new folder under `reports`,
// called `name`, and the pattern as the run's recovery copy last had it,
// without its avatar, is put beside them. Of the reports there the last `kept`
// by name stay. Returns the new folder; empty: the run left neither, or no report
// could be made.
std::optional<std::string> keepCrashReport(const std::string& run,
                                           const std::string& reports,
                                           const std::string& name,
                                           std::size_t kept = 5);

}  // namespace twintailor::session
