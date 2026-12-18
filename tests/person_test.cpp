// Checks the odds and the arrest rules of person.cpp. Prints "ok" or the first thing wrong.
#include "../plugin/src/person.cpp"

#include <cstdio>
#include <cstdlib>

static void check(bool ok, const char* what) { if (!ok) printf("WRONG: %s\n", what), exit(1); }

int main() {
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
