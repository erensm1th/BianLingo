#include "bianlingo/localization.hpp"
#include "bianlingo/core.hpp"
#include "bianlingo/bundle.hpp"
#include "bianlingo/quick_reply.hpp"
#include <stdexcept>
#include <array>
#include <atomic>
#include <algorithm>
#include <unordered_map>

namespace bl {
namespace {
std::atomic<int> selected_ui_language{0};
const Json &ui_dictionary() {
    static const Json value = bundled_json("ui-locales.json");
    return value;
}
bool traditional_locale(std::string_view tag) {
    return tag == "zh-tw" || tag == "zh-hk" || tag == "zh-mo" || tag == "zh-hant" ||
           tag.starts_with("zh-hant-");
}
}
std::string normalized_ui_language(std::string_view tag) {
    auto value = lower_ascii(std::string(tag));
    std::replace(value.begin(), value.end(), '_', '-');
    if (traditional_locale(value)) return "zh-Hant";
    const auto base = value.substr(0, value.find('-'));
    if (base == "pt") return "pt-BR";
    for (const auto &language : ui_languages)
        if (base == language.code) return base;
    return "en";
}
bool supported_ui_language(std::string_view choice) {
    if (choice == "system") return true;
    for (const auto &language : ui_languages) if (language.code == choice) return true;
    return false;
}
std::string resolve_ui_language(std::string_view choice) {
    if (!supported_ui_language(choice)) throw std::runtime_error("Unsupported interface language");
    return choice == "system" ? normalized_ui_language(platform::user_locale()) : std::string(choice);
}
void set_ui_language_preference(std::string_view choice) {
    if (!supported_ui_language(choice)) throw std::runtime_error("Unsupported interface language");
    int index = 0;
    if (choice != "system")
        for (size_t i = 0; i < ui_languages.size(); ++i)
            if (ui_languages[i].code == choice) index = int(i + 1);
    selected_ui_language.store(index, std::memory_order_relaxed);
}
std::string ui_language() {
    const auto index = selected_ui_language.load(std::memory_order_relaxed);
    return index ? std::string(ui_languages[size_t(index - 1)].code)
                 : normalized_ui_language(platform::user_locale());
}
namespace {
const Json &ui_aliases() {
    static const Json value = bundled_json("ui-source-aliases.json");
    return value;
}
std::string source_key(std::string_view source) {
    const auto found = ui_aliases().find(std::string(source));
    return found == ui_aliases().end() ? std::string(source) : found->get<std::string>();
}
struct NotificationPattern {
    std::vector<std::string> literals;
    std::vector<unsigned> slots;
    explicit NotificationPattern(const std::string &value) {
        size_t offset = 0;
        while (offset < value.size()) {
            auto next = value.find('{', offset);
            if (next == value.npos || next + 2 >= value.size() || value[next + 2] != '}' ||
                value[next + 1] < '0' || value[next + 1] > '9') break;
            literals.push_back(value.substr(offset, next - offset));
            slots.push_back(unsigned(value[next + 1] - '0'));
            offset = next + 3;
        }
        literals.push_back(value.substr(offset));
    }
    bool match(std::string_view value, std::array<std::string_view, 10> &arguments) const {
        if (!value.starts_with(literals.front())) return false;
        size_t offset = literals.front().size();
        for (size_t i = 0; i < slots.size(); ++i) {
            const auto &next = literals[i + 1];
            const auto end = next.empty() ? value.size() : value.find(next, offset);
            if (end == value.npos || end == offset) return false;
            const auto argument = value.substr(offset, end - offset);
            if (!std::all_of(argument.begin(), argument.end(), [](char c) { return c >= '0' && c <= '9'; })) return false;
            arguments[slots[i]] = argument; offset = end + next.size();
        }
        return offset == value.size();
    }
    std::string render(const std::array<std::string_view, 10> &arguments) const {
        std::string result = literals.front();
        for (size_t i = 0; i < slots.size(); ++i) { result += arguments[slots[i]]; result += literals[i + 1]; }
        return result;
    }
};
using NotificationEntry = std::array<std::string, 3>;
size_t notification_locale(std::string_view language) {
    if (language == "zh") return 1;
    if (language == "zh-Hant") return 2;
    return 0;
}
struct NotificationIndex {
    std::unordered_map<std::string, NotificationEntry> exact;
    std::array<std::vector<std::pair<std::string, NotificationEntry>>, 256> prefixes;
    std::vector<std::array<NotificationPattern, 3>> formats;
    NotificationIndex() {
        const auto catalog = bundled_json("message-locales.json");
        for (auto entry = catalog.begin(); entry != catalog.end(); ++entry) {
            const NotificationEntry value{entry.key(), entry.value().at("zh"), entry.value().at("zh-Hant")};
            if (entry.value().value("format", false))
                formats.push_back({NotificationPattern(value[0]), NotificationPattern(value[1]),
                                   NotificationPattern(value[2])});
            auto add = [&](const std::string &key) {
                exact.emplace(key, value);
                if (key.size() >= 8 && (key.ends_with(" ") || key.ends_with(":") || key.ends_with("：") || key.ends_with("=")))
                    prefixes[static_cast<unsigned char>(key.front())].emplace_back(key, value);
            };
            for (const auto &localized : value) add(localized);
            for (const auto &alias : entry.value().value("aliases", Json::array())) add(alias.get<std::string>());
        }
        for (auto &bucket : prefixes)
            std::sort(bucket.begin(), bucket.end(), [](const auto &a, const auto &b) { return a.first.size() > b.first.size(); });
    }
};
const NotificationIndex &notification_index() { static const NotificationIndex value; return value; }
std::optional<std::string> translated_notification(std::string_view source, std::string_view language) {
    const auto &index = notification_index();
    const auto locale = notification_locale(language);
    if (auto found = index.exact.find(std::string(source)); found != index.exact.end())
        return found->second[locale];
    if (source.size() <= 4096)
        for (const auto &formats : index.formats) {
            std::array<std::string_view, 10> arguments{};
            for (const auto &format : formats)
                if (format.match(source, arguments)) return formats[locale].render(arguments);
        }
    if (!source.empty())
        for (const auto &[prefix, value] : index.prefixes[static_cast<unsigned char>(source.front())])
            if (source.starts_with(prefix))
                return value[locale] + std::string(source.substr(prefix.size()));
    return std::nullopt;
}
}
bool has_ui_translation(std::string_view source) {
    return ui_dictionary().contains(source_key(source)) || notification_index().exact.contains(std::string(source));
}
std::string notification_text_for_language(std::string_view source, std::string_view language) {
    const auto locale = normalized_ui_language(language);
    const auto catalog_locale = notification_locale(locale) == 0 ? "en" : locale;
    std::string result;
    size_t offset = 0;
    do {
        const auto end = source.find('\n', offset);
        const auto line = source.substr(offset, end == source.npos ? source.size() - offset : end - offset);
        if (auto translated = translated_notification(line, locale)) result += *translated;
        else {
            const auto key = source_key(line);
            const auto entry = ui_dictionary().find(key);
            if (entry == ui_dictionary().end()) result += line;
            else result += entry->value(catalog_locale, key);
        }
        if (end == source.npos) break;
        result += '\n'; offset = end + 1;
    } while (offset <= source.size());
    return result;
}
std::string notification_text(std::string_view source) { return notification_text_for_language(source, ui_language()); }
std::string ui_text_for_language(std::string_view source, std::string_view language) {
    const auto locale = normalized_ui_language(language);
    if (auto found = notification_index().exact.find(std::string(source)); found != notification_index().exact.end())
        return found->second[notification_locale(locale)];
    const auto key = source_key(source);
    const auto &dictionary = ui_dictionary();
    auto entry = dictionary.find(key);
    if (entry == dictionary.end() || !entry->is_object()) {
        if (auto message = translated_notification(source, locale)) return *message;
        return key;
    }
    auto translated = entry->find(locale);
    if (translated != entry->end() && translated->is_string() && !translated->get_ref<const std::string &>().empty())
        return translated->get<std::string>();
    auto english = entry->find("en");
    return english != entry->end() && english->is_string() ? english->get<std::string>() : key;
}
std::string ui_text(std::string_view source) { return ui_text_for_language(source, ui_language()); }
bool contains_han(std::string_view text) {
    for (auto c : utf32(prose_text(text)))
        if (c >= 0x3400 && c <= 0x9fff) return true;
    return false;
}
bool should_translate_for_ui(std::string_view text) {
    if (ui_language() == "en") return contains_han(text);
    return should_translate(text);
}
namespace {
bool expanded_model_target(std::string_view code) {
    return code == "cs" || code == "sk" || code == "pl" || code == "uk" || code == "zh-Hant";
}
std::string model_source(std::string_view text, std::string_view hint) {
    if (const auto script = script_language(text); script == "Japanese") return "ja";
    else if (script == "Korean") return "ko";
    else if (script == "Cyrillic") {
        const auto characters = utf32(prose_text(text));
        constexpr std::u32string_view ukrainian = U"ІіЇїЄєҐґ";
        constexpr std::u32string_view russian = U"ЫыЭэЪъЁё";
        if (characters.find_first_of(ukrainian) != characters.npos) return "uk";
        if (characters.find_first_of(russian) != characters.npos) return "ru";
        return hint == "uk" ? "uk" : "ru";
    }
    if (contains_han(text)) {
        if (hint == "ja") return "ja";
        return hint == "zh-Hant" || has_traditional_markers(utf32(prose_text(text))) ? "zh-Hant" : "zh-Hans";
    }
    if (hint == "zh-Hans" || hint == "zh-Hant" || hint == "uk") return "en";
    return std::string(hint);
}
}
bool supported_target_language(std::string_view code) {
    return std::ranges::any_of(chat_targets, [code](const ChatTarget &target) { return target.code == code; });
}
std::string target_language_name(std::string_view code) {
    for (const auto &target : chat_targets)
        if (target.code == code) return std::string(target.label);
    throw std::runtime_error("Unsupported chat translation target language");
}
std::string default_target_language() {
    auto locale = lower_ascii(platform::user_locale());
    std::replace(locale.begin(), locale.end(), '_', '-');
    if (locale.starts_with("zh")) return traditional_locale(locale) ? "zh-Hant" : "zh-Hans";
    if (locale.starts_with("pt")) return locale.starts_with("pt-pt") ? "pt-PT" : "pt-BR";
    if (locale.starts_with("en")) return locale.starts_with("en-gb") ? "en-GB" : "en-US";
    auto base = locale.substr(0, locale.find_first_of("-_"));
    if (base == "no" || base == "nn") base = "nb";
    return supported_target_language(base) ? base : "en-US";
}
bool should_translate_for_target(std::string_view text, std::string_view code, bool accept_unknown_latin) {
    if (code == "zh-Hans" || code == "zh-Hant") return should_translate(text);
    if (code == "uk" && !accept_unknown_latin && model_source(text, "en") == "uk") return false;
    size_t ascii_letters = 0, other_letters = 0;
    for (auto c : utf32(prose_text(text))) {
        if (!platform::is_letter(c)) continue;
        if (c < 128) ++ascii_letters;
        else ++other_letters;
    }
    if ((code == "en-US" || code == "en-GB") && !accept_unknown_latin) return other_letters > 0;
    return other_letters > 0 || ascii_letters > 1;
}
std::string local_translation_pair_for_language(std::string_view language, bool incoming,
                                                std::string_view text, std::string_view target) {
    if (incoming) {
        if (language == "en-US" || language == "en-GB" || language == "en") {
            if (contains_han(text)) return "zh-Hans-en";
            throw std::runtime_error("No local model for this source language into English");
        }
        if (expanded_model_target(language)) {
            const auto source = model_source(text, "en");
            if (source == language) throw std::runtime_error("Source and target languages are the same");
            return source + "-" + std::string(language);
        }
        return "en-" + (language == "zh" ? std::string("zh-Hans") : std::string(language));
    }
    const auto *choice = find_output_language(target);
    if (!choice) throw std::runtime_error("No local model for the selected output language");
    const auto destination = choice->model;
    auto source = language == "zh" ? std::string("zh-Hans") :
                  language == "zh-Hans" || language == "zh-Hant" ? std::string(language) :
                  std::string(language.substr(0, language.find('-')));
    if (expanded_model_target(destination) || expanded_model_target(source)) {
        // The reading target is only a hint. Distinct scripts take precedence.
        const auto script = script_language(text);
        const auto hint = source == destination && script.empty() ? "en" : source;
        source = model_source(text, hint);
    }
    if (source == destination) throw std::runtime_error("Source and target languages are the same");
    return source + "-" + std::string(destination);
}
std::string local_translation_pair(bool incoming, std::string_view text, std::string_view target,
                                   std::string_view chat_language) {
    const auto source = chat_language.empty() ? ui_language() : std::string(chat_language);
    return local_translation_pair_for_language(source, incoming, text, target);
}
} // namespace bl
