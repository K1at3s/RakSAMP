#ifndef GAME_CHAT_PAYLOAD_H
#define GAME_CHAT_PAYLOAD_H
#include "GameText.h"
#include "json.hpp"

inline void JsonTextToUtf8(nlohmann::json &value) {
    if(value.is_string()) { std::string &text = value.get_ref<std::string &>(); text = GameChatToUtf8(text.c_str()); }
    else if(value.is_structured()) for(auto &item : value) JsonTextToUtf8(item);
}
// dump() throws on text that is not UTF-8. Every body that can hold a player's words goes through here.
inline std::string JsonBody(const nlohmann::json &body) {
    try { return body.dump(); }
    catch(const nlohmann::json::type_error &) {
        nlohmann::json clean = body; JsonTextToUtf8(clean);
        return clean.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    }
}

inline nlohmann::json BuildGroupChatPayload(const std::string &hwid, const char *author, const char *text) {
    return { {"hwid", hwid}, {"author", GameChatToUtf8(author && author[0] ? author : "Oyuncu")},
        {"text", GameChatToUtf8(text)} };
}
#endif
