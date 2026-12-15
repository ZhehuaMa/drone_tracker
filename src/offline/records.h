#ifndef DRONE_OFFLINE_RECORDS_H
#define DRONE_OFFLINE_RECORDS_H

#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <variant>
#include <vector>

namespace offline {
/** @brief Small typed JSON writer for versioned execution evidence. */
class Json {
public:
    using Object = std::map<std::string, Json>;
    using Array = std::vector<Json>;
    Json() = default;
    Json(std::nullptr_t) {}
    Json(bool value) : value_{value} {}
    Json(const char *value) : value_{std::string{value}} {}
    Json(std::string value) : value_{std::move(value)} {}
    Json(double value) : value_{value} {}
    template<class Integer, std::enable_if_t<std::is_integral_v<Integer>
        && !std::is_same_v<Integer, bool>, int> = 0>
    Json(Integer value) : value_{std::to_string(value)}, number_{true} {}
    Json(std::initializer_list<Object::value_type> values) : value_{Object{values}} {}
    Json(Array value) : value_{std::move(value)} {}
    Json(Object value) : value_{std::move(value)} {}
    Json &operator[](const std::string &name) {
        if (!std::holds_alternative<Object>(value_)) { value_ = Object{}; }
        return std::get<Object>(value_)[name];
    }
    void push(Json value) {
        if (!std::holds_alternative<Array>(value_)) { value_ = Array{}; }
        std::get<Array>(value_).push_back(std::move(value));
    }
    std::string dump() const {
        std::ostringstream output{};
        output << std::setprecision(17);
        if (std::holds_alternative<std::nullptr_t>(value_)) { output << "null"; }
        else if (const auto *value{std::get_if<bool>(&value_)}) { output << (*value ? "true" : "false"); }
        else if (const auto *value{std::get_if<double>(&value_)}) {
            if (std::isfinite(*value)) { output << *value; } else { output << "null"; }
        } else if (const auto *value{std::get_if<std::string>(&value_)}) {
            output << (number_ ? *value : quote(*value));
        } else if (const auto *value{std::get_if<Object>(&value_)}) {
            output << '{';
            bool first{true};
            for (const auto &entry : *value) {
                if (!first) { output << ','; } first = false;
                output << quote(entry.first) << ':' << entry.second.dump();
            }
            output << '}';
        } else {
            output << '[';
            bool first{true};
            for (const auto &entry : std::get<Array>(value_)) {
                if (!first) { output << ','; } first = false;
                output << entry.dump();
            }
            output << ']';
        }
        return output.str();
    }
private:
    static std::string quote(const std::string &value) {
        std::ostringstream output{};
        output << '"';
        for (unsigned char character : value) {
            if (character == '"' || character == '\\') { output << '\\' << character; }
            else if (character < 32) {
                output << "\\u" << std::hex << std::setw(4) << std::setfill('0') << unsigned{character};
            } else { output << character; }
        }
        output << '"';
        return output.str();
    }
    std::variant<std::nullptr_t, bool, double, std::string, Object, Array> value_{nullptr};
    bool number_{};
};

/** @brief Flush and close evidence before atomically publishing a complete record. */
inline void writeRecord(const std::filesystem::path &path, const Json &record) {
    const auto temporary{path.string() + ".partial"};
    std::ofstream output{temporary, std::ios::binary | std::ios::trunc};
    output.exceptions(std::ios::badbit | std::ios::failbit);
    output << record.dump() << '\n';
    output.flush();
    output.close();
    std::filesystem::rename(temporary, path);
}
} // namespace offline
#endif // DRONE_OFFLINE_RECORDS_H
