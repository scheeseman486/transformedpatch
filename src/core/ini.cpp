#include "core/ini.h"

#include <charconv>

namespace tl {

namespace {

std::string_view trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos)
        return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

} // namespace

void Ini::parse(std::string_view text) {
    sections_.clear();
    std::string current;
    while (!text.empty()) {
        const auto nl = text.find('\n');
        std::string_view line = trim(text.substr(0, nl));
        text = nl == std::string_view::npos ? std::string_view{} : text.substr(nl + 1);
        if (line.empty() || line.front() == ';' || line.front() == '#')
            continue;
        if (line.front() == '[' && line.back() == ']') {
            current = std::string(trim(line.substr(1, line.size() - 2)));
            if (!find(current))
                sections_.push_back({current, {}});
            continue;
        }
        const auto eq = line.find('=');
        if (eq == std::string_view::npos)
            continue;
        set(current, trim(line.substr(0, eq)), trim(line.substr(eq + 1)));
    }
}

std::string Ini::text() const {
    std::string out;
    for (const Section& s : sections_) {
        if (s.entries.empty())
            continue;
        if (!s.name.empty()) {
            if (!out.empty())
                out += "\r\n";
            out += "[" + s.name + "]\r\n";
        }
        for (const Entry& e : s.entries)
            out += e.key + "=" + e.value + "\r\n";
    }
    return out;
}

Ini::Section* Ini::find(std::string_view name) {
    for (Section& s : sections_)
        if (s.name == name)
            return &s;
    return nullptr;
}

const Ini::Section* Ini::find(std::string_view name) const {
    for (const Section& s : sections_)
        if (s.name == name)
            return &s;
    return nullptr;
}

std::optional<std::string> Ini::get(std::string_view section, std::string_view key) const {
    if (const Section* s = find(section))
        for (const Entry& e : s->entries)
            if (e.key == key)
                return e.value;
    return std::nullopt;
}

int Ini::getInt(std::string_view section, std::string_view key, int fallback) const {
    const auto v = get(section, key);
    if (!v)
        return fallback;
    int n = 0;
    const auto [end, ec] = std::from_chars(v->data(), v->data() + v->size(), n);
    return ec == std::errc() && end == v->data() + v->size() ? n : fallback;
}

void Ini::set(std::string_view section, std::string_view key, std::string_view value) {
    Section* s = find(section);
    if (!s) {
        // Keys outside any section go first.
        if (section.empty())
            s = &*sections_.insert(sections_.begin(), Section{"", {}});
        else
            s = &sections_.emplace_back(Section{std::string(section), {}});
    }
    for (Entry& e : s->entries)
        if (e.key == key) {
            e.value = value;
            return;
        }
    s->entries.push_back({std::string(key), std::string(value)});
}

void Ini::setInt(std::string_view section, std::string_view key, int value) {
    set(section, key, std::to_string(value));
}

void Ini::remove(std::string_view section, std::string_view key) {
    if (Section* s = find(section))
        std::erase_if(s->entries, [&](const Entry& e) { return e.key == key; });
}

void Ini::removeSection(std::string_view section) {
    std::erase_if(sections_, [&](const Section& s) { return s.name == section; });
}

std::vector<std::string> Ini::sections() const {
    std::vector<std::string> out;
    for (const Section& s : sections_)
        if (!s.name.empty())
            out.push_back(s.name);
    return out;
}

std::vector<std::string> Ini::keys(std::string_view section) const {
    std::vector<std::string> out;
    if (const Section* s = find(section))
        for (const Entry& e : s->entries)
            out.push_back(e.key);
    return out;
}

} // namespace tl
