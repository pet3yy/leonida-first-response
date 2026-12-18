// Checks the odds and the arrest rules of person.cpp. Prints "ok" or the first thing wrong.
#include "../plugin/src/aim.h"
#include "../plugin/src/person.cpp"

#include <cstdio>
#include <cstdlib>

static void check(bool ok, const char* what) { if (!ok) printf("WRONG: %s\n", what), exit(1); }

static void aimTest() {
    const float pi = 3.14159265f;
    check(aim::off(0.f, 20.f, 0.f, 70.f) >= 0.f, "north, looking north");
    check(aim::off(0.f, -20.f, 0.f, 70.f) < 0.f, "behind the camera");
    check(aim::off(-20.f, 0.f, pi / 2.f, 70.f) >= 0.f, "west, turned a quarter anticlockwise");
    check(aim::off(20.f, 0.f, pi / 2.f, 70.f) < 0.f, "east, looking west");
    check(aim::off(0.f, 80.f, 0.f, 70.f) < 0.f, "too far");
    check(aim::off(10.f, 20.f, 0.f, 70.f) < 0.f, "well off to the side");
    check(aim::off(0.f, 15.f, 0.f, 70.f) < aim::off(0.f, 30.f, 0.f, 70.f), "the nearer of two in line");
    check(aim::off(0.5f, 40.f, 0.f, 70.f) < aim::off(3.5f, 18.f, 0.f, 70.f), "the one in the middle, though further");
}

int main() {
    aimTest();
    std::mt19937 rng(1);
    int trouble = 0, papers = 0;
    const int n = 100000;
    for (int i = 0; i < n; ++i) {
        const Person p = makePerson(i % 2 == 0, rng);
        trouble += p.trouble(), papers += p.licence != "Valid" || !p.insured;
        check(p.stolen == (p.owner != p.name), "a stolen car, and only that, has another owner");
        check(grounds(p, {}).empty(), "nothing known, no grounds");
        const bool any = !grounds(p, {true, true, true, true}).empty();
        check(any == (p.trouble() || p.licence == "Suspended" || p.licence == "None"), "everything checked finds all there is");
        check(!greeting(p, rng).empty() && !whereTo(p, rng).empty(), "they say something");
    }
    check(trouble > n * 0.19 && trouble < n * 0.21, "trouble 1 in 5");
    check(papers > n * 0.155 && papers < n * 0.18, "paperwork 1 in 6");
    printf("ok: trouble %.1f%%, paperwork %.1f%%\n", 100.0 * trouble / n, 100.0 * papers / n);
}
