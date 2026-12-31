// SPDX-License-Identifier: GPL-2.0-or-later
// The bar below Windows' screen, the font for it, and the desktop's dialog for files.
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <gio/gio.h>
#include <memory>
#include <mutex>
#include <stdlib.h>
#include <string>
#include <vector>
#include "check.h"
#include "cpu/bytes.h"
#include "dos/files.h"
#include "host/canvas.h"
#include "host/disks.h"
#include "host/file_chooser.h"
#include "host/status_bar.h"

using namespace neo3x;

namespace
{

constexpr int Across = 640, Below = 480, FontHeight = 10;

// A .FON file with letters from the blank to FFh, as Microsoft describes it. Each is 9
// pixels wide, with one at its left and one at its right edge in the first row.
std::vector<uint8_t> SomeFont()
{
    constexpr size_t Header = 0x40, Resources = Header + 0x40, Font = 0x200, Letters = 256 - ' ', Table = Font + 118, Bits = Table + Letters * 4;
    std::vector<uint8_t> file(Bits + size_t(2) * FontHeight);
    const auto word = [&](size_t at, unsigned value) { Store16(&file[at], uint16_t(value)); };
    word(0x3c, Header);
    word(Header + 0x24, Resources - Header);
    word(Resources, 4);          // places are in units of 16 bytes
    word(Resources + 2, 0x8007); // another resource before it
    word(Resources + 4, 1);
    word(Resources + 22, 0x8008);
    word(Resources + 24, 1);
    word(Resources + 30, Font >> 4);
    word(Font, 0x200);
    word(Font + 88, FontHeight);
    file[Font + 95] = ' ';
    file[Font + 96] = 0xff;
    for (size_t letter = 0; letter < Letters; ++letter)
    {
        word(Table + letter * 4, 9);
        word(Table + letter * 4 + 2, Bits - Font);
    }
    file[Bits] = 0x80;              // the first pixel
    file[Bits + FontHeight] = 0x80; // the ninth, which begins the next column of bytes
    return file;
}

uint32_t PixelOf(const Canvas &canvas, int x, int y) { return canvas.Pixels()[y * canvas.Width() + x]; }

void AFontOfWindowsIsRead()
{
    const RasterFont font(SomeFont());
    EQUAL(font.Height(), FontHeight);
    EQUAL(font.Width("abc"), 27);
    CHECK(font.HasPixel('a', 0, 0) && font.HasPixel('a', 8, 0));
    CHECK(!font.HasPixel('a', 1, 0) && !font.HasPixel('a', 8, 1));
    Canvas canvas(30, 12, Canvas::White);
    canvas.Text(2, 1, "ab", font, Canvas::Black);
    for (const int x : {2, 10, 11, 19})
        EQUAL(PixelOf(canvas, x, 1), uint32_t(Canvas::Black));
    EQUAL(PixelOf(canvas, 3, 1), uint32_t(Canvas::White));
    canvas.Text(25, 8, "ab", font, Canvas::Black); // what is outside is left out

    // Whatever a file is cut off or changed to, it is a font without letters, or a whole one.
    const std::vector<uint8_t> whole = SomeFont();
    for (size_t size = 0; size < whole.size(); size += 7)
        CHECK(RasterFont(std::vector<uint8_t>(whole.begin(), whole.begin() + ptrdiff_t(size))).IsEmpty());
    for (size_t at = 0; at < whole.size(); ++at)
    {
        std::vector<uint8_t> changed = whole;
        changed[at] = 0xff;
        canvas.Text(0, 0, "a\xff", RasterFont(changed), Canvas::Black);
    }
}

void NamesOfLinuxInLettersOfWindows()
{
    const RasterFont font(SomeFont());
    EQUAL(ToWindowsText("Disco 1.img"), "Disco 1.img");
    EQUAL(ToWindowsText("Espa\xc3\xb1ol"), "Espa\xf1ol");
    EQUAL(ToWindowsText("\xe6\x97\xa5\x01\xc3"), "???");
    EQUAL(Shortened("abcdef", font, 54), "abcdef");
    EQUAL(Shortened("abcdef", font, 53), "ab...");
}

struct Bar
{
    std::filesystem::path folder;
    std::shared_ptr<Disks> disks = std::make_shared<Disks>();
    std::vector<std::string> wishes;
    std::unique_ptr<StatusBar> bar;
    std::unique_ptr<Files> files;

    explicit Bar(int count)
    {
        std::string name = (std::filesystem::temp_directory_path() / "neo3x-bar-XXXXXX").string();
        CHECK(mkdtemp(name.data()));
        folder = name;
        std::vector<std::filesystem::path> paths;
        for (int i = 1; i <= count; ++i)
        {
            paths.push_back(folder / ("d" + std::to_string(i)));
            std::filesystem::create_directory(paths.back());
        }
        files = std::make_unique<Files>(folder);
        disks->ConnectTo(*files);
        std::string error;
        CHECK(disks->Add(Files::Kind::Floppy, paths, error));
        bar = std::make_unique<StatusBar>(disks, RasterFont(SomeFont()), Across, Below);
        bar->on_choose = [this](Files::Kind kind, bool one) { wishes.push_back(std::string(kind == Files::Kind::Floppy ? "floppy" : "CD") + (one ? " folder" : " images")); };
        disks->Notify([this] { bar->Update(); });
    }
    ~Bar() { std::filesystem::remove_all(folder); }
    Bar(const Bar &) = delete;
    Bar &operator=(const Bar &) = delete;

    void Open(int x = 10) const
    {
        CHECK(bar->Click(x, Below + 10));
        CHECK(bar->IsOpen());
    }
    // A line of the open list, counted from its lower end, where all have the same height
    void ClickFromBelow(int line, int lines_between) const
    {
        const Rectangle &list = bar->ListPlace();
        CHECK(bar->Click(list.x + 30, list.y + list.height - 1 - line * 18 - lines_between * 7 - 9));
    }
};

void TheBarChangesTheDisk()
{
    const Bar one(3);
    EQUAL(one.disks->Title(), "A: d1 (1 of 3)");
    CHECK(one.bar->Covers(0, Below) && !one.bar->Covers(0, Below - 1));
    one.Open();
    const Rectangle list = one.bar->ListPlace();
    EQUAL(list.y + list.height, Below);
    CHECK(one.bar->Covers(list.x, list.y) && !one.bar->Covers(list.x, list.y - 1));
    CHECK(one.bar->Point(list.x + 30, list.y + 1 + 18 + 9)); // the second one is shown as pointed at
    EQUAL(PixelOf(one.bar->DrawList(), 2, 1 + 18 + 1), uint32_t(Canvas::Highlight));
    CHECK(!one.bar->Point(list.x + 31, list.y + 1 + 18 + 9));
    CHECK(one.bar->Click(list.x + 30, list.y + 1 + 18 + 9));
    CHECK(!one.bar->IsOpen());
    EQUAL(one.disks->Title(), "A: d2 (2 of 3)");
    one.Open();
    one.ClickFromBelow(0, 0);
    EQUAL(one.disks->Title(), "");
    one.Open(); // without "Take it out" now
    one.ClickFromBelow(0, 0);
    one.Open();
    one.ClickFromBelow(1, 0);
    CHECK(one.wishes == (std::vector<std::string>{"floppy folder", "floppy images"}));
}

void ClicksBesideTheListCloseIt()
{
    const Bar one(1);
    CHECK(!one.bar->Click(300, 200)); // for Windows
    one.Open();
    CHECK(one.bar->Click(600, 200)); // closes it, and is not for Windows
    CHECK(!one.bar->IsOpen());
    one.Open();
    CHECK(one.bar->Click(10, Below + 10)); // the same button again
    CHECK(!one.bar->IsOpen());
    CHECK(one.bar->Click(Across - 1, Below + 10)); // an empty place
    CHECK(!one.bar->IsOpen());
}

void ManyDisksFitOnTheScreen()
{
    const Bar one(60);
    CHECK(one.disks->PutIn('A', 40));
    one.Open();
    CHECK(one.bar->ListPlace().y >= 0);
    CHECK(!one.disks->PutIn('A', 60));
    CHECK(!one.disks->PutIn('C', 0));
}

// --- the dialog: in place of the desktop, a portal that answers at once

struct FakePortal
{
    std::string title, options;
    bool gives_up = false;

    static void Serve(GDBusConnection *bus, const char *sender, const char *, const char *, const char *, GVariant *arguments, GDBusMethodInvocation *call, void *data)
    {
        auto &portal = *static_cast<FakePortal *>(data);
        const char *title = nullptr, *token = nullptr;
        GVariant *options = nullptr;
        g_variant_get(arguments, "(&s&s@a{sv})", nullptr, &title, &options);
        portal.title = title;
        char *const printed = g_variant_print(options, FALSE);
        portal.options = printed;
        g_free(printed);
        CHECK(g_variant_lookup(options, "handle_token", "&s", &token));
        std::string name = sender + 1;
        for (char &c : name)
            c = c == '.' ? '_' : c;
        const std::string request = "/org/freedesktop/portal/desktop/request/" + name + "/" + token;
        g_dbus_method_invocation_return_value(call, g_variant_new("(o)", request.c_str()));
        const char *const uris[] = {"file:///home/me/Disk%201.img", "file:///home/me/Disk%202.img", nullptr};
        GVariantBuilder results;
        g_variant_builder_init(&results, G_VARIANT_TYPE_VARDICT);
        if (!portal.gives_up)
            g_variant_builder_add(&results, "{sv}", "uris", g_variant_new_strv(uris, -1));
        g_dbus_connection_emit_signal(bus, sender, request.c_str(), "org.freedesktop.portal.Request", "Response",
                                      g_variant_new("(u@a{sv})", portal.gives_up ? 1U : 0U, g_variant_builder_end(&results)), nullptr);
        g_variant_unref(options);
    }
};

struct Answer
{
    std::mutex mutex;
    std::condition_variable changed;
    bool came = false;
    std::vector<std::filesystem::path> files;
    std::string error;

    bool Has()
    {
        const std::lock_guard lock(mutex);
        return came;
    }
};

std::shared_ptr<Answer> AskAndWait(const FileQuestion &question)
{
    auto answer = std::make_shared<Answer>();
    AskForFiles(question, [answer](const std::vector<std::filesystem::path> &files, const std::string &error) {
        const std::lock_guard lock(answer->mutex);
        answer->files = files;
        answer->error = error;
        answer->came = true;
    });
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    while (!answer->Has())
    {
        CHECK(std::chrono::steady_clock::now() < end);
        while (g_main_context_iteration(nullptr, FALSE)) // the portal's part
            ;
        g_usleep(1000);
    }
    return answer;
}

void TheDesktopIsAskedForFiles()
{
    GTestDBus *const bus = g_test_dbus_new(G_TEST_DBUS_NONE);
    g_test_dbus_up(bus); // a bus of its own: the user's desktop has no part in it
    const std::shared_ptr<Answer> none = AskAndWait({"A CD", false, "Images", {"*.iso"}});
    CHECK(none->files.empty());
    CHECK_MESSAGE(none->error.find("org.freedesktop.portal.Desktop") != std::string::npos, none->error);

    GError *error = nullptr;
    GDBusConnection *const own = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, &error);
    CHECK(own);
    GDBusNodeInfo *const node = g_dbus_node_info_new_for_xml(
        "<node><interface name='org.freedesktop.portal.FileChooser'><method name='OpenFile'><arg type='s' direction='in'/><arg type='s' direction='in'/>"
        "<arg type='a{sv}' direction='in'/><arg type='o' direction='out'/></method></interface></node>", &error);
    CHECK(node);
    FakePortal portal;
    const GDBusInterfaceVTable functions = {FakePortal::Serve, nullptr, nullptr, {}};
    CHECK(g_dbus_connection_register_object(own, "/org/freedesktop/portal/desktop", node->interfaces[0], &functions, &portal, nullptr, &error));
    GVariant *const named = g_dbus_connection_call_sync(own, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "RequestName",
                                                        g_variant_new("(su)", "org.freedesktop.portal.Desktop", 0U), nullptr, G_DBUS_CALL_FLAGS_NONE, -1, nullptr, &error);
    CHECK(named);
    g_variant_unref(named);

    const std::shared_ptr<Answer> chosen = AskAndWait({"A CD", false, "Images", {"*.iso"}});
    EQUAL(chosen->error, "");
    EQUAL(chosen->files.size(), 2u);
    EQUAL(chosen->files[0].string(), "/home/me/Disk 1.img");
    EQUAL(portal.title, "A CD");
    CHECK_MESSAGE(portal.options.find("*.[iI][sS][oO]") != std::string::npos && portal.options.find("'multiple': <true>") != std::string::npos, portal.options);
    AskAndWait({"A folder", true, "", {}});
    CHECK_MESSAGE(portal.options.find("'directory': <true>") != std::string::npos, portal.options);
    portal.gives_up = true;
    const std::shared_ptr<Answer> given_up = AskAndWait({"A CD", false, "Images", {"*.iso"}});
    CHECK(given_up->files.empty() && given_up->error.empty());
    g_dbus_node_info_unref(node);
    g_object_unref(own);
    g_test_dbus_stop(bus);
}

constexpr Test tests[] = {
    {"font", AFontOfWindowsIsRead},
    {"letters", NamesOfLinuxInLettersOfWindows},
    {"change", TheBarChangesTheDisk},
    {"beside", ClicksBesideTheListCloseIt},
    {"many", ManyDisksFitOnTheScreen},
    {"dialog", TheDesktopIsAskedForFiles},
};

} // namespace

int main(int argc, char **argv) { return RunTests(tests, argc > 1 ? argv[1] : nullptr); }
