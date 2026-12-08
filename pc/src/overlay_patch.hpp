#pragma once

#include <filesystem>
#include <string>
#include <string_view>

class Vfs;

namespace overlay_patch {

std::string sha256Hex(std::string_view data);

// Applies a `diff -e` script (commands in descending line order, as diff
// emits them). Text is handled as raw bytes, so CRLF lines and a missing final
// newline in the original are preserved.
bool applyEdScript(std::string_view original, std::string_view script, std::string& result,
                   std::string& error);

// Rebuilds the PC overlay scripts from the user's own archives. Each entry in
// patchDir/overlay.manifest names an archive path, the SHA-256 of the retail
// original and of the patched result; patchDir/<path>.ed holds the ed script.
// Existing files that we did not generate (for example the repository's
// pc/overlay copies or user edits) are never overwritten.
void install(const Vfs& archives, const std::filesystem::path& patchDir,
             const std::filesystem::path& overlayDir);

} // namespace overlay_patch
