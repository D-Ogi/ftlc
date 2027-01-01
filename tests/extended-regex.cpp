#include <regex>
#include <string>

static bool rejects(const char* pattern, std::regex_constants::error_type code) {
    try {
        std::regex bad(pattern, std::regex::extended);
        return false;
    } catch (const std::regex_error& e) {
        return e.code() == code;
    }
}

int check() {
    using R = std::regex;
    const auto flags = R::extended | R::icase;
    const R suffix(R"(\\Game(Plus|Demo)?\.exe$)", flags);
    const std::string path("C:\\Games\\gamePLUS.EXE");
    std::smatch m;
    if (!std::regex_search(path, m, suffix) || m.size() != 2 || m.str(1) != "PLUS") return 1;
    if (std::regex_search("C:\\GameXexe", suffix) || std::regex_search("C:\\Game.exe.old", suffix)) return 2;
    if (!std::regex_match("Test-47", R("[[:alpha:]]+-[0-9]{2}", flags))) return 3;
    if (!std::regex_match("\n", R(".", R::extended))) return 4;
    std::cmatch c;
    if (!std::regex_search("baaab", c, R("a|aaa", R::extended)) || c.str() != "aaa" || c.position() != 1) return 5;
    if (!std::regex_search("baaab", c, R("a|aaa")) || c.str() != "a") return 6;
    if (!std::regex_search("baaab", c, R("(a|aaa)", R::extended)) || c.str(1) != "aaa") return 7;
    R no("(a|aaa)", R::extended | R::nosubs);
    if (no.mark_count() || !std::regex_search("aaa", c, no) || c.size() != 1 || c.str() != "aaa") return 8;
    if (std::regex_search("abc", R("^ab", R::extended), std::regex_constants::match_not_bol)) return 9;
    if (!std::regex_search("ab", c, R("a|ab", R::extended), std::regex_constants::match_continuous)
        || c.str() != "ab") return 10;
    if (!rejects("(", std::regex_constants::error_paren)) return 11;
    if (!rejects("[z-a]", std::regex_constants::error_range)) return 12;
    if (!rejects("[[:bogus:]]", std::regex_constants::error_ctype)) return 13;
    if (!rejects("a{,2}", std::regex_constants::error_badbrace)) return 14;
    if (!rejects("a{,}", std::regex_constants::error_badbrace)) return 15;
    if (!rejects("a++", std::regex_constants::error_badrepeat)) return 16;
    if (!rejects(R"(\w)", std::regex_constants::error_escape)) return 17;
    if (!rejects(R"((a)\1)", std::regex_constants::error_escape)) return 18;
    if (!std::regex_search("aa", c, R("(a|aa)(a?)", R::extended))
        || c.str(1) != "aa" || !c[2].matched || !c.str(2).empty()) return 19;
    if (!std::regex_search("aa", c, R("(a|aa)*", R::extended)) || c.str(1) != "a") return 20;
    if (!std::regex_search("aa", c, R("(a|aa)(a?)")) || c.str(1) != "a" || c.str(2) != "a") return 21;
    if (!std::regex_search("aabb", c, R("([ab]{2}){2}", R::extended)) || c.str(1) != "bb") return 22;
    if (!std::regex_search("aa", c, R("((a|aa)(a?))", R::extended)) || c.str(2) != "aa") return 23;
    return 0;
}
int main() {
    try { return check(); }
    catch (const std::regex_error&) { return 100; }
    catch (...) { return 101; }
}
