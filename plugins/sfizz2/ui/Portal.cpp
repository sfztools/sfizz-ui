// SPDX-License-Identifier: BSD-2-Clause

// This code is part of the sfizz library and is licensed under a BSD 2-clause
// license. You should have receive a LICENSE.md file along with the code.
// If not, contact the sfizz maintainers at https://github.com/sfztools/sfizz

// Documentation of the portal:
// https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.FileChooser.html

#include "Portal.h"
#include <X11/Xlib.h>
#include <dbus/dbus.h>
#include <dlfcn.h>
#include <unistd.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace sfizz2 {

namespace {

    constexpr const char* kService = "org.freedesktop.portal.Desktop";
    constexpr const char* kPath = "/org/freedesktop/portal/desktop";
    constexpr const char* kRequestInterface = "org.freedesktop.portal.Request";

    /// Without a bus, libdbus would start one
    bool hasSessionBus()
    {
        const char* folder = std::getenv("XDG_RUNTIME_DIR");
        return std::getenv("DBUS_SESSION_BUS_ADDRESS") || (folder && access((std::string(folder) + "/bus").c_str(), F_OK) == 0);
    }

    /// The functions of libdbus
    struct Dbus {
#define SFIZZ2_DBUS_FUNCTIONS(F)              \
    F(dbus_bus_add_match)                     \
    F(dbus_bus_get_private)                   \
    F(dbus_bus_get_unique_name)               \
    F(dbus_connection_close)                  \
    F(dbus_connection_flush)                  \
    F(dbus_connection_pop_message)            \
    F(dbus_connection_read_write)             \
    F(dbus_connection_send)                   \
    F(dbus_connection_set_exit_on_disconnect) \
    F(dbus_connection_unref)                  \
    F(dbus_message_get_reply_serial)          \
    F(dbus_message_get_type)                  \
    F(dbus_message_has_path)                  \
    F(dbus_message_is_signal)                 \
    F(dbus_message_iter_append_basic)         \
    F(dbus_message_iter_append_fixed_array)   \
    F(dbus_message_iter_close_container)      \
    F(dbus_message_iter_get_arg_type)         \
    F(dbus_message_iter_get_basic)            \
    F(dbus_message_iter_init)                 \
    F(dbus_message_iter_init_append)          \
    F(dbus_message_iter_next)                 \
    F(dbus_message_iter_open_container)       \
    F(dbus_message_iter_recurse)              \
    F(dbus_message_new_method_call)           \
    F(dbus_message_unref)                     \
    F(dbus_threads_init_default)

#define SFIZZ2_DECLARE(name) decltype(&::name) name = nullptr;
        SFIZZ2_DBUS_FUNCTIONS(SFIZZ2_DECLARE)
#undef SFIZZ2_DECLARE
        bool loaded = false;

        Dbus()
        {
            void* library = dlopen("libdbus-1.so.3", RTLD_NOW | RTLD_LOCAL); // stays loaded
            if (!library)
                return;
            loaded = true;
#define SFIZZ2_LOAD(name)                                           \
    name = reinterpret_cast<decltype(name)>(dlsym(library, #name)); \
    loaded = loaded && name;
            SFIZZ2_DBUS_FUNCTIONS(SFIZZ2_LOAD)
#undef SFIZZ2_LOAD
            loaded = loaded && this->dbus_threads_init_default();
        }
    };

    const Dbus& dbus()
    {
        static const Dbus instance;
        return instance;
    }

    /// Writes the arguments of a message
    class Writer {
    public:
        explicit Writer(DBusMessage* message) { dbus().dbus_message_iter_init_append(message, &iter_); }

        void string(const std::string& text)
        {
            const char* data = text.c_str();
            dbus().dbus_message_iter_append_basic(&iter_, DBUS_TYPE_STRING, &data);
        }
        void number(uint32_t value) { dbus().dbus_message_iter_append_basic(&iter_, DBUS_TYPE_UINT32, &value); }
        void boolean(bool value)
        {
            const dbus_bool_t data = value;
            dbus().dbus_message_iter_append_basic(&iter_, DBUS_TYPE_BOOLEAN, &data);
        }
        /// Null-terminated, as the portal wants the paths
        void bytes(const std::string& text)
        {
            container(DBUS_TYPE_ARRAY, "y", [&](Writer& array) {
                const char* data = text.c_str();
                dbus().dbus_message_iter_append_fixed_array(&array.iter_, DBUS_TYPE_BYTE, &data, static_cast<int>(text.size()) + 1);
            });
        }
        template <class F>
        void container(int type, const char* signature, F&& write)
        {
            Writer inside;
            dbus().dbus_message_iter_open_container(&iter_, type, signature, &inside.iter_);
            write(inside);
            dbus().dbus_message_iter_close_container(&iter_, &inside.iter_);
        }
        template <class F>
        void option(const char* name, const char* signature, F&& write)
        {
            container(DBUS_TYPE_DICT_ENTRY, nullptr, [&](Writer& entry) {
                entry.string(name);
                entry.container(DBUS_TYPE_VARIANT, signature, write);
            });
        }

    private:
        Writer() = default;
        DBusMessageIter iter_ {};
    };

    void addFilters(Writer& options, const std::string& extension)
    {
        std::string upper = extension;
        std::transform(upper.begin(), upper.end(), upper.begin(), [](char c) { return c >= 'a' && c <= 'z' ? static_cast<char>(c - 32) : c; });
        const auto filter = [](Writer& filters, const std::string& name, const std::vector<std::string>& patterns) {
            filters.container(DBUS_TYPE_STRUCT, nullptr, [&](Writer& item) {
                item.string(name);
                item.container(DBUS_TYPE_ARRAY, "(us)", [&](Writer& list) {
                    for (const std::string& pattern : patterns) {
                        list.container(DBUS_TYPE_STRUCT, nullptr, [&](Writer& entry) {
                            entry.number(0); // a pattern, not a MIME type
                            entry.string(pattern);
                        });
                    }
                });
            });
        };
        options.option("filters", "a(sa(us))", [&](Writer& value) {
            value.container(DBUS_TYPE_ARRAY, "(sa(us))", [&](Writer& filters) {
                filter(filters, "*." + extension, { "*." + extension, "*." + upper });
                filter(filters, "*", { "*" });
            });
        });
    }

    /// Path of a file:// URI, or nothing
    std::string pathOfUri(const std::string& uri)
    {
        constexpr const char* scheme = "file://";
        if (uri.compare(0, std::strlen(scheme), scheme) != 0)
            return {};
        std::string path;
        for (size_t i = uri.find('/', std::strlen(scheme)); i < uri.size(); ++i) {
            if (uri[i] == '%' && i + 2 < uri.size()) {
                path.push_back(static_cast<char>(std::strtol(uri.substr(i + 1, 2).c_str(), nullptr, 16)));
                i += 2;
            } else {
                path.push_back(uri[i]);
            }
        }
        return path;
    }

    /// Path in the arguments of a response: the result, and a dictionary with an
    /// array "uris". Nothing if the user cancelled.
    std::string readResponse(DBusMessageIter* iter)
    {
        const auto typeOf = [](DBusMessageIter& i) { return dbus().dbus_message_iter_get_arg_type(&i); };
        dbus_uint32_t result = 1;
        if (typeOf(*iter) != DBUS_TYPE_UINT32)
            return {};
        dbus().dbus_message_iter_get_basic(iter, &result);
        if (result != 0 || !dbus().dbus_message_iter_next(iter) || typeOf(*iter) != DBUS_TYPE_ARRAY)
            return {};

        DBusMessageIter entries;
        for (dbus().dbus_message_iter_recurse(iter, &entries); typeOf(entries) == DBUS_TYPE_DICT_ENTRY; dbus().dbus_message_iter_next(&entries)) {
            DBusMessageIter entry, variant, uris;
            const char* key = "";
            dbus().dbus_message_iter_recurse(&entries, &entry);
            dbus().dbus_message_iter_get_basic(&entry, &key);
            if (std::strcmp(key, "uris") || !dbus().dbus_message_iter_next(&entry))
                continue;
            dbus().dbus_message_iter_recurse(&entry, &variant);
            if (typeOf(variant) != DBUS_TYPE_ARRAY)
                continue;
            dbus().dbus_message_iter_recurse(&variant, &uris);
            if (typeOf(uris) != DBUS_TYPE_STRING)
                continue;
            const char* uri = "";
            dbus().dbus_message_iter_get_basic(&uris, &uri);
            return pathOfUri(uri);
        }
        return {};
    }

    /// Identifier of the window of the host, over which to show the dialog
    std::string parentWindow(void* window)
    {
        Display* display = window ? XOpenDisplay(nullptr) : nullptr;
        if (!display)
            return {};
        // The window manager sets this property on the windows of applications
        const Atom managed = XInternAtom(display, "WM_STATE", False);
        std::string result;
        auto current = static_cast<Window>(reinterpret_cast<uintptr_t>(window));
        while (current && result.empty()) {
            Atom type = None;
            int format = 0;
            unsigned long count = 0, remaining = 0;
            unsigned char* data = nullptr;
            XGetWindowProperty(display, current, managed, 0, 0, False, AnyPropertyType, &type, &format, &count, &remaining, &data);
            if (data)
                XFree(data);
            if (type != None) {
                char text[32];
                std::snprintf(text, sizeof(text), "x11:%lx", current);
                result = text;
                break;
            }
            Window root = 0, parent = 0;
            Window* children = nullptr;
            unsigned int numChildren = 0;
            if (!XQueryTree(display, current, &root, &parent, &children, &numChildren))
                break;
            if (children)
                XFree(children);
            current = parent == root ? 0 : parent;
        }
        XCloseDisplay(display);
        return result;
    }

} // namespace

struct PortalDialog::Impl {
    DBusConnection* connection = nullptr;
    std::string handle; // path of the request
    dbus_uint32_t serial = 0;
    bool shown = false;

    ~Impl()
    {
        if (!connection)
            return;
        if (shown)
            call(handle, kRequestInterface, "Close", [](Writer&) {});
        dbus().dbus_connection_flush(connection);
        dbus().dbus_connection_close(connection);
        dbus().dbus_connection_unref(connection);
    }

    template <class F>
    dbus_uint32_t call(const std::string& path, const char* interface, const char* method, F&& writeArguments)
    {
        DBusMessage* message = dbus().dbus_message_new_method_call(kService, path.c_str(), interface, method);
        if (!message)
            return 0;
        Writer arguments(message);
        writeArguments(arguments);
        dbus_uint32_t result = 0;
        dbus().dbus_connection_send(connection, message, &result);
        dbus().dbus_message_unref(message);
        return result;
    }

    void addMatch()
    {
        const std::string rule = std::string("type='signal',interface='") + kRequestInterface + "',member='Response',path='" + handle + "'";
        dbus().dbus_bus_add_match(connection, rule.c_str(), nullptr);
    }
};

PortalDialog::PortalDialog(const FileDialog::Request& request)
    : impl_(std::make_unique<Impl>())
{
    if (!hasSessionBus() || !dbus().loaded)
        return;
    impl_->connection = dbus().dbus_bus_get_private(DBUS_BUS_SESSION, nullptr);
    if (!impl_->connection)
        return;
    dbus().dbus_connection_set_exit_on_disconnect(impl_->connection, FALSE);

    static std::atomic<unsigned> counter { 0 };
    const std::string token = "sfizz" + std::to_string(++counter);
    std::string sender = dbus().dbus_bus_get_unique_name(impl_->connection) + 1; // without the colon
    std::replace(sender.begin(), sender.end(), '.', '_');
    // Listen before asking, to not miss the answer
    impl_->handle = std::string(kPath) + "/request/" + sender + "/" + token;
    impl_->addMatch();

    const bool save = request.kind == FileDialog::Kind::Save;
    impl_->serial = impl_->call(kPath, "org.freedesktop.portal.FileChooser", save ? "SaveFile" : "OpenFile", [&](Writer& arguments) {
        arguments.string(parentWindow(request.window));
        arguments.string(request.title);
        arguments.container(DBUS_TYPE_ARRAY, "{sv}", [&](Writer& options) {
            options.option("handle_token", "s", [&](Writer& value) { value.string(token); });
            if (request.kind == FileDialog::Kind::Folder)
                options.option("directory", "b", [](Writer& value) { value.boolean(true); });
            else
                addFilters(options, request.extension);
            if (!request.folder.empty())
                options.option("current_folder", "ay", [&](Writer& value) { value.bytes(request.folder); });
        });
    });
}

PortalDialog::~PortalDialog() = default;

PortalDialog::State PortalDialog::update()
{
    if (!impl_->connection || impl_->serial == 0)
        return State::Unavailable;

    if (!dbus().dbus_connection_read_write(impl_->connection, 0))
        return impl_->shown ? State::Closed : State::Unavailable; // disconnected

    State state = State::Open;
    while (DBusMessage* message = state == State::Open ? dbus().dbus_connection_pop_message(impl_->connection) : nullptr) {
        DBusMessageIter iter;
        const bool hasArguments = dbus().dbus_message_iter_init(message, &iter);
        const int type = dbus().dbus_message_get_type(message);
        if (dbus().dbus_message_get_reply_serial(message) == impl_->serial) {
            if (type == DBUS_MESSAGE_TYPE_ERROR) {
                state = State::Unavailable;
            } else if (type == DBUS_MESSAGE_TYPE_METHOD_RETURN) {
                impl_->shown = true;
                // Before version 0.9, the portal chose the path by itself
                if (hasArguments && dbus().dbus_message_iter_get_arg_type(&iter) == DBUS_TYPE_OBJECT_PATH) {
                    const char* handle = nullptr;
                    dbus().dbus_message_iter_get_basic(&iter, &handle);
                    if (impl_->handle != handle) {
                        impl_->handle = handle;
                        impl_->addMatch();
                    }
                }
            }
        } else if (dbus().dbus_message_is_signal(message, kRequestInterface, "Response")
            && dbus().dbus_message_has_path(message, impl_->handle.c_str())) {
            state = State::Closed;
            impl_->shown = false;
            path_ = hasArguments ? readResponse(&iter) : "";
        }
        dbus().dbus_message_unref(message);
    }
    return state;
}

} // namespace sfizz2
