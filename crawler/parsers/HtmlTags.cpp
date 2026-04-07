#include "HtmlTags.h"
#include <cstring>
#include <ctype.h>

// name points to beginning of the possible HTML tag name.
// nameEnd points to one past last character.
// Comparison is case-insensitive.
// Use a binary search.
// If the name is found in the TagsRecognized table, return
// the corresponding action.
// If the name is not found, return OrdinaryText.

/*
Requirement 1: name -> nameEnd is well formatted
*/
DesiredAction LookupPossibleTag(const char *name, const char *nameEnd) {
    if (nameEnd - name > LongestTagLength) {
        return DesiredAction::OrdinaryText;
    }
    static thread_local char buffer[LongestTagLength + 1];

    // copy to buffer & lowercase too
    size_t len = nameEnd - name;
    if (len > LongestTagLength) {
        return DesiredAction::Discard;
    }
    for (size_t i = 0; i < len; ++i) {
        buffer[i] = tolower(name[i]);
    }
    buffer[len] = '\0';

    int left = 0;
    int right = NumberOfTags;
    int mid;
    while (left + 1 < right) {
        mid = (left + right) >> 1;
        int cmp = strcmp(buffer, TagsRecognized[mid].Tag);
        if (cmp < 0) {
            // Go left
            right = mid;
        } else {
            // Go right
            left = mid;
        }
    }
    return strcmp(buffer, TagsRecognized[left].Tag) == 0 ? TagsRecognized[left].Action
                                                         : DesiredAction::Discard;
}