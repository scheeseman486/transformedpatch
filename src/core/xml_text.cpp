#include "core/xml_text.h"

#include <tinyxml2.h>

namespace tl::xml {

std::string print(const tinyxml2::XMLDocument& doc) {
    tinyxml2::XMLPrinter printer;
    doc.Print(&printer);
    const char* s = printer.CStr();
    std::string out;
    out.reserve(static_cast<std::size_t>(printer.CStrSize()) * 9 / 8);
    for (; *s; ++s) {
        if (*s == '\n')
            out += '\r';
        out += *s;
    }
    return out;
}

tinyxml2::XMLElement* ensureChild(tinyxml2::XMLElement* parent, const char* name) {
    if (tinyxml2::XMLElement* e = parent->FirstChildElement(name))
        return e;
    return parent->InsertNewChildElement(name);
}

std::optional<int> childInt(const tinyxml2::XMLElement* parent, const char* name) {
    const tinyxml2::XMLElement* e = parent ? parent->FirstChildElement(name) : nullptr;
    int v = 0;
    if (!e || e->QueryIntText(&v) != tinyxml2::XML_SUCCESS)
        return std::nullopt;
    return v;
}

} // namespace tl::xml
