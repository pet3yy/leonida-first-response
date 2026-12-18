// Who a stopped driver is and what there is to find out about them. No game calls (tests/person_test.cpp).
#pragma once
#include <random>
#include <string>
#include <vector>

struct Person {
    std::string name, born;
    std::string licence = "Valid";  // or "Expired", "Suspended", "None"
    std::string warrant;            // what for; empty: none
    std::string owner;              // of the car; the driver unless stolen
    bool insured = true, stolen = false;
    std::string onThem, inCar;      // something illegal, or empty

    // Something serious: what the 1 in 5 is about.
    bool trouble() const { return !warrant.empty() || stolen || !onThem.empty() || !inCar.empty(); }
};

// What the officer has found out so far.
struct Known {
    bool name = false, plate = false, searchedThem = false, searchedCar = false;
};

// What the officer could arrest for, knowing that much; empty: nothing.
std::vector<std::string> grounds(const Person& p, const Known& k);

Person makePerson(bool male, std::mt19937& rng);
// What they say; nervous people sound nervous now and then.
std::string greeting(const Person& p, std::mt19937& rng);
std::string whereTo(const Person& p, std::mt19937& rng);
