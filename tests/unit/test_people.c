/* People linked to events and to-dos (apps/address/people.h): the list itself. */
#include <string.h>

#include "apps/address/people.h"
#include "test.h"

int main(void)
{
    char list[PEOPLE_TEXT] = "", uid[RECID_MAX], name[PERSON_NAME], label[40];
    people_label(list, label, sizeof(label));
    CHECK(!strcmp(label, "Nobody") && people_count(list) == 0);
    CHECK(!people_get(list, 0, uid, name) && !people_get(list, -1, uid, name));
    CHECK(people_add(list, sizeof(list), "ada-1", "  Ada\tOkafor "));
    CHECK(people_get(list, 0, uid, name) && !strcmp(uid, "ada-1") && !strcmp(name, "Ada Okafor"));
    CHECK(people_add(list, sizeof(list), "", "Wren Hill"));
    CHECK(people_add(list, sizeof(list), "ada-1", "Ada O.")); /* there already */
    CHECK(people_add(list, sizeof(list), "", "Wren Hill"));
    CHECK(people_count(list) == 2);
    CHECK(people_get(list, 1, uid, name) && !uid[0] && !strcmp(name, "Wren Hill"));
    people_label(list, label, sizeof(label));
    CHECK(!strcmp(label, "Ada Okafor +1"));
    CHECK(!people_add(list, sizeof(list), "x", "   "));
    CHECK(!people_add(list, sizeof(list), "a\"b", "Quote"));
    people_remove(list, 5);
    CHECK(people_count(list) == 2);
    people_remove(list, 0);
    CHECK(people_count(list) == 1 && people_get(list, 0, uid, name) && !strcmp(name, "Wren Hill"));
    people_remove(list, 0);
    CHECK(!list[0]);
    /* Long names are cut between characters; a full list says no and stays whole. */
    char longn[120] = "";
    for (int i = 0; i < 30; i++) {
        strcat(longn, "é");
    }
    char small[40] = "";
    CHECK(!people_add(small, sizeof(small), "", longn) && !small[0]);
    CHECK(people_add(list, sizeof(list), "", longn));
    CHECK(people_get(list, 0, uid, name) && strlen(name) == 46);
    people_label(list, label, sizeof(label));
    CHECK(strlen(label) == 25 && !strcmp(label + 22, "..."));
    TEST_MAIN_END();
}
