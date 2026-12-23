// ClipboardPolicy.hh - which of a selection's types fluxbox-wayland keeps a
// copy of, so that what was copied outlives the program it came from.
// Part of fluxbox-wayland. MIT license, see COPYING.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace fbwl {

struct ClipboardSettings {
    bool keep = true;                   // session.clipboard.keep
    bool primary = false;               // session.clipboard.primary: also the middle click selection
    std::size_t maxBytes = 32u << 20;   // session.clipboard.maxSize (MiB): per type
};

// The offered types to read and keep, in the offered order: the text types
// (text/*, X11's UTF8_STRING, STRING, TEXT, COMPOUND_TEXT) and, not for the
// primary selection, one image (image/png if offered, else the first image/*).
// Nothing for a password (clipboardIsSecret).
std::vector<std::string> clipboardTypesToKeep(const std::vector<std::string> &offered, bool primary);

// Password managers mark what they copy (KeePassXC: x-kde-passwordManagerHint).
bool clipboardIsSecret(const std::vector<std::string> &offered);

} // namespace fbwl
