// SPDX-License-Identifier: GPL-2.0-or-later
#include "host/file_chooser.h"
#include <atomic>
#include <filesystem>
#include <functional>
#include <gio/gio.h>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace neo3x
{

namespace
{

constexpr const char *Portal = "org.freedesktop.portal.Desktop", *PortalObject = "/org/freedesktop/portal/desktop";

struct Free
{
    void operator()(GError *error) const { g_error_free(error); }
    void operator()(GVariant *value) const { g_variant_unref(value); }
    void operator()(GDBusConnection *bus) const { g_object_unref(bus); }
    void operator()(GMainLoop *loop) const { g_main_loop_unref(loop); }
    void operator()(GMainContext *context) const { g_main_context_unref(context); }
    void operator()(char *text) const { g_free(text); }
};
template <typename T> using Owned = std::unique_ptr<T, Free>;

struct Conversation
{
    Owned<GMainLoop> loop;
    std::vector<std::filesystem::path> files;
};

// The portal's signal: 0 and what was chosen, or another number if nothing was
void TakeAnswer(GDBusConnection *, const char *, const char *, const char *, const char *, GVariant *parameters, void *data)
{
    auto &conversation = *static_cast<Conversation *>(data);
    guint32 result = 1;
    GVariant *details = nullptr;
    g_variant_get(parameters, "(u@a{sv})", &result, &details);
    const Owned<GVariant> owned(details);
    const Owned<GVariant> uris(result ? nullptr : g_variant_lookup_value(details, "uris", G_VARIANT_TYPE_STRING_ARRAY));
    for (gsize i = 0; uris && i < g_variant_n_children(uris.get()); ++i)
    {
        const char *uri = nullptr;
        g_variant_get_child(uris.get(), i, "&s", &uri);
        if (const Owned<char> file(g_filename_from_uri(uri, nullptr, nullptr)); file)
            conversation.files.emplace_back(file.get());
    }
    g_main_loop_quit(conversation.loop.get());
}

// "*.iso" -> "*.[iI][sS][oO]"
std::string InAnyCase(const std::string &pattern)
{
    std::string result;
    for (const char c : pattern)
        result += g_ascii_isalpha(c) ? std::string({'[', g_ascii_tolower(c), g_ascii_toupper(c), ']'}) : std::string(1, c);
    return result;
}

GVariant *Options(const FileQuestion &question, const std::string &token)
{
    GVariantBuilder options;
    g_variant_builder_init(&options, G_VARIANT_TYPE_VARDICT);
    g_variant_builder_add(&options, "{sv}", "handle_token", g_variant_new_string(token.c_str()));
    g_variant_builder_add(&options, "{sv}", question.folder ? "directory" : "multiple", g_variant_new_boolean(TRUE));
    if (!question.folder)
    {
        GVariantBuilder filters;
        g_variant_builder_init(&filters, G_VARIANT_TYPE("a(sa(us))"));
        const auto add = [&](const char *name, const std::vector<std::string> &patterns) {
            GVariantBuilder globs;
            g_variant_builder_init(&globs, G_VARIANT_TYPE("a(us)"));
            for (const std::string &pattern : patterns)
                g_variant_builder_add(&globs, "(us)", 0U, InAnyCase(pattern).c_str());
            g_variant_builder_add(&filters, "(sa(us))", name, &globs);
        };
        add(question.kind.c_str(), question.patterns);
        add("All files", {"*"});
        g_variant_builder_add(&options, "{sv}", "filters", g_variant_builder_end(&filters));
    }
    return g_variant_builder_end(&options);
}

// Waits for the user. The error, or nothing
std::string Ask(const FileQuestion &question, Conversation &conversation)
{
    static std::atomic<unsigned> questions = 0;
    GError *failed = nullptr;
    const auto reason = [&] { return std::string(Owned<GError>(failed)->message); };
    const Owned<char> address(g_dbus_address_get_for_bus_sync(G_BUS_TYPE_SESSION, nullptr, &failed));
    if (!address)
        return reason();
    // A connection of its own, whose signals come to this thread
    const Owned<GDBusConnection> bus(g_dbus_connection_new_for_address_sync(
        address.get(), GDBusConnectionFlags(G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION), nullptr, nullptr, &failed));
    if (!bus)
        return reason();
    // Where the answer comes from is known before the question, so that it cannot be missed.
    const std::string token = "neo3x_" + std::to_string(++questions);
    std::string sender = g_dbus_connection_get_unique_name(bus.get()) + 1;
    for (char &c : sender)
        c = c == '.' ? '_' : c;
    const std::string request = std::string(PortalObject) + "/request/" + sender + "/" + token;
    g_dbus_connection_signal_subscribe(bus.get(), Portal, "org.freedesktop.portal.Request", "Response", request.c_str(), nullptr, G_DBUS_SIGNAL_FLAGS_NO_MATCH_RULE,
                                       TakeAnswer, &conversation, nullptr);
    const std::string rule = "type='signal',interface='org.freedesktop.portal.Request',path='" + request + "'";
    const Owned<GVariant> matched(g_dbus_connection_call_sync(bus.get(), "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "AddMatch",
                                                              g_variant_new("(s)", rule.c_str()), nullptr, G_DBUS_CALL_FLAGS_NONE, -1, nullptr, &failed));
    if (!matched)
        return reason();
    const Owned<GVariant> asked(g_dbus_connection_call_sync(bus.get(), Portal, PortalObject, "org.freedesktop.portal.FileChooser", "OpenFile",
                                                            g_variant_new("(ss@a{sv})", "", question.title.c_str(), Options(question, token)), nullptr,
                                                            G_DBUS_CALL_FLAGS_NONE, -1, nullptr, &failed));
    if (!asked)
        return reason();
    g_main_loop_run(conversation.loop.get());
    g_dbus_connection_close_sync(bus.get(), nullptr, nullptr);
    return "";
}

} // namespace

void AskForFiles(const FileQuestion &question, const std::function<void(const std::vector<std::filesystem::path> &files, const std::string &error)> &answer)
{
    std::thread([question, answer] {
        const Owned<GMainContext> context(g_main_context_new());
        g_main_context_push_thread_default(context.get());
        Conversation conversation;
        conversation.loop.reset(g_main_loop_new(context.get(), FALSE));
        const std::string error = Ask(question, conversation);
        g_main_context_pop_thread_default(context.get());
        answer(conversation.files, error);
    }).detach();
}

} // namespace neo3x
