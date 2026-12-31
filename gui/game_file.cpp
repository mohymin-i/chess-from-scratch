#include "game_file.h"

#include <algorithm>
#include <utility>

namespace {
// What a tag says, or "" for nothing or one of PGN's ways of saying it isn't known: "?", "-", "????.??.??".
std::string known(const PgnTags& tags, std::string_view name) {
    const std::string* value = findTag(tags, name);
    if (!value || value->find_first_not_of("?.- ") == std::string::npos) return "";
    return *value;
}

std::string gameTitle(const PgnTags& tags, int number) {
    const std::string white = known(tags, "White");
    const std::string black = known(tags, "Black");
    if (!white.empty() || !black.empty()) {
        return (white.empty() ? "White" : white) + " vs " + (black.empty() ? "Black" : black);
    }
    const std::string event = known(tags, "Event");
    return event.empty() ? "Game " + std::to_string(number) : event;
}

std::string gameDetails(const PgnTags& tags, const std::string& result, const std::string& title) {
    std::string out = result == "*" ? "Unfinished" : result;
    const auto add = [&](const std::string& text) {
        if (!text.empty()) out += " \xc2\xb7 " + text;
    };
    std::string date = known(tags, "Date");
    if (date.empty()) date = known(tags, "UTCDate");
    add(date.substr(0, date.find(".?"))); // "2021.??.??" is just 2021
    std::string event = known(tags, "Event");
    if (event == title) event.clear();
    if (const std::string round = known(tags, "Round"); !round.empty()) {
        event += (event.empty() ? "Round " : ", round ") + round;
    }
    add(event);
    return out;
}

// Only plain letters: enough to find a name without its capitals, whatever else is in it.
std::string lowercase(std::string_view text) {
    std::string out(text);
    for (char& c : out)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return out;
}
} // namespace

GameFile::GameFile(std::filesystem::path path, std::string text) : path_(std::move(path)), text_(std::move(text)) {
    std::vector<PgnListing> listings = listPgn(text_);
    games_.reserve(listings.size());
    for (PgnListing& listing : listings) {
        const PgnTags tags = std::exchange(listing.tags, {});
        std::string title = gameTitle(tags, listing.number);
        std::string details = gameDetails(tags, listing.result, title);
        games_.push_back({std::move(listing), std::move(title), std::move(details)});
    }
    search("");
}

void GameFile::search(std::string_view text) {
    std::vector<std::string> words;
    const std::string wanted = lowercase(text);
    for (std::size_t start = 0; start < wanted.size();) {
        const std::size_t end = std::min(wanted.find(' ', start), wanted.size());
        if (end > start) words.push_back(wanted.substr(start, end - start));
        start = end + 1;
    }
    shown_.clear();
    for (int i = 0; i < size(); ++i) {
        const std::string about = words.empty() ? "" : lowercase(title(i) + '\n' + details(i));
        const auto has = [&](const std::string& word) { return about.find(word) != std::string::npos; };
        if (std::all_of(words.begin(), words.end(), has)) shown_.push_back(i);
    }
}
