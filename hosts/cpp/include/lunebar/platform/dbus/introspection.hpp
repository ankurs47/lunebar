#pragma once

#include <expected>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lunebar::platform::dbus {

/// One interface of an `Introspect` reply: what a call or a write must send.
class Interface {
public:
    struct Property {
        std::string signature;
        bool writable = false;
    };

    /// The interface `name` of `xml`: none if it has no such interface, a message if the XML is not
    /// XML.
    [[nodiscard]] static std::expected<std::optional<Interface>, std::string>
    parse(std::string_view xml, std::string_view name);

    /// The signatures of a method's arguments, in order; none for a method it does not have.
    [[nodiscard]] const std::vector<std::string>* inputs(const std::string& method) const;
    [[nodiscard]] const Property* property(const std::string& name) const;

private:
    std::map<std::string, std::vector<std::string>> methods_;
    std::map<std::string, Property> properties_;
};

} // namespace lunebar::platform::dbus
