#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tl {

// Documents\SART\launcher.ini: [section] and key=value lines. The launcher owns the
// file, so comments aren't kept; sections and keys keep their order.
class Ini {
public:
    void parse(std::string_view text);
    std::string text() const;  // CRLF

    std::optional<std::string> get(std::string_view section, std::string_view key) const;
    int getInt(std::string_view section, std::string_view key, int fallback) const;
    void set(std::string_view section, std::string_view key, std::string_view value);
    void setInt(std::string_view section, std::string_view key, int value);
    void remove(std::string_view section, std::string_view key);
    void removeSection(std::string_view section);
    std::vector<std::string> sections() const;
    // Keys of one section, in order.
    std::vector<std::string> keys(std::string_view section) const;

private:
    struct Entry {
        std::string key, value;
    };
    struct Section {
        std::string name;
        std::vector<Entry> entries;
    };
    Section* find(std::string_view name);
    const Section* find(std::string_view name) const;
    std::vector<Section> sections_;
};

} // namespace tl
