#pragma once
#include <QString>
#include <QTextCursor>

#include <optional>

// Keyboard behaviour for Markdown lists, as described in SPEC section 3.
// Each returns true if it handled the key, leaving `cursor` where the caret belongs,
// as a single undo step. False means: do the normal thing, nothing was changed.
namespace scrapbook {

bool handleReturn(QTextCursor &cursor);
bool handleIndent(QTextCursor &cursor);   // Tab
bool handleOutdent(QTextCursor &cursor);  // Shift+Tab
// Ctrl+Space (Cmd+L on a Mac): ticks the task on the caret's line, or takes the tick back. A list item
// or plain line becomes a task; headings, quotes, rules and code are left alone.
bool handleTick(QTextCursor &cursor);

// The "[ ]" or "[x]" of a list item.
struct TaskBox {
    static constexpr int length = 3;
    int start = 0; // of the opening bracket, in its line
    bool ticked = false;
};
std::optional<TaskBox> taskInLine(const QString &line); // which must not be in a code block

// Changes the one character in the box at this position of the text, as one undo step.
// False, with nothing changed, if no box begins there.
bool toggleTask(QTextDocument *document, int position);

// Follows ``` lines from line to line.
class FenceTracker
{
public:
    // True if this line belongs to a code block, including its ``` lines.
    bool feed(const QString &text);

private:
    bool m_inside = false;
};

}
