#include "bianlingo/bergamot.hpp"
#include "bianlingo/localization.hpp"
#include <array>
#include <iostream>
#include <stdexcept>
#include <string>

int main(int argc, char **argv) {
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--czech") {
            for (std::string_view draft : {"你好，朋友。", "Hello, friend."}) {
                auto translated = bl::bergamot_translate(draft, false, "Czech", "cs");
                if (translated.empty() || translated == draft || bl::contains_han(translated))
                    throw std::runtime_error("Offline Czech reply did not produce a translation");
                std::cout << translated << '\n';
            }
            return 0;
        }
        if (argc == 2 && std::string_view(argv[1]) == "--expanded-languages") {
            for (const auto &[code, target] : std::array<std::pair<std::string_view, std::string_view>, 4>{{
                     {"sk", "Slovak"}, {"zh-Hant", "Chinese (Traditional)"},
                     {"pl", "Polish"}, {"uk", "Ukrainian"}}}) {
                const auto incoming = bl::bergamot_translate("There is a book in the library.", true, "", code);
                const auto outgoing = bl::bergamot_translate("图书馆里有一本书。", false, target, code);
                const auto reply_in_english = bl::bergamot_translate(incoming, false, "English", code);
                if (incoming.empty() || incoming == "There is a book in the library." ||
                    outgoing.empty() || outgoing == "图书馆里有一本书。" ||
                    bl::lower_ascii(reply_in_english).find("book") == std::string::npos ||
                    (code == "zh-Hant" && (incoming.find("圖書館") == incoming.npos ||
                                           outgoing.find("圖書館") == outgoing.npos)))
                    throw std::runtime_error("Offline incoming or outgoing translation failed for " + std::string(code));
                std::cout << code << " | " << incoming << " | " << outgoing << " | " << reply_in_english << '\n';
            }
            return 0;
        }
        const auto language = bl::ui_language();
        std::string incoming_text = "Hello, friend.";
        std::string outbound_text = "你好，朋友。";
        std::string outbound_target = "English";
        if (language == "en") {
            incoming_text = "你好，朋友。";
            outbound_text = "Hello, friend.";
            outbound_target = "Chinese";
        } else if (language == "fr") outbound_text = "Bonjour, mon ami.";
        else if (language == "de") outbound_text = "Hallo, mein Freund.";
        else if (language == "es") outbound_text = "Hola, amigo.";
        const auto incoming_result = bl::bergamot_translate(incoming_text, true, "");
        if (incoming_result.empty() || incoming_result == incoming_text)
            throw std::runtime_error("Incoming local translation returned no result");
        const auto outbound_result = bl::bergamot_translate(outbound_text, false, outbound_target);
        if (outbound_result.empty() || outbound_result == outbound_text)
            throw std::runtime_error("Outbound local translation returned no result");
        if (language != "en") {
            const auto protected_link = bl::bergamot_translate("Meet at [[BLG_LINK_1]].", true, "");
            if (protected_link.find("[[BLG_LINK_1]]") == std::string::npos)
                throw std::runtime_error("Chat link placeholder was lost");
        }
        std::cout << "Bergamot app-to-helper translation passed\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
