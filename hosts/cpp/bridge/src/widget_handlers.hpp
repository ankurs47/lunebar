#pragma once

#include "lunebar/bridge/bridge.hpp"
#include "lunebar/contract/generated/host_bindings.hpp"
#include "lunebar/ui/property_binder.hpp"

#include "picture_loader.hpp"

typedef struct _GtkWidget GtkWidget;

namespace Gtk {
class Widget;
}

namespace lunebar::bridge {

/// The `widgets` host functions: widgets by handle, their properties, classes and children.
class WidgetHandlers final : public contract::bindings::widgets::Handlers {
public:
    explicit WidgetHandlers(Bridge& bridge);

    contract::Value widget(std::string type) override;
    contract::Value set(std::uint32_t widget, std::string property,
                        const contract::Value& value) override;
    contract::Value get(std::uint32_t widget, std::string property) override;
    contract::Value classes(std::uint32_t widget, std::vector<std::string> add,
                            std::vector<std::string> remove) override;
    contract::Value place(std::uint32_t parent, std::uint32_t child, std::uint32_t after) override;
    contract::Value remove(std::uint32_t parent, std::uint32_t child) override;
    contract::Value invoke(std::uint32_t widget, std::string method,
                           std::span<const contract::Value> args) override;
    contract::Value emit(std::uint32_t widget, std::string event,
                         const contract::Value& value) override;
    contract::Value inspect(std::uint32_t widget) override;
    std::unique_ptr<contract::Resource> connect(std::uint32_t widget, std::string event,
                                                contract::bindings::EventEmitter events) override;

private:
    /// The widget under `id`; null when there is none (an owner may free its widgets before a
    /// container forgets them).
    [[nodiscard]] GtkWidget* find(std::uint32_t id) const;
    /// As `find`, but a missing widget is a TypeError.
    [[nodiscard]] GtkWidget* require(std::uint32_t id) const;
    /// The same widget's gtkmm wrapper, held by its handle.
    [[nodiscard]] Gtk::Widget& require_wrapper(std::uint32_t id) const;

    Bridge& bridge_;
    ui::PropertyBinder properties_;
    PictureLoader pictures_;
};

} // namespace lunebar::bridge
