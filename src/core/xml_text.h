#pragma once

#include <optional>
#include <string>

namespace tinyxml2 {
class XMLDocument;
class XMLElement;
}

namespace tl::xml {

// Prints a document the way the game's own tinyxml2 writes its files on Windows:
// 4-space indent, self-closing empty elements, CRLF line endings, no declaration.
std::string print(const tinyxml2::XMLDocument& doc);

// The child element called `name`, added at the end of `parent` if it's missing.
tinyxml2::XMLElement* ensureChild(tinyxml2::XMLElement* parent, const char* name);

// Integer text of parent/name, or nullopt if it's missing or not an integer.
std::optional<int> childInt(const tinyxml2::XMLElement* parent, const char* name);

} // namespace tl::xml
