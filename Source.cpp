#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

// ---------- Исключения ----------

class ini_error : public std::runtime_error {
public:
    explicit ini_error(const std::string& msg) : std::runtime_error(msg) {}
};

class ini_file_error : public ini_error {
public:
    explicit ini_file_error(const std::string& filename)
        : ini_error("Не удалось открыть файл: \"" + filename + "\"") {}
};

class ini_syntax_error : public ini_error {
public:
    ini_syntax_error(const std::string& msg, std::size_t line)
        : ini_error(msg + " (строка " + std::to_string(line) + ")") {}
};

class ini_not_found : public ini_error {
public:
    explicit ini_not_found(const std::string& msg) : ini_error(msg) {}
};

class ini_bad_value : public ini_error {
public:
    ini_bad_value(const std::string& section, const std::string& key,
                  const std::string& raw, std::size_t line)
        : ini_error("Не удалось преобразовать значение \"" + raw +
                    "\" переменной \"" + section + "." + key +
                    "\" в запрошенный тип (строка " + std::to_string(line) + ")") {}
};

// ---------- Вспомогательные функции ----------

namespace detail {

template <class>
inline constexpr bool always_false_v = false;

inline std::string trim(const std::string& s) {
    const std::string ws = " \t\r\n\f\v";
    const auto b = s.find_first_not_of(ws);
    if (b == std::string::npos) return {};
    const auto e = s.find_last_not_of(ws);
    return s.substr(b, e - b + 1);
}

inline std::size_t levenshtein(const std::string& a, const std::string& b) {
    const std::size_t n = a.size(), m = b.size();
    std::vector<std::size_t> prev(m + 1), cur(m + 1);
    for (std::size_t j = 0; j <= m; ++j) prev[j] = j;
    for (std::size_t i = 1; i <= n; ++i) {
        cur[0] = i;
        for (std::size_t j = 1; j <= m; ++j) {
            const std::size_t cost = (a[i - 1] == b[j - 1]) ? 0 : 1;
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1, prev[j - 1] + cost});
        }
        prev.swap(cur);
    }
    return prev[m];
}

inline std::string make_suggestions(const std::string& target,
                                    const std::vector<std::string>& names) {
    std::vector<std::pair<std::size_t, std::string>> scored;
    scored.reserve(names.size());
    for (const auto& n : names) scored.emplace_back(levenshtein(target, n), n);
    std::sort(scored.begin(), scored.end(),
              [](const auto& a, const auto& b) { return a.first < b.first; });

    const std::size_t limit = std::max<std::size_t>(2, target.size() / 2);
    std::string out;
    int count = 0;
    for (const auto& [d, name] : scored) {
        if (d > limit || count == 3) break;
        if (count++) out += ", ";
        out += "\"" + name + "\"";
    }
    if (out.empty()) return {};
    return " Возможно, вы имели в виду: " + out + ".";
}

template <class T>
T convert(const std::string& raw, const std::string& section,
          const std::string& key, std::size_t line) {
    if constexpr (std::is_same_v<T, std::string>) {
        return raw;
    } else if constexpr (std::is_same_v<T, bool>) {
        std::string s = raw;
        std::transform(s.begin(), s.end(), s.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (s == "1" || s == "true"  || s == "yes" || s == "on")  return true;
        if (s == "0" || s == "false" || s == "no"  || s == "off") return false;
        throw ini_bad_value(section, key, raw, line);
    } else if constexpr (std::is_integral_v<T>) {
        if (raw.empty()) throw ini_bad_value(section, key, raw, line);

        if constexpr (std::is_unsigned_v<T>) {
            if (raw[0] == '-') throw ini_bad_value(section, key, raw, line);
            std::size_t pos = 0;
            try {
                const unsigned long long u = std::stoull(raw, &pos);
                if (pos == raw.size()) {
                    if (u <= static_cast<unsigned long long>(std::numeric_limits<T>::max()))
                        return static_cast<T>(u);
                    throw ini_bad_value(section, key, raw, line);
                }
            } catch (const std::out_of_range&) {
                throw ini_bad_value(section, key, raw, line);
            } catch (const std::invalid_argument&) {
                // попробуем ниже как дробную запись целого числа
            }
        } else {
            std::size_t pos = 0;
            try {
                const long long ll = std::stoll(raw, &pos);
                if (pos == raw.size()) {
                    if (ll < static_cast<long long>(std::numeric_limits<T>::min()) ||
                        ll > static_cast<long long>(std::numeric_limits<T>::max()))
                        throw ini_bad_value(section, key, raw, line);
                    return static_cast<T>(ll);
                }
            } catch (const std::out_of_range&) {
                throw ini_bad_value(section, key, raw, line);
            } catch (const std::invalid_argument&) {
                // попробуем ниже как дробную запись целого числа
            }
        }

        try {
            std::size_t pos = 0;
            const double d = std::stod(raw, &pos);
            if (pos == raw.size() && d == std::floor(d) &&
                d >= static_cast<double>(std::numeric_limits<T>::min()) &&
                d <= static_cast<double>(std::numeric_limits<T>::max()))
                return static_cast<T>(d);
        } catch (const std::exception&) {}
        throw ini_bad_value(section, key, raw, line);
    } else if constexpr (std::is_floating_point_v<T>) {
        if (raw.empty()) throw ini_bad_value(section, key, raw, line);
        try {
            std::size_t pos = 0;
            const double d = std::stod(raw, &pos);
            if (pos == raw.size()) return static_cast<T>(d);
        } catch (const std::exception&) {}
        throw ini_bad_value(section, key, raw, line);
    } else {
        static_assert(always_false_v<T>,
                      "get_value поддерживает только арифметические типы и std::string");
    }
}

} // namespace detail

// ---------- Парсер ----------

class ini_parser {
public:
    explicit ini_parser(const std::string& filename) {
        std::ifstream in(filename);
        if (!in) throw ini_file_error(filename);
        parse(in, filename);
    }

    template <class T>
    T get_value(const std::string& path) const {
        const std::size_t dot = path.find('.');
        if (dot == std::string::npos)
            throw ini_error("Неверный формат запроса \"" + path +
                            "\": ожидается \"секция.переменная\"");

        const std::string section = detail::trim(path.substr(0, dot));
        const std::string key     = detail::trim(path.substr(dot + 1));
        if (section.empty() || key.empty())
            throw ini_error("Неверный формат запроса \"" + path +
                            "\": пустое имя секции или переменной");

        auto sec_it = sections_.find(section);
        if (sec_it == sections_.end()) {
            std::vector<std::string> names;
            names.reserve(sections_.size());
            for (const auto& [name, vars] : sections_) names.push_back(name);
            throw ini_not_found("Секция \"" + section + "\" не найдена." +
                                detail::make_suggestions(section, names));
        }

        auto key_it = sec_it->second.find(key);
        if (key_it == sec_it->second.end()) {
            std::vector<std::string> keys;
            keys.reserve(sec_it->second.size());
            for (const auto& [k, entry] : sec_it->second) keys.push_back(k);
            throw ini_not_found("Переменная \"" + key +
                                "\" не найдена в секции \"" + section + "\"." +
                                detail::make_suggestions(key, keys));
        }

        return detail::convert<T>(key_it->second.value, section, key,
                                  key_it->second.line);
    }

private:
    struct Entry {
        std::string value;
        std::size_t line = 0;
    };

    std::unordered_map<std::string, std::unordered_map<std::string, Entry>> sections_;

    void parse(std::istream& in, const std::string& filename) {
        std::string line;
        std::size_t n = 0;
        std::string current;

        while (std::getline(in, line)) {
            ++n;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (n == 1 && line.size() >= 3 &&
                static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB &&
                static_cast<unsigned char>(line[2]) == 0xBF)
                line.erase(0, 3);

            std::string s = detail::trim(line);
            if (s.empty()) continue;
            if (s[0] == ';') continue;

            if (s[0] == '[') {
                const std::size_t close = s.find(']');
                if (close == std::string::npos)
                    throw ini_syntax_error("Не найдена закрывающая скобка в имени секции", n);
                if (!detail::trim(s.substr(close + 1)).empty())
                    throw ini_syntax_error("Лишний текст после ']' в имени секции", n);
                const std::string name = detail::trim(s.substr(1, close - 1));
                if (name.empty())
                    throw ini_syntax_error("Пустое имя секции", n);
                current = name;
                sections_.try_emplace(current);
                continue;
            }

            const std::size_t eq = s.find('=');
            if (eq == std::string::npos)
                throw ini_syntax_error("Строка не является ни секцией, ни комментарием, "
                                       "ни записью вида \"ключ = значение\"", n);

            const std::string key = detail::trim(s.substr(0, eq));
            if (key.empty())
                throw ini_syntax_error("Пустое имя переменной", n);

            std::string value = detail::trim(s.substr(eq + 1));
            const std::size_t semi = value.find(';');
            if (semi != std::string::npos) value = detail::trim(value.substr(0, semi));

            if (current.empty())
                throw ini_syntax_error("Переменная встречена до объявления секции", n);

            sections_[current][key] = Entry{value, n};
        }

        if (in.bad())
            throw ini_error("Ошибка чтения файла \"" + filename + "\"");
    }
};
