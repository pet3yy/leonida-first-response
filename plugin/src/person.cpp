#include "person.h"

namespace {

int upTo(std::mt19937& rng, int n) { return static_cast<int>(rng() % static_cast<unsigned>(n)); }  // 0..n-1
template <size_t N>
std::string pick(std::mt19937& rng, const char* const (&list)[N]) { return list[upTo(rng, static_cast<int>(N))]; }

const char* const kMale[] = {"Andre", "Carlos", "Danny", "Eli", "Frank", "Hector", "Isaiah", "Jorge", "Kyle", "Luis", "Marcus", "Nate", "Omar",
                             "Pete", "Ray", "Samuel", "Tobias", "Victor", "Wesley", "Yuri"};
const char* const kFemale[] = {"Alicia", "Bianca", "Camila", "Dana", "Elena", "Faith", "Gloria", "Hannah", "Imani", "Jasmine", "Kayla", "Lorena",
                               "Marisol", "Nadia", "Paige", "Renee", "Sofia", "Tara", "Vanessa", "Yolanda"};
const char* const kLast[] = {"Acosta", "Baptiste", "Boone", "Castillo", "Delgado", "Ellison", "Ferrer", "Gaines", "Hadley", "Ibarra", "Jennings",
                             "Kowalski", "Landry", "Mercado", "Nunez", "Osborne", "Pruitt", "Quintero", "Rivas", "Sandoval", "Tillman", "Underwood",
                             "Valdez", "Whitfield", "Yancey", "Zamora"};
const char* const kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};

std::string fullName(bool male, std::mt19937& rng) {
    const std::string first = male ? pick(rng, kMale) : pick(rng, kFemale);
    return first + " " + pick(rng, kLast);
}

}  // namespace

Person makePerson(bool male, std::mt19937& rng) {
    Person p;
    p.name = fullName(male, rng);
    p.born = std::to_string(1 + upTo(rng, 28)) + " " + pick(rng, kMonths) + " " + std::to_string(1962 + upTo(rng, 45));
    p.owner = p.name;

    if (upTo(rng, 5) == 0) switch (upTo(rng, 4)) {  // trouble, 1 in 5
        case 0: p.warrant = pick(rng, {"Burglary", "Assault", "Grand theft auto", "Failure to appear", "Drug trafficking"}); break;
        case 1:
            p.stolen = true;
            do p.owner = fullName(upTo(rng, 2) == 0, rng); while (p.owner == p.name);
            break;
        case 2: p.onThem = pick(rng, {"a bag of cocaine", "a stolen phone and three wallets", "an unlicensed pistol"}); break;
        default: p.inCar = pick(rng, {"a brick of cocaine under the seat", "a sawn-off shotgun", "a bag of stolen jewellery", "burglary tools and cash"}); break;
    }
    if (upTo(rng, 6) == 0) {  // paperwork, apart from that
        const int what = upTo(rng, 4);
        if (what == 0) p.insured = false;
        else p.licence = what == 1 ? "Expired" : what == 2 ? "Suspended" : "None";
    }
    return p;
}

std::vector<std::string> grounds(const Person& p, const Known& k) {
    std::vector<std::string> g;
    if (k.name && !p.warrant.empty()) g.push_back("open warrant: " + p.warrant);
    if (k.name && (p.licence == "Suspended" || p.licence == "None")) g.push_back("driving without a valid licence");
    if (k.plate && p.stolen) g.push_back("stolen car");
    if (k.searchedThem && !p.onThem.empty()) g.push_back("had " + p.onThem);
    if (k.searchedCar && !p.inCar.empty()) g.push_back("had " + p.inCar);
    return g;
}

std::string greeting(const Person& p, std::mt19937& rng) {
    if (p.trouble() && upTo(rng, 2)) return pick(rng, {"Is this going to take long? I really need to go.", "I didn't do anything. Why me?", "Uh... hi. Everything's fine here, officer."});
    return pick(rng, {"Hi, officer. Is something wrong?", "Was I going too fast back there?", "Oh man. My first stop in years.", "Hey. Hot one today, huh?",
                      "Sorry, officer, I was looking at the GPS."});
}

std::string whereTo(const Person& p, std::mt19937& rng) {
    if (p.stolen && upTo(rng, 2)) return pick(rng, {"Just, uh, driving. It's a friend's car.", "Returning it. The car, I mean. To my cousin."});
    if (p.trouble() && upTo(rng, 2)) return pick(rng, {"Nowhere. Around.", "Do I have to answer that?", "My sister's. No, wait, work."});
    return pick(rng, {"Heading home from work.", "The beach, if I ever get there.", "Picking my kid up from practice.", "Groceries. Nothing exciting.",
                      "Meeting friends down at Ocean Beach."});
}
