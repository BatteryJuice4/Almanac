// test_card.cpp — Almanac Desktop's card layer: open a folder, take turns between the data
// sets, edit through the device's own code, and check the files that come out.
#include <QCoreApplication>
#include <QDir>
#include <QFile>

#include <cstdio>
#include <cstring>

#include "card.h"

static int failures;
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c);             \
            failures++;                                                                            \
        }                                                                                          \
    } while (0)

static void put(const QString &path, const char *text)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) {
        failures++;
    }
    f.write(text);
}

static QByteArray get(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    return f.readAll();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QString base = argc > 1 ? QString::fromLocal8Bit(argv[1]) : QStringLiteral("test-card");
    QDir(base).removeRecursively();
    QString card = base + "/card", state = base + "/state";
    QDir().mkpath(card);
    Card &c = Card::instance();
    QString why;

    // A folder without PDA/ is refused unless asked to create one.
    CHECK(!c.open(card, state, false, &why) && !why.isEmpty());
    put(card + "/PDA/contacts.vcf",
        "BEGIN:VCARD\r\nVERSION:3.0\r\nN:Lind;Eva;;;\r\nFN:Eva Lind\r\nEND:VCARD\r\n");
    put(card + "/PDA/todo.json", "[{\"text\": \"Order parts\", \"priority\": 2}]");
    put(card + "/PDA/memos/0001.md", "Shopping\nmilk\n");
    put(card + "/PDA/datebook.ics",
        "BEGIN:VCALENDAR\r\nVERSION:2.0\r\nBEGIN:VEVENT\r\nUID:x1@sam\r\n"
        "DTSTART:20261121T120000\r\nDTEND:20261121T130000\r\nSUMMARY:Lunch\r\n"
        "END:VEVENT\r\nEND:VCALENDAR\r\n");

    // Either the card's top folder or PDA/ itself opens it.
    CHECK(c.open(card + "/PDA", state, false, &why));
    CHECK(c.root() == QDir(card).absolutePath());

    // Each data set in turn, through the shared memory.
    CHECK(c.use(Card::Address) == 1);
    CHECK(!std::strcmp(addr_db_field(0, ADDR_FIRST), "Eva"));
    CHECK(c.use(Card::ToDo) == 1);
    CHECK(!std::strcmp(todo_db_get(0)->text, "Order parts"));
    CHECK(c.use(Card::Memos) == 1);
    CHECK(!std::strcmp(memo_db_title(0), "Shopping"));
    CHECK(c.use(Card::DateBook) == 1);
    CHECK(!std::strcmp(dbk_db_text(0, DBK_T_SUMMARY), "Lunch"));
    CHECK(fromDays(toDays(QDate(2026, 11, 24))) == QDate(2026, 11, 24));

    // Back to Address: loaded again (the heap was reused), edit and save.
    CHECK(c.use(Card::Address) == 1);
    const char *f[ADDR_EDIT_FIELDS] = {};
    f[ADDR_LAST] = "Lind";
    f[ADDR_FIRST] = "Eva";
    f[ADDR_MOBILE] = "+1 555 0199";
    CHECK(addr_db_set(0, f));
    CHECK(addr_db_save() == 0);
    QByteArray vcf = get(card + "/PDA/contacts.vcf");
    CHECK(vcf.contains("TEL;TYPE=CELL:+1 555 0199\r\n"));
    CHECK(vcf.contains("\r\nUID:"));
    CHECK(vcf.contains("\r\nREV:")); // the PC's clock is set: a change time

    // A to-do changed on the PC gets its change time.
    CHECK(c.use(Card::ToDo) == 1);
    todo_db_get(0)->done = true;
    CHECK(todo_db_save() == 0);
    QByteArray todo = get(card + "/PDA/todo.json");
    CHECK(todo.contains("\"done\": true") && todo.contains("\"changed\": \"20"));

    // New memo and event.
    CHECK(c.use(Card::Memos) == 1);
    CHECK(memo_db_save(-1, "From the PC\nhello") >= 0);
    CHECK(c.use(Card::Memos, true) == 2);
    CHECK(c.use(Card::DateBook) == 1);
    dbk_event_t e{};
    e.day = toDays(QDate(2026, 12, 1));
    e.until = DBK_FOREVER;
    e.start = 9 * 60;
    e.end = 10 * 60;
    e.alarm = DBK_NO_ALARM;
    e.span = 1;
    e.interval = 1;
    CHECK(dbk_db_add(&e, "Dentist", "") >= 0);
    CHECK(dbk_db_save() == 0);
    QByteArray ics = get(card + "/PDA/datebook.ics");
    CHECK(ics.contains("SUMMARY:Dentist\r\n") && ics.contains("UID:x1@sam\r\n"));

    if (failures) {
        std::fprintf(stderr, "%d failure(s)\n", failures);
        return 1;
    }
    std::printf("ok\n");
    return 0;
}
