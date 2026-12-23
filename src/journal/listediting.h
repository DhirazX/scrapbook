#pragma once
#include <QTextCursor>

// Keyboard behaviour for Markdown lists, as described in SPEC section 3.
// Each returns true if it handled the key, leaving `cursor` where the caret belongs,
// as a single undo step. False means: do the normal thing, nothing was changed.
namespace scrapbook {

bool handleReturn(QTextCursor &cursor);
bool handleIndent(QTextCursor &cursor);   // Tab
bool handleOutdent(QTextCursor &cursor);  // Shift+Tab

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
