#pragma once
// Changes to the open document go through its Session, which hands this out for reading.

#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "twintailor/core/Document.h"
#include "twintailor/session/Commands.h"

namespace twintailor {
struct Result;
}  // namespace twintailor

namespace twintailor::session {

class Editor {
public:
    explicit Editor(Document document = {});

    const Document& document() const { return m_document; }
    // The outlines and parameter values as of now, and a share of them that
    // stays valid however the document changes later.
    const Result& shapes() const { return *m_shapes; }
    std::shared_ptr<const Result> sharedShapes() const { return m_shapes; }
    // Goes up whenever the outlines are evaluated again.
    std::uint64_t shapesVersion() const { return m_shapesVersion; }
    // Goes up with shapesVersion(), and when the same outlines are to be meshed otherwise (Touches::MeshOnly).
    std::uint64_t meshVersion() const { return m_meshVersion; }
    // Goes up with every change, undo and redo.
    std::uint64_t version() const { return m_version; }
    // Which state of the history the document is in: a new number for every
    // new undo step, while undo and redo come back to the numbers they had.
    // What is kept per state (the session keeps the drape) is kept by it.
    std::uint64_t step() const { return m_step; }
    // Whether this state of the history is the one the document is in, or one
    // that undo or redo can come to.
    bool reaches(std::uint64_t step) const;

    // Whether the document differs from the one last saved. Undo and redo back
    // to the saved state count as saved. A new or newly opened document starts
    // saved. Not the same as step(): an edit changes the document again and
    // again under one number, and a save during a drag must not hide that.
    bool unsaved() const { return m_content != m_saved; }
    // The document as it is now has been written to its file.
    void markSaved() { m_saved = m_content; }
    // No file holds the document as it is: a recovered copy.
    void markUnsaved() { m_saved = 0; }

    // ---- A change by itself: one undo step ----
    // Runs a command, and hands back what it has to tell; or why it cannot be
    // done, and then the document is as it was.
    template <DocumentChange C>
    Answer<C> run(const C& command) {
        Answer<C> answer;
        return handedBack(alone(verbOf(command, answer), rulesOf(command)), answer);
    }
    // Changes the document through `verb`: any change at all, for tests (the
    // program runs commands). Returns why it was refused, if it was; then the
    // document is as it was. A verb that throws (a handle that no longer exists)
    // is refused with the exception's words.
    std::expected<void, std::string> change(const std::function<void(Document&)>& verb,
                                            ChangeRules rules = {});

    // ---- Several changes in one undo step (Commands.h) ----
    // An edit that is open is committed first. Nothing is in the history until
    // something is changed in the edit.
    Edit begin();
    // Adds a command to the edit.
    template <DocumentChange C>
    Answer<C> run(Edit edit,
                  const C& command) {
        Answer<C> answer;
        return handedBack(added(edit, verbOf(command, answer), rulesOf(command)), answer);
    }
    // Runs a command in place of the preview before it: on the document as it
    // was before the first preview since the edit began or since the last run in
    // it. A preview that cannot be done leaves the one before.
    template <DocumentChange C>
    Answer<C> preview(Edit edit,
                      const C& command) {
        Answer<C> answer;
        return handedBack(shown(edit, verbOf(command, answer), rulesOf(command)), answer);
    }
    std::expected<void, std::string> change(Edit edit,
                                            const std::function<void(Document&)>& verb,
                                            ChangeRules rules = {});
    // An undo step for the edit though the document stays as it is: what changes
    // with it is kept by its number (the session keeps the drape).
    void addStep(Edit edit);
    // The edit is over, and what it made stays.
    void commit(Edit edit);
    // The edit is over, and what it made is taken back and forgotten: nothing is
    // left to redo. Says whether there was anything to take back.
    bool cancel(Edit edit);
    // Whether this edit is still open.
    bool editing(Edit edit) const { return m_open && m_open->edit == edit; }
    // Whether an edit is open that has changed something: a change that may
    // still be taken back, as during a drag.
    bool unfinished() const { return m_open && m_open->stepTaken; }

    // ---- The history ----
    // Undo, redo and replace() throw std::bad_alloc, and change nothing, when
    // there is not enough memory for the outlines. A change is refused then.
    bool canUndo() const { return !m_undo.empty(); }
    bool canRedo() const { return !m_redo.empty(); }
    bool undo();
    bool redo();

    // Starts again with another document, with no history: opening a file.
    void replace(Document document);

private:
    // A change made to a document whose outlines were `before`, or why not.
    using Verb = std::function<std::expected<void, std::string>(Document&, const Result& before)>;

    template <DocumentChange C>
    static Verb verbOf(const C& command,
                       Answer<C>& answer) {
        return [&command, &answer](Document& doc, const Result& before) -> std::expected<void, std::string> {
            answer = command.apply(doc, before);
            if (!answer) {
                return std::unexpected(answer.error());
            }
            return {};
        };
    }

    template <DocumentChange C>
    static constexpr ChangeRules rulesOf(const C& command) {
        if constexpr (requires { command.rules(); }) {
            return command.rules();
        } else {
            return {};
        }
    }

    template <class Done>
    static std::expected<Done, std::string> handedBack(std::expected<void, std::string> made,
                                                       std::expected<Done, std::string>& answer) {
        if (!made) {
            return std::unexpected(std::move(made.error()));
        }
        return std::move(answer);
    }

    // A verb run by itself, added to an edit, or shown as an edit's preview.
    std::expected<void, std::string> alone(const Verb& verb,
                                           ChangeRules rules);
    std::expected<void, std::string> added(Edit edit,
                                           const Verb& verb,
                                           ChangeRules rules);
    std::expected<void, std::string> shown(Edit edit,
                                           const Verb& verb,
                                           ChangeRules rules);
    // Makes `verb`'s change to a copy of `from`, and takes it as the document if
    // all of it can be done; with `newStep` the document as it is now stays for undo.
    std::expected<void, std::string> make(const Document& from,
                                          const std::shared_ptr<const Result>& before,
                                          const Verb& verb,
                                          ChangeRules rules,
                                          bool newStep);
    void takeStep(Document&& left);

    Document m_document;
    std::shared_ptr<const Result> m_shapes;
    struct Kept {
        Document document;
        std::uint64_t step{};
        std::uint64_t content{};
    };
    std::vector<Kept> m_undo, m_redo;
    static void makeRoom(std::vector<Kept>& steps);  // for one more
    // Makes the nearest state kept in `from` the document, and keeps the one there was in `to`; false: none is kept.
    bool goTo(std::vector<Kept>& from,
              std::vector<Kept>& to);
    // What each preview of an edit starts from.
    struct PreviewFrom {
        Document document;
        std::shared_ptr<const Result> shapes;
    };
    struct Open {
        Edit edit;
        bool stepTaken = false;  // whether it has its undo step yet
        std::optional<PreviewFrom> previewFrom{};
    };
    std::optional<Open> m_open;
    // The open edit, if it is this one; else none.
    Open* openOf(Edit edit) { return m_open && m_open->edit == edit ? &*m_open : nullptr; }
    std::uint64_t m_lastEdit = 0;
    std::uint64_t m_shapesVersion = 1;
    std::uint64_t m_meshVersion = 1;
    std::uint64_t m_version = 1;
    std::uint64_t m_step = 1, m_lastStep = 1;
    // Which document this is: a new number for every change, in an edit or not,
    // while undo and redo come back to the numbers they had.
    std::uint64_t m_content = 1, m_lastContent = 1, m_saved = 1;
};

}  // namespace twintailor::session
